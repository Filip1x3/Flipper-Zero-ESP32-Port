#pragma once

#include <gui/view.h>
#include "../helpers/mesh_service.h"

typedef struct WlanMeshWifiView WlanMeshWifiView;

typedef void (*WlanMeshWifiViewCallback)(uint32_t event, void* context);

WlanMeshWifiView* wlan_mesh_wifi_view_alloc(void);
void wlan_mesh_wifi_view_free(WlanMeshWifiView* view);
View* wlan_mesh_wifi_view_get_view(WlanMeshWifiView* view);

void wlan_mesh_wifi_view_set_callback(
    WlanMeshWifiView* view,
    WlanMeshWifiViewCallback callback,
    void* context);

void wlan_mesh_wifi_view_set_client(WlanMeshWifiView* view, const char* name);
void wlan_mesh_wifi_view_set_channel(WlanMeshWifiView* view, uint8_t channel);
void wlan_mesh_wifi_view_set_overlay(WlanMeshWifiView* view, const char* text);