#include "wlan_mesh_device_view.h"

#include <furi.h>
#include <input/input.h>
#include <gui/elements.h>
#include <string.h>

#include "wlan_mesh_view_common.h"
#include "wlan_view_events.h"

#define ROW_H 13
#define ROW_COUNT 2

typedef struct {
    char client_name[MESH_NAME_MAX + 1];
    uint8_t channel;
    uint8_t selected;
    bool identify_running;
    char overlay[24];
} WlanMeshDeviceModel;

struct WlanMeshDeviceView {
    View* view;
    WlanMeshDeviceViewCallback callback;
    void* context;
};

static void draw_callback(Canvas* canvas, void* model) {
    WlanMeshDeviceModel* m = model;
    canvas_clear(canvas);

    mesh_view_draw_header(canvas, m->client_name, m->channel);
    canvas_set_font(canvas, FontSecondary);

    for(uint8_t i = 0; i < ROW_COUNT; ++i) {
        const int y_top = 17 + (i * ROW_H);
        const int y_text = y_top + (ROW_H / 2);
        bool sel = (i == m->selected);
        if(sel) {
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_box(canvas, 0, y_top, 128, ROW_H);
            canvas_set_color(canvas, ColorWhite);
        } else {
            canvas_set_color(canvas, ColorBlack);
        }

        if(i == 0) {
            canvas_draw_str_aligned(canvas, 4, y_text, AlignLeft, AlignCenter, "Identify");
            canvas_draw_str_aligned(
                canvas, 124, y_text, AlignRight, AlignCenter, m->identify_running ? "ON" : "OFF");
        } else {
            canvas_draw_str_aligned(canvas, 4, y_text, AlignLeft, AlignCenter, "Disconnect");
        }
    }
    canvas_set_color(canvas, ColorBlack);

    mesh_view_draw_overlay(canvas, m->overlay);
}

static bool input_callback(InputEvent* event, void* context) {
    WlanMeshDeviceView* v = context;
    bool consumed = false;
    bool update = false;
    uint32_t fire = 0;
    bool should_fire = false;

    with_view_model(
        v->view,
        WlanMeshDeviceModel * m,
        {
            if(event->type == InputTypeShort || event->type == InputTypeRepeat) {
                if(event->key == InputKeyUp) {
                    m->selected = m->selected ? (uint8_t)(m->selected - 1) : (ROW_COUNT - 1);
                    update = true;
                    consumed = true;
                } else if(event->key == InputKeyDown) {
                    m->selected = (uint8_t)((m->selected + 1) % ROW_COUNT);
                    update = true;
                    consumed = true;
                } else if(event->key == InputKeyOk) {
                    if(m->selected == 0) {
                        fire = m->identify_running ? WlanAppCustomEventMeshDeviceIdentifyStop :
                                                     WlanAppCustomEventMeshDeviceIdentifyStart;
                    } else {
                        fire = WlanAppCustomEventMeshDeviceDisconnect;
                    }
                    should_fire = true;
                    consumed = true;
                } else if(event->key == InputKeyBack) {
                    fire = WlanAppCustomEventMeshDeviceBack;
                    should_fire = true;
                    consumed = true;
                }
            }
        },
        update);

    if(should_fire && v->callback) v->callback(fire, v->context);
    return consumed;
}

WlanMeshDeviceView* wlan_mesh_device_view_alloc(void) {
    WlanMeshDeviceView* v = malloc(sizeof(WlanMeshDeviceView));
    v->view = view_alloc();
    v->callback = NULL;
    v->context = NULL;

    view_allocate_model(v->view, ViewModelTypeLocking, sizeof(WlanMeshDeviceModel));
    view_set_context(v->view, v);
    view_set_draw_callback(v->view, draw_callback);
    view_set_input_callback(v->view, input_callback);

    with_view_model(v->view, WlanMeshDeviceModel * m, { memset(m, 0, sizeof(*m)); }, true);
    return v;
}

void wlan_mesh_device_view_free(WlanMeshDeviceView* v) {
    furi_assert(v);
    view_free(v->view);
    free(v);
}

View* wlan_mesh_device_view_get_view(WlanMeshDeviceView* v) {
    furi_assert(v);
    return v->view;
}

void wlan_mesh_device_view_set_callback(
    WlanMeshDeviceView* v,
    WlanMeshDeviceViewCallback callback,
    void* context) {
    furi_assert(v);
    v->callback = callback;
    v->context = context;
}

void wlan_mesh_device_view_set_client(WlanMeshDeviceView* v, const char* name) {
    furi_assert(v);
    with_view_model(
        v->view,
        WlanMeshDeviceModel * m,
        {
            strncpy(m->client_name, name ? name : "", MESH_NAME_MAX);
            m->client_name[MESH_NAME_MAX] = '\0';
        },
        true);
}

void wlan_mesh_device_view_set_channel(WlanMeshDeviceView* v, uint8_t channel) {
    furi_assert(v);
    with_view_model(v->view, WlanMeshDeviceModel * m, { m->channel = channel; }, true);
}

void wlan_mesh_device_view_set_identify_running(WlanMeshDeviceView* v, bool running) {
    furi_assert(v);
    with_view_model(v->view, WlanMeshDeviceModel * m, { m->identify_running = running; }, true);
}

void wlan_mesh_device_view_set_overlay(WlanMeshDeviceView* v, const char* text) {
    furi_assert(v);
    with_view_model(
        v->view,
        WlanMeshDeviceModel * m,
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