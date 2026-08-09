/**
 * Mesh-Clients-Scene (Master): zeigt gepairte + discovered Clients und treibt
 * Discovery/Pair/Remove. Der T-Embed ist immer Master; der Mesh-Service läuft
 * nur während diese Scene (bzw. die Sub-Scenes) aktiv ist — beim echten
 * Verlassen wird er gestoppt.
 *
 * Discovery-Timer: alle 30 s ein DiscoverReq via Broadcast. Erste Discovery
 * sofort beim Enter (Sweep).
 *
 * Pair-Flow:
 *   - User OK auf ungepairtem Eintrag → mesh_send_pair_request, Footer auf
 *     "Wait for Accept", Pair-Timeout-Timer (15 s) startet.
 *   - PairResponse(accepted=true)  → in clients.txt persistieren, Liste refreshen.
 *   - PairResponse(accepted=false) → Eintrag bleibt ungepairt; Footer zurück.
 *   - Timeout (De-)Atom             → still verwerfen, Footer zurück.
 */

#include <furi.h>
#include <gui/scene_manager.h>

#include "../wlan_app.h"
#include "../views/wlan_mesh_clients_view.h"
#include "../helpers/mesh_config.h"
#include "../helpers/mesh_service.h"
#include "scenes.h"

#define TAG "WlanMeshClients"

#define PAIR_TIMEOUT_MS 15000
#define SWEEP_PERIOD_MS 1500 /* Verweildauer pro Kanal beim Discovery-Sweep */

/* Feste Sweep-Reihenfolge (häufige AP-Kanäle 1/11/6 vorn; Kanal 13 ausgelassen). */
static const uint8_t SWEEP_ORDER[] = {1, 11, 12, 6, 2, 3, 4, 5, 7, 8, 9, 10};
#define SWEEP_ORDER_LEN (sizeof(SWEEP_ORDER) / sizeof(SWEEP_ORDER[0]))

typedef struct {
    uint8_t mac[MESH_MAC_LEN];
    bool reported;
    char label[20];
    uint8_t channel;
    MeshFeature features[MESH_FEATURES_MAX];
    uint8_t feature_count;
    uint32_t running_mask;
} ClientStatus;

static struct {
    MeshPeer all[MESH_CLIENTS_MAX];
    bool paired[MESH_CLIENTS_MAX];
    size_t all_count;
    MeshPeer discovered[MESH_CLIENTS_MAX];
    size_t discovered_count;
    ClientStatus status[MESH_CLIENTS_MAX];
    size_t status_count;
    FuriTimer* sweep_timer;
    FuriTimer* pair_timer;
    uint8_t sweep_idx;
    uint8_t sweep_ch;
    uint8_t pair_target[MESH_MAC_LEN];
    bool pair_in_progress;
} s_state;

static ClientStatus* status_find(const uint8_t mac[MESH_MAC_LEN]) {
    for(size_t i = 0; i < s_state.status_count; ++i) {
        if(memcmp(s_state.status[i].mac, mac, MESH_MAC_LEN) == 0) return &s_state.status[i];
    }
    return NULL;
}

static ClientStatus* status_ensure(const uint8_t mac[MESH_MAC_LEN]) {
    ClientStatus* st = status_find(mac);
    if(st) return st;
    if(s_state.status_count >= MESH_CLIENTS_MAX) return NULL;
    st = &s_state.status[s_state.status_count++];
    memcpy(st->mac, mac, MESH_MAC_LEN);
    st->reported = false;
    st->label[0] = '\0';
    return st;
}

static void wlan_scene_mesh_clients_refresh_view(WlanApp* app) {
    MeshPeer paired[MESH_CLIENTS_MAX];
    size_t paired_count = 0;
    mesh_config_load_clients(paired, &paired_count);

    size_t n = 0;
    for(size_t i = 0; i < paired_count && n < MESH_CLIENTS_MAX; ++i) {
        s_state.all[n] = paired[i];
        s_state.paired[n] = true;
        n++;
    }
    for(size_t i = 0; i < s_state.discovered_count && n < MESH_CLIENTS_MAX; ++i) {
        bool dup = false;
        for(size_t j = 0; j < paired_count; ++j) {
            if(memcmp(s_state.discovered[i].mac, paired[j].mac, MESH_MAC_LEN) == 0) {
                dup = true;
                break;
            }
        }
        if(dup) continue;
        s_state.all[n] = s_state.discovered[i];
        s_state.paired[n] = false;
        n++;
    }
    s_state.all_count = n;

    const char* status[MESH_CLIENTS_MAX];
    for(size_t i = 0; i < n; ++i) {
        status[i] = NULL;
        if(s_state.paired[i]) {
            ClientStatus* st = status_ensure(s_state.all[i].mac);
            status[i] = (st && st->reported) ? st->label : "lookup";
        }
    }

    wlan_mesh_clients_view_set_peers(
        app->mesh_clients_view, s_state.all, s_state.paired, status, n);
}

static void query_all_paired(void) {
    for(size_t i = 0; i < s_state.all_count; ++i) {
        if(s_state.paired[i]) mesh_send_feature_query(s_state.all[i].mac);
    }
}

static void status_apply_featurelist(const MeshEventData* ev) {
    ClientStatus* st = status_ensure(ev->mac);
    if(!st) return;
    st->reported = true;
    if(ev->rx_channel) st->channel = ev->rx_channel;

    st->feature_count = ev->feature_count > MESH_FEATURES_MAX ? MESH_FEATURES_MAX :
                                                                ev->feature_count;
    memcpy(st->features, ev->features, st->feature_count * sizeof(MeshFeature));
    st->running_mask = ev->running_mask;

    if(ev->running_mask == 0) {
        strlcpy(st->label, "Idle", sizeof(st->label));
        return;
    }
    const char* chosen = NULL;
    for(uint8_t i = 0; i < ev->feature_count; ++i) {
        if(!(ev->running_mask & (1u << ev->features[i].id))) continue;
        if(strncmp(ev->features[i].name, "Capture", 7) == 0) {
            chosen = ev->features[i].name;
            break;
        }
        if(!chosen) chosen = ev->features[i].name;
    }
    strlcpy(st->label, chosen ? chosen : "active", sizeof(st->label));
}

static void wlan_scene_mesh_clients_add_discovered(const MeshPeer* p) {
    for(size_t i = 0; i < s_state.discovered_count; ++i) {
        if(memcmp(s_state.discovered[i].mac, p->mac, MESH_MAC_LEN) == 0) {
            s_state.discovered[i] = *p;
            return;
        }
    }
    if(s_state.discovered_count >= MESH_CLIENTS_MAX) return;
    s_state.discovered[s_state.discovered_count++] = *p;
}

static void sweep_tick(void* ctx) {
    (void)ctx;
    if(s_state.pair_in_progress) return;
    s_state.sweep_ch = SWEEP_ORDER[s_state.sweep_idx];
    s_state.sweep_idx = (uint8_t)((s_state.sweep_idx + 1) % SWEEP_ORDER_LEN);
    mesh_service_set_channel(s_state.sweep_ch);
    mesh_send_discover();
    query_all_paired();
}

static void pair_timeout(void* ctx) {
    WlanApp* app = ctx;
    if(!s_state.pair_in_progress) return;
    FURI_LOG_W("WlanMeshClients", "pair timeout");
    s_state.pair_in_progress = false;
    wlan_mesh_clients_view_set_pairing(app->mesh_clients_view, false);
}

static void wlan_scene_mesh_clients_view_cb(uint32_t event, void* ctx) {
    WlanApp* app = ctx;
    view_dispatcher_send_custom_event(app->view_dispatcher, event);
}

void wlan_app_scene_mesh_clients_on_enter(void* context) {
    WlanApp* app = context;

    memset(&s_state, 0, sizeof(s_state));
    app->mesh_keep_service = false;

    wlan_mesh_clients_view_set_callback(
        app->mesh_clients_view, wlan_scene_mesh_clients_view_cb, app);
    wlan_mesh_clients_view_set_pairing(app->mesh_clients_view, false);

    if(!mesh_service_start(MeshRoleMaster, wlan_mesh_event_cb, app)) {
        FURI_LOG_E("WlanMeshClients", "mesh_service_start failed");
    }

    wlan_scene_mesh_clients_refresh_view(app);

    s_state.sweep_idx = 0;
    s_state.sweep_timer = furi_timer_alloc(sweep_tick, FuriTimerTypePeriodic, app);
    s_state.pair_timer = furi_timer_alloc(pair_timeout, FuriTimerTypeOnce, app);
    furi_timer_start(s_state.sweep_timer, furi_ms_to_ticks(SWEEP_PERIOD_MS));
    sweep_tick(app);

    view_dispatcher_switch_to_view(app->view_dispatcher, WlanAppViewMeshClients);
}

bool wlan_app_scene_mesh_clients_on_event(void* context, SceneManagerEvent event) {
    WlanApp* app = context;
    bool consumed = false;

    if(event.type != SceneManagerEventTypeCustom) return false;

    switch(event.event) {
    case WlanAppCustomEventMeshClientsBack:
        scene_manager_search_and_switch_to_previous_scene(
            app->scene_manager, WlanAppSceneMain);
        consumed = true;
        break;

    case WlanAppCustomEventMeshPair: {
        int idx = wlan_mesh_clients_view_get_selected_idx(app->mesh_clients_view);
        if(idx < 0 || (size_t)idx >= s_state.all_count) break;
        if(s_state.paired[idx]) break;
        if(s_state.pair_in_progress) break;

        memcpy(s_state.pair_target, s_state.all[idx].mac, MESH_MAC_LEN);
        ClientStatus* pst = status_find(s_state.pair_target);
        mesh_service_set_channel(pst && pst->channel ? pst->channel : 1);
        if(!mesh_send_pair_request(s_state.pair_target)) {
            FURI_LOG_W("WlanMeshClients", "pair_request enqueue failed");
            break;
        }
        s_state.pair_in_progress = true;
        wlan_mesh_clients_view_set_pairing(app->mesh_clients_view, true);
        furi_timer_start(s_state.pair_timer, furi_ms_to_ticks(PAIR_TIMEOUT_MS));
        consumed = true;
        break;
    }

    case WlanAppCustomEventMeshOpenAction: {
        int idx = wlan_mesh_clients_view_get_selected_idx(app->mesh_clients_view);
        if(idx < 0 || (size_t)idx >= s_state.all_count) break;
        if(!s_state.paired[idx]) break;

        ClientStatus* st = status_find(s_state.all[idx].mac);
        if(!st || !st->reported) {
            consumed = true;
            break;
        }

        app->mesh_action_client = s_state.all[idx];
        app->mesh_keep_service = true;

        uint8_t ch = (st && st->channel) ? st->channel : 1;
        app->mesh_action_channel = ch;
        mesh_service_set_channel(ch);
        if(st->reported && st->feature_count > 0) {
            app->mesh_action_feature_count = st->feature_count;
            memcpy(
                app->mesh_action_features,
                st->features,
                st->feature_count * sizeof(MeshFeature));
            app->mesh_action_running_mask = st->running_mask;
        } else {
            app->mesh_action_feature_count = 0;
        }

        scene_manager_next_scene(app->scene_manager, WlanAppSceneMeshAction);
        consumed = true;
        break;
    }

    case WlanAppCustomEventMeshRemove: {
        int idx = wlan_mesh_clients_view_get_selected_idx(app->mesh_clients_view);
        if(idx < 0 || (size_t)idx >= s_state.all_count) break;
        if(!s_state.paired[idx]) break;

        mesh_send_disconnect(s_state.all[idx].mac);
        mesh_config_remove_client(s_state.all[idx].mac);
        wlan_scene_mesh_clients_refresh_view(app);
        consumed = true;
        break;
    }

    case WlanAppCustomEventMeshDiscoverRsp: {
        MeshPeer p = {0};
        memcpy(p.mac, app->mesh_pending.mac, MESH_MAC_LEN);
        memcpy(p.name, app->mesh_pending.name, sizeof(p.name));
        wlan_scene_mesh_clients_add_discovered(&p);
        ClientStatus* dst = status_ensure(app->mesh_pending.mac);
        if(dst && app->mesh_pending.rx_channel) dst->channel = app->mesh_pending.rx_channel;
        wlan_scene_mesh_clients_refresh_view(app);
        consumed = true;
        break;
    }

    case WlanAppCustomEventMeshPairRsp: {
        if(!s_state.pair_in_progress) {
            consumed = true;
            break;
        }
        if(memcmp(app->mesh_pending.mac, s_state.pair_target, MESH_MAC_LEN) != 0) {
            consumed = true;
            break;
        }
        furi_timer_stop(s_state.pair_timer);
        s_state.pair_in_progress = false;
        wlan_mesh_clients_view_set_pairing(app->mesh_clients_view, false);

        if(app->mesh_pending.accepted) {
            MeshPeer p;
            memcpy(p.mac, app->mesh_pending.mac, MESH_MAC_LEN);
            memcpy(p.name, app->mesh_pending.name, sizeof(p.name));
            mesh_config_add_client(&p);
            wlan_scene_mesh_clients_refresh_view(app);
        }
        consumed = true;
        break;
    }

    case WlanAppCustomEventMeshFeatureList:
        status_apply_featurelist(&app->mesh_pending);
        wlan_scene_mesh_clients_refresh_view(app);
        consumed = true;
        break;

    default:
        break;
    }

    return consumed;
}

void wlan_app_scene_mesh_clients_on_exit(void* context) {
    WlanApp* app = context;

    if(s_state.sweep_timer) {
        furi_timer_stop(s_state.sweep_timer);
        furi_timer_free(s_state.sweep_timer);
        s_state.sweep_timer = NULL;
    }
    if(s_state.pair_timer) {
        furi_timer_stop(s_state.pair_timer);
        furi_timer_free(s_state.pair_timer);
        s_state.pair_timer = NULL;
    }

    if(app->mesh_keep_service) {
        return;
    }

    mesh_service_stop();
}