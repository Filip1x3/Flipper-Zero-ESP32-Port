#include "wlan_mesh_clients_view.h"

#include <furi.h>
#include <input/input.h>
#include <gui/elements.h>
#include <string.h>

#include "wlan_mesh_view_common.h"
#include "wlan_view_events.h"

#define LIST_VISIBLE 3
#define ROW_H        12
#define NAME_MAX_CHARS 9
#define STATUS_MAX_CHARS 12

typedef struct {
    MeshPeer peer;
    bool paired;
    char status[STATUS_MAX_CHARS + 1];
} WlanMeshClientsRow;

typedef struct {
    WlanMeshClientsRow rows[MESH_CLIENTS_MAX];
    uint8_t count;
    uint8_t selected;
    uint8_t top;
    bool pairing;
    char overlay[24];
} WlanMeshClientsModel;

struct WlanMeshClientsView {
    View* view;
    WlanMeshClientsViewCallback callback;
    void* context;
};

static void mesh_clients_scroll_to(WlanMeshClientsModel* m, uint8_t idx) {
    if(idx < m->top) {
        m->top = idx;
    } else if(idx >= m->top + LIST_VISIBLE) {
        m->top = idx - LIST_VISIBLE + 1;
    }
}

static void draw_callback(Canvas* canvas, void* model) {
    WlanMeshClientsModel* m = model;

    canvas_clear(canvas);

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 2, AlignCenter, AlignTop, "Clients");
    canvas_draw_line(canvas, 8, 14, 120, 14);

    canvas_set_font(canvas, FontSecondary);
    if(m->count == 0) {
        canvas_draw_str_aligned(canvas, 64, 32, AlignCenter, AlignCenter, "(no clients yet)");
    } else {
        for(uint8_t row = 0; row < LIST_VISIBLE; ++row) {
            uint8_t i = m->top + row;
            if(i >= m->count) break;

            const int y_top = 17 + (row * ROW_H);
            const int y_text = y_top + (ROW_H / 2);

            bool sel = (i == m->selected);
            if(sel) {
                canvas_set_color(canvas, ColorBlack);
                canvas_draw_box(canvas, 0, y_top, 128, ROW_H);
                canvas_set_color(canvas, ColorWhite);
            } else {
                canvas_set_color(canvas, ColorBlack);
            }

            char name_buf[NAME_MAX_CHARS + 1];
            size_t src_len = strnlen(m->rows[i].peer.name, MESH_NAME_MAX);
            size_t cp = src_len > NAME_MAX_CHARS ? NAME_MAX_CHARS : src_len;
            memcpy(name_buf, m->rows[i].peer.name, cp);
            name_buf[cp] = '\0';
            canvas_draw_str_aligned(canvas, 4, y_text, AlignLeft, AlignCenter, name_buf);

            const char* right;
            if(m->rows[i].paired) {
                right = m->rows[i].status[0] ? m->rows[i].status : "Idle";
            } else {
                right = "[pair]";
            }
            canvas_draw_str_aligned(canvas, 124, y_text, AlignRight, AlignCenter, right);
        }
        canvas_set_color(canvas, ColorBlack);
    }

    if(m->pairing) {
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 64, 60, AlignCenter, AlignBottom, "Wait for Accept");
    }

    mesh_view_draw_overlay(canvas, m->overlay);
}

static bool input_callback(InputEvent* event, void* context) {
    WlanMeshClientsView* v = context;
    bool consumed = false;
    bool update = false;
    uint32_t fire = 0;
    bool should_fire = false;

    with_view_model(
        v->view,
        WlanMeshClientsModel * m,
        {
            bool short_rep = (event->type == InputTypeShort || event->type == InputTypeRepeat);
            if(short_rep && event->key == InputKeyUp && m->count > 0) {
                if(m->selected == 0) m->selected = m->count - 1;
                else m->selected--;
                mesh_clients_scroll_to(m, m->selected);
                update = true;
                consumed = true;
            } else if(short_rep && event->key == InputKeyDown && m->count > 0) {
                if(m->selected + 1 >= m->count) m->selected = 0;
                else m->selected++;
                mesh_clients_scroll_to(m, m->selected);
                update = true;
                consumed = true;
            } else if(
                event->type == InputTypeShort && event->key == InputKeyOk && m->count > 0 &&
                !m->pairing) {
                fire = m->rows[m->selected].paired ? WlanAppCustomEventMeshOpenAction :
                                                     WlanAppCustomEventMeshPair;
                should_fire = true;
                consumed = true;
            } else if(
                event->type == InputTypeLong && event->key == InputKeyOk && m->count > 0 &&
                !m->pairing) {
                if(m->rows[m->selected].paired) {
                    fire = WlanAppCustomEventMeshRemove;
                    should_fire = true;
                }
                consumed = true;
            } else if(event->type == InputTypeShort && event->key == InputKeyBack) {
                fire = WlanAppCustomEventMeshClientsBack;
                should_fire = true;
                consumed = true;
            }
        },
        update);

    if(should_fire && v->callback) v->callback(fire, v->context);
    return consumed;
}

WlanMeshClientsView* wlan_mesh_clients_view_alloc(void) {
    WlanMeshClientsView* v = malloc(sizeof(WlanMeshClientsView));
    v->view = view_alloc();
    v->callback = NULL;
    v->context = NULL;

    view_allocate_model(v->view, ViewModelTypeLocking, sizeof(WlanMeshClientsModel));
    view_set_context(v->view, v);
    view_set_draw_callback(v->view, draw_callback);
    view_set_input_callback(v->view, input_callback);

    with_view_model(
        v->view,
        WlanMeshClientsModel * m,
        {
            memset(m, 0, sizeof(*m));
        },
        true);
    return v;
}

void wlan_mesh_clients_view_free(WlanMeshClientsView* v) {
    furi_assert(v);
    view_free(v->view);
    free(v);
}

View* wlan_mesh_clients_view_get_view(WlanMeshClientsView* v) {
    furi_assert(v);
    return v->view;
}

void wlan_mesh_clients_view_set_callback(
    WlanMeshClientsView* v,
    WlanMeshClientsViewCallback callback,
    void* context) {
    furi_assert(v);
    v->callback = callback;
    v->context = context;
}

void wlan_mesh_clients_view_set_peers(
    WlanMeshClientsView* v,
    const MeshPeer* peers,
    const bool* paired,
    const char* const* status,
    size_t count) {
    furi_assert(v);
    if(count > MESH_CLIENTS_MAX) count = MESH_CLIENTS_MAX;
    with_view_model(
        v->view,
        WlanMeshClientsModel * m,
        {
            for(size_t i = 0; i < count; ++i) {
                m->rows[i].peer = peers[i];
                m->rows[i].paired = paired[i];
                const char* st = (status && status[i]) ? status[i] : "";
                strncpy(m->rows[i].status, st, STATUS_MAX_CHARS);
                m->rows[i].status[STATUS_MAX_CHARS] = '\0';
            }
            m->count = (uint8_t)count;
            if(m->selected >= m->count) m->selected = m->count ? m->count - 1 : 0;
            mesh_clients_scroll_to(m, m->selected);
        },
        true);
}

void wlan_mesh_clients_view_set_pairing(WlanMeshClientsView* v, bool in_progress) {
    furi_assert(v);
    with_view_model(v->view, WlanMeshClientsModel * m, { m->pairing = in_progress; }, true);
}

void wlan_mesh_clients_view_set_overlay(WlanMeshClientsView* v, const char* text) {
    furi_assert(v);
    with_view_model(
        v->view,
        WlanMeshClientsModel * m,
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

int wlan_mesh_clients_view_get_selected_idx(WlanMeshClientsView* v) {
    furi_assert(v);
    int idx = -1;
    with_view_model(
        v->view,
        WlanMeshClientsModel * m,
        {
            if(m->count > 0) idx = m->selected;
        },
        false);
    return idx;
}