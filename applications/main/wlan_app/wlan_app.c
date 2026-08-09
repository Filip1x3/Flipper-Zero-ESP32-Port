#include "wlan_app.h"
#include "wlan_html_inject.h"
#include "wlan_cred_sniff.h"
#include "wlan_hal.h"
#include "wlan_netcut.h"
#include "helpers/mesh_capture.h"

#include <esp_heap_caps.h>
#include <string.h>

#define MESH_OVERLAY_MS 3000

/* Mesh-Callback (Mesh-Service-Worker-Task): Daten in app->mesh_pending legen,
 * passendes Mesh-Custom-Event feuern. Global verarbeitet in wlan_app_custom_event_callback
 * (Result/Overlay unabhängig von der aktiven Scene). */
void wlan_mesh_event_cb(const MeshEventData* ev, void* ctx) {
    WlanApp* app = ctx;
    if(!app) return;
    app->mesh_pending = *ev;

    uint32_t custom;
    switch(ev->type) {
    case MeshEventDiscoverResponse: custom = WlanAppCustomEventMeshDiscoverRsp; break;
    case MeshEventPairResponse:     custom = WlanAppCustomEventMeshPairRsp; break;
    case MeshEventFeatureList:      custom = WlanAppCustomEventMeshFeatureList; break;
    case MeshEventFeatureStatus:    custom = WlanAppCustomEventMeshFeatureStatus; break;
    case MeshEventResult:           custom = WlanAppCustomEventMeshResult; break;
    default:                        return;
    }
    view_dispatcher_send_custom_event(app->view_dispatcher, custom);
}

/* Result-Overlay auf ALLEN Mesh-Views setzen — nur die gerade aktive zeichnet. */
static void wlan_mesh_set_overlay_all(WlanApp* app, const char* text) {
    wlan_mesh_clients_view_set_overlay(app->mesh_clients_view, text);
    wlan_mesh_action_view_set_overlay(app->mesh_action_view, text);
    wlan_mesh_device_view_set_overlay(app->mesh_device_view, text);
    wlan_mesh_wifi_view_set_overlay(app->mesh_wifi_view, text);
    wlan_mesh_handshake_view_set_overlay(app->mesh_handshake_view, text);
}

static void wlan_mesh_overlay_timer_cb(void* ctx) {
    WlanApp* app = ctx;
    view_dispatcher_send_custom_event(app->view_dispatcher, WlanAppCustomEventMeshOverlayExpire);
}

/* Client-Name per MAC aus clients.txt (für den pcap-Dateinamen). */
static void wlan_mesh_client_name(const uint8_t mac[MESH_MAC_LEN], char* out, size_t out_sz) {
    MeshPeer list[MESH_CLIENTS_MAX];
    size_t n = 0;
    mesh_config_load_clients(list, &n);
    for(size_t i = 0; i < n; ++i) {
        if(memcmp(list[i].mac, mac, MESH_MAC_LEN) == 0) {
            strncpy(out, list[i].name, out_sz - 1);
            out[out_sz - 1] = '\0';
            return;
        }
    }
    strncpy(out, "buddy", out_sz - 1);
    out[out_sz - 1] = '\0';
}

static void wlan_mesh_on_result(WlanApp* app) {
    static uint8_t* blob = NULL;
    if(!blob) blob = heap_caps_malloc(1400, MALLOC_CAP_SPIRAM);
    if(!blob) return;
    uint8_t mac[MESH_MAC_LEN];
    uint8_t id = 0;
    uint16_t len = 0;

    while(mesh_take_result(mac, &id, blob, 1400, &len)) {
        mesh_send_result_ack(mac, id);

        bool dup = app->mesh_last_result_valid && app->mesh_last_result_id == id &&
                   memcmp(app->mesh_last_result_mac, mac, MESH_MAC_LEN) == 0;
        if(dup) continue;

        char name[36];
        wlan_mesh_client_name(mac, name, sizeof(name));
        mesh_capture_write_handshake(name, blob, len);

        memcpy(app->mesh_last_result_mac, mac, MESH_MAC_LEN);
        app->mesh_last_result_id = id;
        app->mesh_last_result_valid = true;

        wlan_mesh_set_overlay_all(app, "Handshake received");
        if(app->mesh_overlay_timer)
            furi_timer_start(app->mesh_overlay_timer, furi_ms_to_ticks(MESH_OVERLAY_MS));
    }
}

static bool wlan_app_custom_event_callback(void* context, uint32_t event) {
    furi_assert(context);
    WlanApp* app = context;

    if(event == WlanAppCustomEventMeshResult) {
        wlan_mesh_on_result(app);
        return true;
    }
    if(event == WlanAppCustomEventMeshOverlayExpire) {
        wlan_mesh_set_overlay_all(app, NULL);
        return true;
    }
    return scene_manager_handle_custom_event(app->scene_manager, event);
}

static bool wlan_app_back_event_callback(void* context) {
    furi_assert(context);
    WlanApp* app = context;
    return scene_manager_handle_back_event(app->scene_manager);
}

static void wlan_app_tick_event_callback(void* context) {
    furi_assert(context);
    WlanApp* app = context;
    scene_manager_handle_tick_event(app->scene_manager);
}

static WlanApp* wlan_app_alloc(void) {
    WlanApp* app = malloc(sizeof(WlanApp));

    app->gui = furi_record_open(RECORD_GUI);
    app->scene_manager = scene_manager_alloc(&wlan_app_scene_handlers, app);
    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, wlan_app_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, wlan_app_back_event_callback);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, wlan_app_tick_event_callback, 250);
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);

    app->submenu = submenu_alloc();
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewSubmenu, submenu_get_view(app->submenu));

    app->widget = widget_alloc();
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewWidget, widget_get_view(app->widget));

    app->loading = loading_alloc();
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewLoading, loading_get_view(app->loading));

    app->popup = popup_alloc();
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewPopup, popup_get_view(app->popup));

    app->text_input = text_input_alloc();
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewTextInput, text_input_get_view(app->text_input));

    app->variable_item_list = variable_item_list_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher,
        WlanAppViewVariableItemList,
        variable_item_list_get_view(app->variable_item_list));

    app->view_lan = wlan_lan_view_alloc();
    wlan_lan_view_set_view_dispatcher(app->view_lan, app->view_dispatcher);
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewLan, app->view_lan);

    app->view_connect = wlan_connect_view_alloc();
    wlan_connect_view_set_view_dispatcher(app->view_connect, app->view_dispatcher);
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewConnect, app->view_connect);

    app->view_portscan = wlan_portscan_view_alloc();
    view_set_context(app->view_portscan, app->view_dispatcher);
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewPortscan, app->view_portscan);

    app->view_handshake = wlan_handshake_view_alloc();
    view_set_context(app->view_handshake, app->view_dispatcher);
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewHandshake, app->view_handshake);

    app->view_handshake_channel = wlan_handshake_channel_view_alloc();
    view_set_context(app->view_handshake_channel, app->view_dispatcher);
    view_dispatcher_add_view(
        app->view_dispatcher, WlanAppViewHandshakeChannel, app->view_handshake_channel);

    app->view_deauther = wlan_deauther_view_alloc();
    view_set_context(app->view_deauther, app->view_dispatcher);
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewDeauther, app->view_deauther);

    app->sniffer_view_obj = wlan_sniffer_view_alloc();
    app->view_sniffer = wlan_sniffer_view_get_view(app->sniffer_view_obj);
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewSniffer, app->view_sniffer);

    app->evil_portal_view_obj = wlan_evil_portal_view_alloc();
    app->view_evil_portal = wlan_evil_portal_view_get_view(app->evil_portal_view_obj);
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewEvilPortal, app->view_evil_portal);

    app->evil_portal_captured_view_obj = wlan_evil_portal_captured_view_alloc();
    app->view_evil_portal_captured =
        wlan_evil_portal_captured_view_get_view(app->evil_portal_captured_view_obj);
    view_dispatcher_add_view(
        app->view_dispatcher, WlanAppViewEvilPortalCaptured, app->view_evil_portal_captured);

    app->live_creds_view_obj = wlan_live_creds_view_alloc();
    app->view_live_creds = wlan_live_creds_view_get_view(app->live_creds_view_obj);
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewLiveCreds, app->view_live_creds);

    app->view_sd_update = wlan_sd_update_view_alloc();
    view_set_context(app->view_sd_update, app->view_dispatcher);
    view_dispatcher_add_view(app->view_dispatcher, WlanAppViewSdUpdate, app->view_sd_update);

    app->mesh_clients_view = wlan_mesh_clients_view_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, WlanAppViewMeshClients, wlan_mesh_clients_view_get_view(app->mesh_clients_view));
    app->mesh_action_view = wlan_mesh_action_view_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, WlanAppViewMeshAction, wlan_mesh_action_view_get_view(app->mesh_action_view));
    app->mesh_device_view = wlan_mesh_device_view_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, WlanAppViewMeshDevice, wlan_mesh_device_view_get_view(app->mesh_device_view));
    app->mesh_wifi_view = wlan_mesh_wifi_view_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher, WlanAppViewMeshWifi, wlan_mesh_wifi_view_get_view(app->mesh_wifi_view));
    app->mesh_handshake_view = wlan_mesh_handshake_view_alloc();
    view_dispatcher_add_view(
        app->view_dispatcher,
        WlanAppViewMeshHandshake,
        wlan_mesh_handshake_view_get_view(app->mesh_handshake_view));
    app->mesh_overlay_timer =
        furi_timer_alloc(wlan_mesh_overlay_timer_cb, FuriTimerTypeOnce, app);
    app->mesh_last_result_valid = false;


    app->ap_records = malloc(sizeof(WlanApRecord) * WLAN_APP_MAX_APS);
    app->ap_count = 0;
    app->ap_selected_index = 0;

    app->devices = malloc(sizeof(WlanDeviceRecord) * WLAN_APP_MAX_DEVICES);
    app->device_count = 0;
    app->device_selected_index = 0;
    app->lan_menu_device_idx = -1;
    app->lan_popup_active = false;
    app->lan_scan_complete = false;

    memset(app->deauth_clients, 0, sizeof(app->deauth_clients));
    app->deauth_client_count = 0;
    app->deauth_auto = false;

    strcpy(app->evil_portal_ssid, "Free WiFi");
    app->evil_portal_channel = 6;
    app->evil_portal_template_index = 0;
    app->evil_portal_templates.count = 0;
    app->evil_portal_valid_ssid[0] = '\0';
    app->evil_portal_valid_pwd[0] = '\0';

    app->connected = false;
    app->target_selected = false;
    memset(&app->connected_ap, 0, sizeof(app->connected_ap));
    memset(&app->target_ap, 0, sizeof(app->target_ap));
    memset(app->password_input, 0, sizeof(app->password_input));

    app->attack_block_internet = false;
    app->attack_throttle = WlanAppThrottleOff;

    app->update_sd_flow = false;
    app->sd_update = wlan_sd_update_alloc();

    app->text_buf = furi_string_alloc();
    app->netcut = wlan_netcut_alloc();
    /* TEMP: log heap right before the 15KB cred_sniff alloc that OOM-crashed. */
    printf(
        "[WLAN] heap before cred_sniff: free=%u largest_block=%u\n",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT));
    app->cred_sniff = wlan_cred_sniff_alloc();
    printf("[WLAN] cred_sniff=%p\n", (void*)app->cred_sniff);
    wlan_netcut_set_cred_sniff(app->netcut, app->cred_sniff);
    wlan_html_inject_set_cred_sniff(app->cred_sniff);

    app->mitm_inject_enabled = true;
    app->mitm_store_cred = true;
    // Default-Payload für "custom". Wird raw als JS am mitm-server /code
    // ausgeliefert; in HTML injizieren wir nur einen <script src=...>-Loader.
    strcpy(app->mitm_inject_code, "alert(1234);");
    app->mitm_payloads.count = 0;
    app->mitm_payload_index = 0; // wird in scene_mitm_menu_on_enter auf "custom" gesetzt

    wlan_handshake_settings_load(&app->hs_settings);

    return app;
}

static void wlan_app_free(WlanApp* app) {
    // Aktive ARP-Spoofs beenden + Restore-Frames senden (deinstalliert auch den
    // L2-Hook, der den Cred-Sniffer referenziert), dann erst cred_sniff freigeben.
    if(app->netcut) {
        wlan_netcut_free(app->netcut);
        app->netcut = NULL;
    }
    if(app->cred_sniff) {
        wlan_cred_sniff_free(app->cred_sniff);
        app->cred_sniff = NULL;
    }
    if(app->sd_update) {
        wlan_sd_update_free(app->sd_update);
        app->sd_update = NULL;
    }
    if(app->mesh_overlay_timer) {
        furi_timer_free(app->mesh_overlay_timer);
        app->mesh_overlay_timer = NULL;
    }
    wlan_hal_stop();

    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewSubmenu);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewWidget);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewLoading);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewPopup);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewTextInput);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewVariableItemList);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewLan);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewConnect);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewPortscan);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewHandshake);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewHandshakeChannel);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewDeauther);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewSniffer);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewEvilPortal);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewEvilPortalCaptured);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewLiveCreds);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewSdUpdate);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewMeshClients);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewMeshAction);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewMeshDevice);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewMeshWifi);
    view_dispatcher_remove_view(app->view_dispatcher, WlanAppViewMeshHandshake);

    submenu_free(app->submenu);
    widget_free(app->widget);
    loading_free(app->loading);
    popup_free(app->popup);
    text_input_free(app->text_input);
    variable_item_list_free(app->variable_item_list);
    wlan_lan_view_free(app->view_lan);
    wlan_connect_view_free(app->view_connect);
    wlan_portscan_view_free(app->view_portscan);
    wlan_handshake_view_free(app->view_handshake);
    wlan_handshake_channel_view_free(app->view_handshake_channel);
    wlan_deauther_view_free(app->view_deauther);
    wlan_sniffer_view_free(app->sniffer_view_obj);
    wlan_evil_portal_view_free(app->evil_portal_view_obj);
    wlan_evil_portal_captured_view_free(app->evil_portal_captured_view_obj);
    wlan_live_creds_view_free(app->live_creds_view_obj);
    wlan_sd_update_view_free(app->view_sd_update);
    wlan_mesh_clients_view_free(app->mesh_clients_view);
    wlan_mesh_action_view_free(app->mesh_action_view);
    wlan_mesh_device_view_free(app->mesh_device_view);
    wlan_mesh_wifi_view_free(app->mesh_wifi_view);
    wlan_mesh_handshake_view_free(app->mesh_handshake_view);

    scene_manager_free(app->scene_manager);
    view_dispatcher_free(app->view_dispatcher);

    free(app->ap_records);
    free(app->devices);
    furi_string_free(app->text_buf);

    furi_record_close(RECORD_GUI);
    app->gui = NULL;
    free(app);
}

int32_t wlan_app(void* args) {
    UNUSED(args);
    WlanApp* app = wlan_app_alloc();
    scene_manager_next_scene(app->scene_manager, WlanAppSceneMain);
    view_dispatcher_run(app->view_dispatcher);
    wlan_app_free(app);
    return 0;
}
