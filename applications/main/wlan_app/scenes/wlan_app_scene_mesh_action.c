/**
 * Mesh-Action-Scene (Master) = "Client-Menü": für einen gewählten, gepairten
 * Client die Kategorien Device / Wifi anbieten und unten die aktuell laufende
 * Action ("Idle" / Name) live anzeigen.
 *
 * Der Mesh-Service bleibt über die ganze Mesh-Subtree (Menü → Device/Wifi/
 * Handshake) am Leben — die Clients-Scene hält ihn (app->mesh_keep_service).
 * Wir fragen periodisch die Feature-Liste/running_mask des Buddys ab, um das
 * Action-Label aktuell zu halten.
 */

#include <furi.h>
#include <gui/scene_manager.h>
#include <string.h>

#include "../wlan_app.h"
#include "../views/wlan_mesh_action_view.h"
#include "../helpers/mesh_config.h"
#include "../helpers/mesh_service.h"
#include "scenes.h"

#define QUERY_PERIOD_MS 1500

static struct {
    MeshPeer client;
    MeshFeature features[MESH_FEATURES_MAX];
    uint8_t feature_count;
    uint32_t running_mask;
    FuriTimer* query_timer;
} s_state;

static void update_label(WlanApp* app) {
    const char* chosen = NULL;
    for(uint8_t i = 0; i < s_state.feature_count; ++i) {
        if(!(s_state.running_mask & (1u << s_state.features[i].id))) continue;
        if(strncmp(s_state.features[i].name, "Capture", 7) == 0) {
            chosen = s_state.features[i].name;
            break;
        }
        if(!chosen) chosen = s_state.features[i].name;
    }
    wlan_mesh_action_view_set_label(app->mesh_action_view, chosen ? chosen : "Idle");
}

static void query_tick(void* ctx) {
    (void)ctx;
    mesh_send_feature_query(s_state.client.mac);
}

static void mesh_action_view_cb(uint32_t event, void* ctx) {
    WlanApp* app = ctx;
    view_dispatcher_send_custom_event(app->view_dispatcher, event);
}

void wlan_app_scene_mesh_action_on_enter(void* context) {
    WlanApp* app = context;

    memset(&s_state, 0, sizeof(s_state));
    s_state.client = app->mesh_action_client;

    wlan_mesh_action_view_set_callback(app->mesh_action_view, mesh_action_view_cb, app);
    wlan_mesh_action_view_set_client(app->mesh_action_view, s_state.client.name);
    wlan_mesh_action_view_set_channel(app->mesh_action_view, app->mesh_action_channel);

    if(app->mesh_action_feature_count > 0) {
        s_state.feature_count = app->mesh_action_feature_count > MESH_FEATURES_MAX ?
                                    MESH_FEATURES_MAX :
                                    app->mesh_action_feature_count;
        memcpy(
            s_state.features,
            app->mesh_action_features,
            s_state.feature_count * sizeof(MeshFeature));
        s_state.running_mask = app->mesh_action_running_mask;
    }
    update_label(app);

    mesh_send_feature_query(s_state.client.mac);
    s_state.query_timer = furi_timer_alloc(query_tick, FuriTimerTypePeriodic, app);
    furi_timer_start(s_state.query_timer, furi_ms_to_ticks(QUERY_PERIOD_MS));

    view_dispatcher_switch_to_view(app->view_dispatcher, WlanAppViewMeshAction);
}

bool wlan_app_scene_mesh_action_on_event(void* context, SceneManagerEvent event) {
    WlanApp* app = context;
    bool consumed = false;

    if(event.type != SceneManagerEventTypeCustom) return false;

    switch(event.event) {
    case WlanAppCustomEventMeshActionDevice:
        scene_manager_next_scene(app->scene_manager, WlanAppSceneMeshDevice);
        consumed = true;
        break;

    case WlanAppCustomEventMeshActionWifi:
        scene_manager_next_scene(app->scene_manager, WlanAppSceneMeshWifi);
        consumed = true;
        break;

    case WlanAppCustomEventMeshActionBack:
        scene_manager_previous_scene(app->scene_manager);
        consumed = true;
        break;

    case WlanAppCustomEventMeshFeatureList: {
        if(memcmp(app->mesh_pending.mac, s_state.client.mac, MESH_MAC_LEN) != 0) {
            consumed = true;
            break;
        }
        s_state.feature_count = app->mesh_pending.feature_count > MESH_FEATURES_MAX ?
                                    MESH_FEATURES_MAX :
                                    app->mesh_pending.feature_count;
        memcpy(
            s_state.features,
            app->mesh_pending.features,
            s_state.feature_count * sizeof(MeshFeature));
        s_state.running_mask = app->mesh_pending.running_mask;
        app->mesh_action_feature_count = s_state.feature_count;
        memcpy(
            app->mesh_action_features,
            s_state.features,
            s_state.feature_count * sizeof(MeshFeature));
        app->mesh_action_running_mask = s_state.running_mask;
        if(app->mesh_pending.rx_channel) {
            app->mesh_action_channel = app->mesh_pending.rx_channel;
            wlan_mesh_action_view_set_channel(app->mesh_action_view, app->mesh_action_channel);
        }
        update_label(app);
        consumed = true;
        break;
    }

    case WlanAppCustomEventMeshFeatureStatus: {
        if(memcmp(app->mesh_pending.mac, s_state.client.mac, MESH_MAC_LEN) != 0) {
            consumed = true;
            break;
        }
        uint8_t fid = app->mesh_pending.feat_id;
        if(fid < 32) {
            if(app->mesh_pending.feat_state == MeshFeatStateStopped) {
                s_state.running_mask &= ~(1u << fid);
            } else {
                s_state.running_mask |= (1u << fid);
            }
            app->mesh_action_running_mask = s_state.running_mask;
            update_label(app);
        }
        consumed = true;
        break;
    }

    default:
        break;
    }
    return consumed;
}

void wlan_app_scene_mesh_action_on_exit(void* context) {
    UNUSED(context);
    if(s_state.query_timer) {
        furi_timer_stop(s_state.query_timer);
        furi_timer_free(s_state.query_timer);
        s_state.query_timer = NULL;
    }
}