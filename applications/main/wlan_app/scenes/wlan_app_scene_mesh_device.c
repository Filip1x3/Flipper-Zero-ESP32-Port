/**
 * Mesh-Device-Scene (Master): Device-Aktionen eines gewählten Clients —
 * Identify (start/stop) und Disconnect.
 *
 * Identify-Befehle werden wiederholt, bis der Buddy per FeatureStatus bestätigt
 * (er ist beim Capturen oft off-channel und verpasst sonst einen einmaligen
 * Befehl). Die Anzeige (running?) kommt live aus running_mask.
 */

#include <furi.h>
#include <gui/scene_manager.h>
#include <string.h>

#include "../wlan_app.h"
#include "../views/wlan_mesh_device_view.h"
#include "../helpers/mesh_config.h"
#include "../helpers/mesh_service.h"
#include "scenes.h"

#define QUERY_PERIOD_MS 1500
#define CMD_RETRY_MS    500
#define CMD_MAX_TRIES   16

static struct {
    MeshPeer client;
    uint8_t identify_id;
    uint32_t running_mask;
    FuriTimer* query_timer;
    FuriTimer* cmd_timer;
    int pending_feat;
    bool pending_start;
    uint8_t cmd_tries;
} s_state;

static uint8_t resolve_identify_id(WlanApp* app) {
    for(uint8_t i = 0; i < app->mesh_action_feature_count; ++i) {
        if(strncmp(app->mesh_action_features[i].name, "Identify", 8) == 0) {
            return app->mesh_action_features[i].id;
        }
    }
    return 0;
}

static void push_running(WlanApp* app) {
    bool running = (s_state.running_mask & (1u << s_state.identify_id)) != 0;
    wlan_mesh_device_view_set_identify_running(app->mesh_device_view, running);
}

static void cmd_tick(void* ctx) {
    (void)ctx;
    if(s_state.pending_feat < 0) return;
    if(++s_state.cmd_tries > CMD_MAX_TRIES) {
        s_state.pending_feat = -1;
        if(s_state.cmd_timer) furi_timer_stop(s_state.cmd_timer);
        return;
    }
    if(s_state.pending_start) {
        mesh_send_feature_start(s_state.client.mac, (uint8_t)s_state.pending_feat, NULL, 0);
    } else {
        mesh_send_feature_stop(s_state.client.mac, (uint8_t)s_state.pending_feat);
    }
}

static void query_tick(void* ctx) {
    (void)ctx;
    mesh_send_feature_query(s_state.client.mac);
}

static void device_view_cb(uint32_t event, void* ctx) {
    WlanApp* app = ctx;
    view_dispatcher_send_custom_event(app->view_dispatcher, event);
}

void wlan_app_scene_mesh_device_on_enter(void* context) {
    WlanApp* app = context;

    memset(&s_state, 0, sizeof(s_state));
    s_state.client = app->mesh_action_client;
    s_state.identify_id = resolve_identify_id(app);
    s_state.running_mask = app->mesh_action_running_mask;
    s_state.pending_feat = -1;

    wlan_mesh_device_view_set_callback(app->mesh_device_view, device_view_cb, app);
    wlan_mesh_device_view_set_client(app->mesh_device_view, s_state.client.name);
    wlan_mesh_device_view_set_channel(app->mesh_device_view, app->mesh_action_channel);
    push_running(app);

    mesh_send_feature_query(s_state.client.mac);
    s_state.query_timer = furi_timer_alloc(query_tick, FuriTimerTypePeriodic, app);
    furi_timer_start(s_state.query_timer, furi_ms_to_ticks(QUERY_PERIOD_MS));
    s_state.cmd_timer = furi_timer_alloc(cmd_tick, FuriTimerTypePeriodic, app);

    view_dispatcher_switch_to_view(app->view_dispatcher, WlanAppViewMeshDevice);
}

static void start_cmd(WlanApp* app, bool start) {
    if(start) {
        mesh_send_feature_start(s_state.client.mac, s_state.identify_id, NULL, 0);
    } else {
        mesh_send_feature_stop(s_state.client.mac, s_state.identify_id);
    }
    s_state.pending_feat = s_state.identify_id;
    s_state.pending_start = start;
    s_state.cmd_tries = 0;
    if(s_state.cmd_timer) furi_timer_start(s_state.cmd_timer, furi_ms_to_ticks(CMD_RETRY_MS));
}

bool wlan_app_scene_mesh_device_on_event(void* context, SceneManagerEvent event) {
    WlanApp* app = context;
    bool consumed = false;

    if(event.type != SceneManagerEventTypeCustom) return false;

    switch(event.event) {
    case WlanAppCustomEventMeshDeviceIdentifyStart:
        start_cmd(app, true);
        consumed = true;
        break;

    case WlanAppCustomEventMeshDeviceIdentifyStop:
        start_cmd(app, false);
        consumed = true;
        break;

    case WlanAppCustomEventMeshDeviceDisconnect: {
        mesh_send_disconnect(s_state.client.mac);
        mesh_config_remove_client(s_state.client.mac);
        scene_manager_search_and_switch_to_previous_scene(
            app->scene_manager, WlanAppSceneMeshClients);
        consumed = true;
        break;
    }

    case WlanAppCustomEventMeshDeviceBack:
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
        app->mesh_action_feature_count = app->mesh_pending.feature_count > MESH_FEATURES_MAX ?
                                             MESH_FEATURES_MAX :
                                             app->mesh_pending.feature_count;
        memcpy(
            app->mesh_action_features,
            app->mesh_pending.features,
            app->mesh_action_feature_count * sizeof(MeshFeature));
        push_running(app);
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
            push_running(app);

            if(s_state.pending_feat == (int)fid) {
                bool done = s_state.pending_start ?
                                (app->mesh_pending.feat_state != MeshFeatStateStopped) :
                                (app->mesh_pending.feat_state == MeshFeatStateStopped);
                if(done) {
                    s_state.pending_feat = -1;
                    if(s_state.cmd_timer) furi_timer_stop(s_state.cmd_timer);
                }
            }
        }
        consumed = true;
        break;
    }

    default:
        break;
    }
    return consumed;
}

void wlan_app_scene_mesh_device_on_exit(void* context) {
    UNUSED(context);
    if(s_state.query_timer) {
        furi_timer_stop(s_state.query_timer);
        furi_timer_free(s_state.query_timer);
        s_state.query_timer = NULL;
    }
    if(s_state.cmd_timer) {
        furi_timer_stop(s_state.cmd_timer);
        furi_timer_free(s_state.cmd_timer);
        s_state.cmd_timer = NULL;
    }
    s_state.pending_feat = -1;
}