#include "wlan_mesh_wifi_view.h"

#include <furi.h>
#include <input/input.h>
#include <gui/elements.h>
#include <string.h>

#include "wlan_mesh_view_common.h"
#include "wlan_view_events.h"

#define ROW_H 13
#define ROW_COUNT 1

typedef struct {
    char client_name[MESH_NAME_MAX + 1];
    uint8_t channel;
    uint8_t selected;
    char overlay[24];
} WlanMeshWifiModel;

struct WlanMeshWifiView {
    View* view;
    WlanMeshWifiViewCallback callback;
    void* context;
};

static void draw_callback(Canvas* canvas, void* model) {
    WlanMeshWifiModel* m = model;
    canvas_clear(canvas);

    mesh_view_draw_header(canvas, m->client_name, m->channel);
    canvas_set_font(canvas, FontSecondary);

    const int y_top = 17;
    const int y_text = y_top + (ROW_H / 2);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_box(canvas, 0, y_top, 128, ROW_H);
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_str_aligned(canvas, 4, y_text, AlignLeft, AlignCenter, "Capture Handshake");
    canvas_set_color(canvas, ColorBlack);

    mesh_view_draw_overlay(canvas, m->overlay);
}

static bool input_callback(InputEvent* event, void* context) {
    WlanMeshWifiView* v = context;
    bool consumed = false;
    uint32_t fire = 0;
    bool should_fire = false;

    if(event->type == InputTypeShort || event->type == InputTypeRepeat) {
        if(event->key == InputKeyOk) {
            fire = WlanAppCustomEventMeshWifiCaptureHs;
            should_fire = true;
            consumed = true;
        } else if(event->key == InputKeyBack) {
            fire = WlanAppCustomEventMeshWifiBack;
            should_fire = true;
            consumed = true;
        } else if(event->key == InputKeyUp || event->key == InputKeyDown) {
            consumed = true;
        }
    }

    if(should_fire && v->callback) v->callback(fire, v->context);
    return consumed;
}

WlanMeshWifiView* wlan_mesh_wifi_view_alloc(void) {
    WlanMeshWifiView* v = malloc(sizeof(WlanMeshWifiView));
    v->view = view_alloc();
    v->callback = NULL;
    v->context = NULL;

    view_allocate_model(v->view, ViewModelTypeLocking, sizeof(WlanMeshWifiModel));
    view_set_context(v->view, v);
    view_set_draw_callback(v->view, draw_callback);
    view_set_input_callback(v->view, input_callback);

    with_view_model(v->view, WlanMeshWifiModel * m, { memset(m, 0, sizeof(*m)); }, true);
    return v;
}

void wlan_mesh_wifi_view_free(WlanMeshWifiView* v) {
    furi_assert(v);
    view_free(v->view);
    free(v);
}

View* wlan_mesh_wifi_view_get_view(WlanMeshWifiView* v) {
    furi_assert(v);
    return v->view;
}

void wlan_mesh_wifi_view_set_callback(
    WlanMeshWifiView* v,
    WlanMeshWifiViewCallback callback,
    void* context) {
    furi_assert(v);
    v->callback = callback;
    v->context = context;
}

void wlan_mesh_wifi_view_set_client(WlanMeshWifiView* v, const char* name) {
    furi_assert(v);
    with_view_model(
        v->view,
        WlanMeshWifiModel * m,
        {
            strncpy(m->client_name, name ? name : "", MESH_NAME_MAX);
            m->client_name[MESH_NAME_MAX] = '\0';
        },
        true);
}

void wlan_mesh_wifi_view_set_channel(WlanMeshWifiView* v, uint8_t channel) {
    furi_assert(v);
    with_view_model(v->view, WlanMeshWifiModel * m, { m->channel = channel; }, true);
}

void wlan_mesh_wifi_view_set_overlay(WlanMeshWifiView* v, const char* text) {
    furi_assert(v);
    with_view_model(
        v->view,
        WlanMeshWifiModel * m,
        {
            if(text) {
                strncpy(m->overlay, text, sizeof(m->overlay) - 1);
                m->overlay[sizeof(m->overlay) - 1] = '\0';
            } else {
                m->overlay[0] = '\0';
            }
        },
        true);
}