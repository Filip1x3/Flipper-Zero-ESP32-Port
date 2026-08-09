/**
 * Mesh-Handshake-Scene (Master): WPA-Handshake-Capture eines Clients steuern.
 * Channel-Auswahl (1..13) + Start/Stop. Der Buddy capturet autonom auf dem
 * gewählten Kanal und hält die Handshakes durabel; jeder vollständige kommt als
 * zuverlässiges Result ("Handshake received"-Overlay, global) und wird als .pcap
 * geschrieben.
 *
 * Start/Stop bestätigt der Buddy per FeatureStatus. Bis dahin zeigt der Button
 * einen 5-s-Countdown (Pending). Antwortet der Buddy nicht (out of range), läuft
 * der Countdown ab und die Anzeige fällt auf den echten Zustand zurück.
 */

#include <furi.h>
#include <gui/scene_manager.h>
#include <string.h>

#include "../wlan_app.h"
#include "../views/wlan_mesh_handshake_view.h"
#include "../helpers/mesh_config.h"
#include "../helpers/mesh_service.h"
#include "scenes.h"

#define QUERY_PERIOD_MS 1500
#define HS_CONFIRM_SECS 5

static struct {
    MeshPeer client;
    uint8_t caphs_id;
    uint32_t running_mask;
    FuriTimer* query_timer;
    bool pending;
    bool pending_start;
    uint8_t pending_secs;
    FuriTimer* confirm_timer;
} s_state;

static uint8_t resolve_caphs_id(WlanApp* app) {
    for(uint8_t i = 0; i < app->mesh_action_feature_count; ++i) {
        if(strncmp(app->mesh_action_features[i].name, "Capture", 7) == 0) {
            return app->mesh_action_features[i].id;
        }
    }
    return 2;
}

static bool capture_running_for_client(void) {
    return (s_state.running_mask & (1u << s_state.caphs_id)) != 0;
}

static void refresh_button(WlanApp* app) {
    wlan_mesh_handshake_view_set_pending(
        app->mesh_handshake_view, s_state.pending, s_state.pending_secs);
    wlan_mesh_handshake_view_set_capturing(app->mesh_handshake_view, capture_running_for_client());
}

static void confirm_if_done(WlanApp* app) {
    if(!s_state.pending) return;
    bool running = capture_running_for_client();
    bool done = s_state.pending_start ? running : !running;
    if(done) {
        s_state.pending = false;
        if(s_state.confirm_timer) furi_timer_stop(s_state.confirm_timer);
    }
}

static void confirm_tick(void* ctx) {
    WlanApp* app = ctx;
    if(!s_state.pending) return;
    if(s_state.pending_secs <= 1) {
        s_state.pending = false;
        if(s_state.confirm_timer) furi_timer_stop(s_state.confirm_timer);
        refresh_button(app);
        return;
    }
    s_state.pending_secs--;
    refresh_button(app);
}

static void query_tick(void* ctx) {
    (void)ctx;
    mesh_send_feature_query(s_state.client.mac);
}

static void handshake_view_cb(uint32_t event, void* ctx) {
    WlanApp* app = ctx;
    view_dispatcher_send_custom_event(app->view_dispatcher, event);
}

void wlan_app_scene_mesh_handshake_on_enter(void* context) {
    WlanApp* app = context;

    memset(&s_state, 0, sizeof(s_state));
    s_state.client = app->mesh_action_client;
    s_state.caphs_id = resolve_caphs_id(app);
    s_state.running_mask = app->mesh_action_running_mask;

    wlan_mesh_handshake_view_set_callback(app->mesh_handshake_view, handshake_view_cb, app);
    wlan_mesh_handshake_view_set_client(app->mesh_handshake_view, s_state.client.name);
    wlan_mesh_handshake_view_set_channel(app->mesh_handshake_view, app->mesh_action_channel);
    uint8_t def_ch = (app->mesh_action_channel >= 1 && app->mesh_action_channel <= 13) ?
                         app->mesh_action_channel :
                         1;
    wlan_mesh_handshake_view_set_capture_channel(app->mesh_handshake_view, def_ch);
    refresh_button(app);

    mesh_send_feature_query(s_state.client.mac);
    s_state.query_timer = furi_timer_alloc(query_tick, FuriTimerTypePeriodic, app);
    furi_timer_start(s_state.query_timer, furi_ms_to_ticks(QUERY_PERIOD_MS));
    s_state.confirm_timer = furi_timer_alloc(confirm_tick, FuriTimerTypePeriodic, app);

    view_dispatcher_switch_to_view(app->view_dispatcher, WlanAppViewMeshHandshake);
}

bool wlan_app_scene_mesh_handshake_on_event(void* context, SceneManagerEvent event) {
    WlanApp* app = context;
    bool consumed = false;

    if(event.type != SceneManagerEventTypeCustom) return false;

    switch(event.event) {
    case WlanAppCustomEventMeshHandshakeToggle: {
        if(s_state.pending) {
            consumed = true;
            break;
        }
        bool running = capture_running_for_client();
        if(running) {
            mesh_send_feature_stop(s_state.client.mac, s_state.caphs_id);
            s_state.pending_start = false;
        } else {
            uint8_t ch =
                wlan_mesh_handshake_view_get_capture_channel(app->mesh_handshake_view);
            mesh_send_feature_start(s_state.client.mac, s_state.caphs_id, &ch, 1);
            if(ch >= 1 && ch <= 13) mesh_service_set_channel(ch);
            s_state.pending_start = true;
        }
        s_state.pending = true;
        s_state.pending_secs = HS_CONFIRM_SECS;
        furi_timer_start(s_state.confirm_timer, furi_ms_to_ticks(1000));
        refresh_button(app);
        consumed = true;
        break;
    }

    case WlanAppCustomEventMeshHandshakeBack:
        scene_manager_previous_scene(app->scene_manager);
        consumed = true;
        break;

    case WlanAppCustomEventMeshFeatureList: {
        if(memcmp(app->mesh_pending.mac, s_state.client.mac, MESH_MAC_LEN) != 0) {
            consumed = true;
            break;
        }
        s_state.running_mask = app->mesh_pending.running_mask;
        app->mesh_action_running_mask = s_state.running_mask;
        if(app->mesh_pending.rx_channel) {
            app->mesh_action_channel = app->mesh_pending.rx_channel;
            wlan_mesh_handshake_view_set_channel(
                app->mesh_handshake_view, app->mesh_action_channel);
        }
        confirm_if_done(app);
        refresh_button(app);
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
            confirm_if_done(app);
            refresh_button(app);
        }
        consumed = true;
        break;
    }

    default:
        break;
    }
    return consumed;
}

void wlan_app_scene_mesh_handshake_on_exit(void* context) {
    UNUSED(context);
    if(s_state.query_timer) {
        furi_timer_stop(s_state.query_timer);
        furi_timer_free(s_state.query_timer);
        s_state.query_timer = NULL;
    }
    if(s_state.confirm_timer) {
        furi_timer_stop(s_state.confirm_timer);
        furi_timer_free(s_state.confirm_timer);
        s_state.confirm_timer = NULL;
    }
    s_state.pending = false;
}