#pragma once

#include <gui/view.h>
#include "../helpers/mesh_service.h"

typedef struct WlanMeshDeviceView WlanMeshDeviceView;

typedef void (*WlanMeshDeviceViewCallback)(uint32_t event, void* context);

WlanMeshDeviceView* wlan_mesh_device_view_alloc(void);
void wlan_mesh_device_view_free(WlanMeshDeviceView* view);
View* wlan_mesh_device_view_get_view(WlanMeshDeviceView* view);

void wlan_mesh_device_view_set_callback(
    WlanMeshDeviceView* view,
    WlanMeshDeviceViewCallback callback,
    void* context);

void wlan_mesh_device_view_set_client(WlanMeshDeviceView* view, const char* name);
void wlan_mesh_device_view_set_channel(WlanMeshDeviceView* view, uint8_t channel);
void wlan_mesh_device_view_set_identify_running(WlanMeshDeviceView* view, bool running);
void wlan_mesh_device_view_set_overlay(WlanMeshDeviceView* view, const char* text);