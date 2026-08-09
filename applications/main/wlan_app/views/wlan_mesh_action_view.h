#pragma once

#include <gui/view.h>
#include "../helpers/mesh_service.h"

typedef struct WlanMeshActionView WlanMeshActionView;

typedef void (*WlanMeshActionViewCallback)(uint32_t event, void* context);

WlanMeshActionView* wlan_mesh_action_view_alloc(void);
void wlan_mesh_action_view_free(WlanMeshActionView* view);
View* wlan_mesh_action_view_get_view(WlanMeshActionView* view);

void wlan_mesh_action_view_set_callback(
    WlanMeshActionView* view,
    WlanMeshActionViewCallback callback,
    void* context);

void wlan_mesh_action_view_set_client(WlanMeshActionView* view, const char* name);
void wlan_mesh_action_view_set_channel(WlanMeshActionView* view, uint8_t channel);
void wlan_mesh_action_view_set_label(WlanMeshActionView* view, const char* label);
void wlan_mesh_action_view_set_overlay(WlanMeshActionView* view, const char* text);