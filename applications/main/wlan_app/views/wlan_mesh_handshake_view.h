#pragma once

#include <gui/view.h>
#include "../helpers/mesh_service.h"

typedef struct WlanMeshHandshakeView WlanMeshHandshakeView;

typedef void (*WlanMeshHandshakeViewCallback)(uint32_t event, void* context);

WlanMeshHandshakeView* wlan_mesh_handshake_view_alloc(void);
void wlan_mesh_handshake_view_free(WlanMeshHandshakeView* view);
View* wlan_mesh_handshake_view_get_view(WlanMeshHandshakeView* view);

void wlan_mesh_handshake_view_set_callback(
    WlanMeshHandshakeView* view,
    WlanMeshHandshakeViewCallback callback,
    void* context);

void wlan_mesh_handshake_view_set_client(WlanMeshHandshakeView* view, const char* name);
void wlan_mesh_handshake_view_set_channel(WlanMeshHandshakeView* view, uint8_t channel);
void wlan_mesh_handshake_view_set_capture_channel(WlanMeshHandshakeView* view, uint8_t channel);
uint8_t wlan_mesh_handshake_view_get_capture_channel(WlanMeshHandshakeView* view);
void wlan_mesh_handshake_view_set_capturing(WlanMeshHandshakeView* view, bool capturing);
void wlan_mesh_handshake_view_set_pending(
    WlanMeshHandshakeView* view,
    bool pending,
    uint8_t secs);
void wlan_mesh_handshake_view_set_overlay(WlanMeshHandshakeView* view, const char* text);