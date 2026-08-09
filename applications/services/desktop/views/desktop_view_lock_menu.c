#include <furi.h>
#include <gui/elements.h>
#include <assets_icons.h>
#include <menu.h>
#include <notification/notification_messages.h>
#include <notification/notification_messages_notes.h>

#include "../desktop_i.h"
#include "desktop_view_lock_menu.h"

#define LOCK_MENU_MAX_ITEMS 6

// Menu items and events are built dynamically from the current toggle states:
//   qFlipper       Enable/Disable (background RPC bridge)   [USB-OTG only]
//   USB-Storage    open the full-screen mass-storage scene  [USB-OTG only]
//   Bluetooth      Enable/Disable

typedef struct {
    const char* label;
    DesktopEvent event;
} LockMenuItem;

static LockMenuItem s_items[LOCK_MENU_MAX_ITEMS];
static uint8_t s_item_count = 0;

// Rows that fit on screen below the status bar (each item is 17px tall).
#define LOCK_MENU_VISIBLE 3
static uint8_t s_top = 0; // index of the first visible item

// Keep the selected item inside the visible window.
static void lock_menu_scroll_to(uint8_t idx) {
    if(idx < s_top) {
        s_top = idx;
    } else if(idx >= s_top + LOCK_MENU_VISIBLE) {
        s_top = idx - LOCK_MENU_VISIBLE + 1;
    }
}

static void lock_menu_build_items(bool usb_available, bool qflipper_on, bool bt_on) {
    s_item_count = 0;

    if(usb_available) {
        s_items[s_item_count++] = (LockMenuItem){
            qflipper_on ? "Disable qFlipper" : "Enable qFlipper",
            DesktopLockMenuEventQflipperToggle};
        s_items[s_item_count++] = (LockMenuItem){"USB-Storage", DesktopLockMenuEventUsbStorage};
    }

    s_items[s_item_count++] = (LockMenuItem){
        bt_on ? "Disable Bluetooth" : "Enable Bluetooth", DesktopLockMenuEventBluetoothToggle};
}

/* ---------------------------------------------------------------------------
 * Momentum Control Center layout
 *
 * 3 columns x 2 rows of 28x28 tiles on the left (row-major index order),
 * brightness + volume as two 12px-wide vertical sliders on the right.
 * -------------------------------------------------------------------------*/

#define CC_SLOT_COUNT 8

typedef enum {
    CcSlotReboot,
    CcSlotUsb,
    CcSlotBluetooth,
    CcSlotSettings,
    CcSlotLock,
    CcSlotQflipper,
    CcSlotBrightness,
    CcSlotVolume,
} CcSlot;

static const NotificationSequence sequence_note_c = {
    &message_note_c5,
    &message_delay_100,
    &message_sound_off,
    NULL,
};

static const Icon* cc_slot_icon(CcSlot slot) {
    switch(slot) {
    case CcSlotQflipper:
        return &I_Rpc_active_7x8;
    case CcSlotUsb:
        return &I_usb_drive_16x20;
    case CcSlotBluetooth:
        return &I_Ble_connected_15x15;
    case CcSlotLock:
        return &I_Lock_7x8;
    case CcSlotSettings:
        return &A_Settings_14;
    case CcSlotReboot:
        return &I_power_19x20;
    case CcSlotBrightness:
        return &I_Pin_star_7x7;
    case CcSlotVolume:
        return &I_Volup_8x6;
    default:
        return NULL;
    }
}

/* Rysuje Ikone maßstabsgetreu vergrößert (scale ×N) mittig bei (cx, cy).
 * Datenformat wie canvas_draw_icon: Byte 0 = Flagge (0x00 = unkomprimiert),
 * danach XBM-Zeilen LSB-first (Bit 0 = linkes Pixel), zeilenweise byte-gerundet. */
static void cc_draw_icon_scaled(Canvas* canvas, const Icon* icon, int cx, int cy, int scale) {
    const uint8_t* data = icon->frames[0] + 1;
    const int row_bytes = (icon->width + 7) / 8;
    for(int y = 0; y < icon->height; ++y) {
        for(int x = 0; x < icon->width; ++x) {
            if(data[y * row_bytes + (x / 8)] & (1u << (x % 8))) {
                canvas_draw_box(canvas, cx + x * scale, cy + y * scale, scale, scale);
            }
        }
    }
}

static void desktop_lock_menu_draw_momentum(Canvas* canvas, DesktopLockMenuViewModel* m) {
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontBatteryPercent);

    int8_t x, y, w, h;
    bool selected, toggle;
    bool enabled = false;
    uint8_t value = 0;
    int8_t total = 58;
    const Icon* icon = NULL;

    for(size_t i = 0; i < CC_SLOT_COUNT; ++i) {
        selected = m->idx == i;
        toggle = (i == CcSlotQflipper) || (i == CcSlotBluetooth);
        if(i < 6) {
            /* row-major: i%3 = column, i/3 = row */
            x = 2 + 32 * (i % 3);
            y = 2 + 32 * (i / 3);
            w = 28;
            h = 28;
            enabled = false;
        } else {
            x = 98 + 16 * (i % 2);
            y = 2;
            w = 12;
            h = 60;
            value = 0;
        }

        icon = cc_slot_icon((CcSlot)i);

        switch(i) {
        case CcSlotQflipper:
            enabled = m->qflipper_on;
            break;
        case CcSlotBluetooth:
            enabled = m->bt_on;
            break;
        case CcSlotBrightness:
            value = total - m->lock_menu->notification->settings.display_brightness * total;
            break;
        case CcSlotVolume:
            value = total - m->lock_menu->notification->settings.speaker_volume * total;
            break;
        default:
            break;
        }

        if(selected) {
            elements_bold_rounded_frame(canvas, x - 1, y - 1, w + 1, h + 1);
        } else {
            canvas_draw_rframe(canvas, x, y, w, h, 5);
        }

        if(i < 6) {
            if(toggle && enabled) {
                canvas_draw_rbox(canvas, x, y, w, h, 5);
                canvas_set_color(canvas, ColorWhite);
            }
if(i == CcSlotLock) {
                /* Zamek ist nur 7x8 — ×2 skalieren ≈ Größe der Settings-Ikone (14px). */
                cc_draw_icon_scaled(canvas, icon, x + (w - 14) / 2, y + (h - 16) / 2, 2);
            } else if(i == CcSlotQflipper) {
                /* Rpc_active_7x8 ebenfalls 7x8 — ebenfalls ×2 skalieren. */
                cc_draw_icon_scaled(canvas, icon, x + (w - 14) / 2, y + (h - 16) / 2, 2);
            } else {
                canvas_draw_icon(
                    canvas,
                    x + (w - icon_get_width(icon)) / 2,
                    y + (h - icon_get_height(icon)) / 2,
                    icon);
            }
            if(toggle && enabled) {
                canvas_set_color(canvas, ColorBlack);
            }
        } else {
            canvas_draw_icon(
                canvas,
                x + (w - icon_get_width(icon)) / 2,
                y + (h - icon_get_height(icon)) / 2,
                icon);
            canvas_set_color(canvas, ColorXOR);
            canvas_draw_box(canvas, x + 1, y + 1 + value, w - 2, h - 2 - value);
            if(selected) {
                canvas_set_color(canvas, ColorBlack);
            } else {
                canvas_set_color(canvas, ColorWhite);
            }
            canvas_draw_dot(canvas, x + 1, y + 1);
            canvas_draw_dot(canvas, x + 1, y + h - 2);
            canvas_draw_dot(canvas, x + w - 2, y + 1);
            canvas_draw_dot(canvas, x + w - 2, y + h - 2);
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_rframe(canvas, x, y, w, h, 5);
        }
    }
}

static void desktop_lock_menu_adjust_value(DesktopLockMenuView* lock_menu, uint8_t idx, int8_t offset) {
    float value;
    switch(idx) {
    case CcSlotBrightness:
        value = lock_menu->notification->settings.display_brightness + 0.05 * offset;
        lock_menu->notification->settings.display_brightness =
            value < 0.00f ? 0.00f : (value > 1.00f ? 1.00f : value);
        lock_menu->save_notification = true;
        /* force_on (not _on): _on short-circuits while the screen is lit. */
        notification_message(lock_menu->notification, &sequence_display_backlight_force_on);
        break;
    case CcSlotVolume:
        value = lock_menu->notification->settings.speaker_volume + 0.05 * offset;
        lock_menu->notification->settings.speaker_volume =
            value < 0.00f ? 0.00f : (value > 1.00f ? 1.00f : value);
        lock_menu->save_notification = true;
        notification_message(lock_menu->notification, &sequence_note_c);
        break;
    default:
        break;
    }
}

static bool desktop_lock_menu_input_momentum(DesktopLockMenuView* lock_menu, InputEvent* event) {
    uint8_t idx = 0;
    bool adjusting = false;
    bool consumed = true;

    with_view_model(
        lock_menu->view,
        DesktopLockMenuViewModel * model,
        {
            adjusting = model->adjusting;
            if((event->type == InputTypeShort) || (event->type == InputTypeRepeat)) {
                if(model->adjusting) {
                    if(event->key == InputKeyUp || event->key == InputKeyDown) {
                        desktop_lock_menu_adjust_value(
                            lock_menu, model->idx, event->key == InputKeyUp ? 1 : -1);
                    } else if(event->key == InputKeyOk && event->type == InputTypeShort) {
                        model->adjusting = false;
                    } else if(event->key == InputKeyBack && event->type == InputTypeShort) {
                        model->adjusting = false;
                    }
                } else {
                    if(event->key == InputKeyUp || event->key == InputKeyLeft) {
                        model->idx = (model->idx == 0) ? CC_SLOT_COUNT - 1 : model->idx - 1;
                    } else if(event->key == InputKeyDown || event->key == InputKeyRight) {
                        model->idx = (model->idx == CC_SLOT_COUNT - 1) ? 0 : model->idx + 1;
                    }
                }
            }
            idx = model->idx;
        },
        true);

    if(!adjusting && event->key == InputKeyOk && event->type == InputTypeShort) {
        switch(idx) {
        case CcSlotQflipper:
            lock_menu->callback(DesktopLockMenuEventQflipperToggle, lock_menu->context);
            break;
        case CcSlotUsb:
            lock_menu->callback(DesktopLockMenuEventUsbStorage, lock_menu->context);
            break;
        case CcSlotBluetooth:
            lock_menu->callback(DesktopLockMenuEventBluetoothToggle, lock_menu->context);
            break;
        case CcSlotLock:
            lock_menu->callback(DesktopLockMenuEventLock, lock_menu->context);
            break;
        case CcSlotSettings:
            lock_menu->callback(DesktopLockMenuEventSettings, lock_menu->context);
            break;
        case CcSlotReboot:
            lock_menu->callback(DesktopLockMenuEventReboot, lock_menu->context);
            break;
        case CcSlotBrightness:
        case CcSlotVolume:
            with_view_model(
                lock_menu->view,
                DesktopLockMenuViewModel * model,
                { model->adjusting = true; },
                true);
            break;
        default:
            break;
        }
    } else if(event->key == InputKeyBack && event->type == InputTypeShort) {
        consumed = false; /* bubble up -> scene exits the lock menu */
    }

    return consumed;
}

void desktop_lock_menu_set_callback(
    DesktopLockMenuView* lock_menu,
    DesktopLockMenuViewCallback callback,
    void* context) {
    furi_assert(lock_menu);
    furi_assert(callback);
    lock_menu->callback = callback;
    lock_menu->context = context;
}

void desktop_lock_menu_set_idx(DesktopLockMenuView* lock_menu, uint8_t idx) {
    furi_assert(idx < LOCK_MENU_MAX_ITEMS);
    with_view_model(
        lock_menu->view, DesktopLockMenuViewModel * model, { model->idx = idx; }, true);
}

void desktop_lock_menu_set_states(
    DesktopLockMenuView* lock_menu,
    bool usb_available,
    bool qflipper_on,
    bool bt_on) {
    lock_menu_build_items(usb_available, qflipper_on, bt_on);
    /* Index nicht resetten — Caller (refresh nach Toggle) erwartet, dass die
     * Selektion stehen bleibt; bei out-of-range clampen wir. */
    with_view_model(
        lock_menu->view,
        DesktopLockMenuViewModel * model,
        {
            model->usb_available = usb_available;
            model->qflipper_on = qflipper_on;
            model->bt_on = bt_on;
            if(lock_screen_get_style() == LockScreenStyleMomentum) {
                if(model->idx >= CC_SLOT_COUNT) model->idx = 0;
            } else {
                if(model->idx >= s_item_count) model->idx = s_item_count - 1;
                lock_menu_scroll_to(model->idx);
            }
        },
        true);
}

static void desktop_lock_menu_draw_default(Canvas* canvas, DesktopLockMenuViewModel* m) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_icon(canvas, -57, 0 + STATUS_BAR_Y_SHIFT, &I_DoorLeft_70x55);
    canvas_draw_icon(canvas, 116, 0 + STATUS_BAR_Y_SHIFT, &I_DoorRight_70x55);

    canvas_set_font(canvas, FontSecondary);
    for(uint8_t row = 0; row < LOCK_MENU_VISIBLE; ++row) {
        uint8_t i = s_top + row;
        if(i >= s_item_count) break;

        canvas_draw_str_aligned(
            canvas,
            64,
            9 + (row * 17) + STATUS_BAR_Y_SHIFT,
            AlignCenter,
            AlignCenter,
            s_items[i].label);

        if(m->idx == i) {
            elements_frame(canvas, 15, 1 + (row * 17) + STATUS_BAR_Y_SHIFT, 98, 15);
        }
    }
}

void desktop_lock_menu_draw_callback(Canvas* canvas, void* model) {
    DesktopLockMenuViewModel* m = model;
    if(lock_screen_get_style() == LockScreenStyleMomentum) {
        desktop_lock_menu_draw_momentum(canvas, m);
    } else {
        desktop_lock_menu_draw_default(canvas, m);
    }
}

View* desktop_lock_menu_get_view(DesktopLockMenuView* lock_menu) {
    furi_assert(lock_menu);
    return lock_menu->view;
}

static bool desktop_lock_menu_input_default(DesktopLockMenuView* lock_menu, InputEvent* event) {
    furi_assert(event);
    furi_assert(lock_menu);

    uint8_t idx = 0;
    bool consumed = false;
    bool update = false;

    with_view_model(
        lock_menu->view,
        DesktopLockMenuViewModel * model,
        {
            if((event->type == InputTypeShort) || (event->type == InputTypeRepeat)) {
                if(event->key == InputKeyUp) {
                    if(model->idx == 0) {
                        model->idx = s_item_count - 1;
                    } else {
                        model->idx--;
                    }
                    update = true;
                    consumed = true;
                } else if(event->key == InputKeyDown) {
                    if(model->idx >= s_item_count - 1) {
                        model->idx = 0;
                    } else {
                        model->idx++;
                    }
                    update = true;
                    consumed = true;
                }
                if(update) lock_menu_scroll_to(model->idx);
            }
            idx = model->idx;
        },
        update);

    if(event->key == InputKeyOk && event->type == InputTypeShort) {
        if(idx < s_item_count) {
            lock_menu->callback(s_items[idx].event, lock_menu->context);
        }
        consumed = true;
    }

    return consumed;
}

bool desktop_lock_menu_input_callback(InputEvent* event, void* context) {
    furi_assert(event);
    furi_assert(context);

    DesktopLockMenuView* lock_menu = context;
    if(lock_screen_get_style() == LockScreenStyleMomentum) {
        return desktop_lock_menu_input_momentum(lock_menu, event);
    }
    return desktop_lock_menu_input_default(lock_menu, event);
}

DesktopLockMenuView* desktop_lock_menu_alloc(void) {
    DesktopLockMenuView* lock_menu = malloc(sizeof(DesktopLockMenuView));
    lock_menu->notification = furi_record_open(RECORD_NOTIFICATION);
    lock_menu->view = view_alloc();
    view_allocate_model(lock_menu->view, ViewModelTypeLocking, sizeof(DesktopLockMenuViewModel));
    with_view_model(
        lock_menu->view,
        DesktopLockMenuViewModel * model,
        { model->lock_menu = lock_menu; },
        false);
    view_set_context(lock_menu->view, lock_menu);
    view_set_draw_callback(lock_menu->view, (ViewDrawCallback)desktop_lock_menu_draw_callback);
    view_set_input_callback(lock_menu->view, desktop_lock_menu_input_callback);

    // Default until the scene fills in real states on enter.
    lock_menu_build_items(false, false, false);

    return lock_menu;
}

void desktop_lock_menu_free(DesktopLockMenuView* lock_menu_view) {
    furi_assert(lock_menu_view);

    view_free(lock_menu_view->view);
    furi_record_close(RECORD_NOTIFICATION);
    free(lock_menu_view);
}
