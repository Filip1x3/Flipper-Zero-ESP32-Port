/**
 * Mesh-Wifi-Scene (Master): Wifi-Aktionen eines gewählten Clients. Derzeit nur
 * "Capture Handshake" → öffnet die Handshake-Scene. Bewusst als eigene Scene,
 * damit weitere Wifi-Features (Scan, Deauth, …) hier ergänzt werden können.
 */

#include <furi.h>
#include <gui/scene_manager.h>

#include "../wlan_app.h"
#include "../views/wlan_mesh_wifi_view.h"
#include "scenes.h"

static void wifi_view_cb(uint32_t event, void* ctx) {
    WlanApp* app = ctx;
    view_dispatcher_send_custom_event(app->view_dispatcher, event);
}

void wlan_app_scene_mesh_wifi_on_enter(void* context) {
    WlanApp* app = context;

    wlan_mesh_wifi_view_set_callback(app->mesh_wifi_view, wifi_view_cb, app);
    wlan_mesh_wifi_view_set_client(app->mesh_wifi_view, app->mesh_action_client.name);
    wlan_mesh_wifi_view_set_channel(app->mesh_wifi_view, app->mesh_action_channel);

    view_dispatcher_switch_to_view(app->view_dispatcher, WlanAppViewMeshWifi);
}

bool wlan_app_scene_mesh_wifi_on_event(void* context, SceneManagerEvent event) {
    WlanApp* app = context;
    bool consumed = false;

    if(event.type != SceneManagerEventTypeCustom) return false;

    switch(event.event) {
    case WlanAppCustomEventMeshWifiCaptureHs:
        scene_manager_next_scene(app->scene_manager, WlanAppSceneMeshHandshake);
        consumed = true;
        break;

    case WlanAppCustomEventMeshWifiBack:
        scene_manager_previous_scene(app->scene_manager);
        consumed = true;
        break;

    default:
        break;
    }
    return consumed;
}

void wlan_app_scene_mesh_wifi_on_exit(void* context) {
    UNUSED(context);
}