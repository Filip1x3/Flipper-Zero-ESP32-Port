#pragma once

#include <gui/view.h>
#include "wlan_mesh_view_common.h"
#include "../helpers/mesh_config.h"

typedef struct WlanMeshClientsView WlanMeshClientsView;

typedef void (*WlanMeshClientsViewCallback)(uint32_t event, void* context);

WlanMeshClientsView* wlan_mesh_clients_view_alloc(void);
void wlan_mesh_clients_view_free(WlanMeshClientsView* view);
View* wlan_mesh_clients_view_get_view(WlanMeshClientsView* view);

void wlan_mesh_clients_view_set_callback(
    WlanMeshClientsView* view,
    WlanMeshClientsViewCallback callback,
    void* context);

void wlan_mesh_clients_view_set_peers(
    WlanMeshClientsView* view,
    const MeshPeer* peers,
    const bool* paired,
    const char* const* status,
    size_t count);

void wlan_mesh_clients_view_set_pairing(WlanMeshClientsView* view, bool in_progress);
void wlan_mesh_clients_view_set_overlay(WlanMeshClientsView* view, const char* text);
int wlan_mesh_clients_view_get_selected_idx(WlanMeshClientsView* view);