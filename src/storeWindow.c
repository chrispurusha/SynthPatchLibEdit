/*
 * The SynthPatchLibEdit application.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/objectStore.md - "// notes §k" refers there.

#define GL_SILENCE_DEPRECATION    1
#include <GLFW/glfw3.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "defs.h"
#include "synthlibDefs.h"
#include "types.h"
#include "utilsGraphics.h"
#include "geometry.h"
#include "synthlibHost.h"
#include "synthlibGlobals.h"
#include "alertDialog.h"
#include "globalVars.h"
#include "panelConfig.h"
#include "synthGraphics.h"
#include "graphics.h"
#include "objectStore.h"
#include "storeWindow.h"

// notes §7
#define LAYER       (SYNTHLIB_POPUP_LAYER_BROWSERS - 49)    // the question before storing opens in front of it
#define PANEL_W     520.0
#define TITLE_H     26.0
#define PAD         10.0
#define TEXT_H      STANDARD_TEXT_HEIGHT
#define ROW_H       (TEXT_H + 6.0)
#define ROWS        24
#define BANK_W      90.0
#define NUMBER_W    44.0
#define NO_SLOT     UINT32_MAX

typedef enum {
    eThingNone = 0,
    eThingCloseBox,
    eThingBank,
    eThingSlot,
    eThingStore,
    eThingClose
} eThing;

static struct {
    bool                 active;
    tRectangle           panel;
    const tStoreObject * object;
    char                 what[SYNTH_PROG_NAME_MAXLEN];   // the name of what is to be stored
    uint32_t             bank;
    uint32_t             slot;
    int32_t              mode;                           // the instrument's, that the page belongs to
    double               scroll;
    eThing               pressed, hover;
    uint32_t             pressedAt;
} gWin;

// ── Places ────────────────────────────────────────────────────────────────────

static double panel_height(void) {
    return TITLE_H + PAD + ROW_H + (ROWS * ROW_H) + PAD + ROW_H + PAD + ROW_H + PAD + TEXT_H + PAD;
}

static double lists_y(void) {
    return gWin.panel.coord.y + TITLE_H + PAD + ROW_H;
}

static double status_y(void) {
    return lists_y() + (ROWS * ROW_H) + PAD;
}

static double buttons_y(void) {
    return status_y() + ROW_H + PAD;
}

static tRectangle banks_rect(void) {
    return (tRectangle){{
                            gWin.panel.coord.x + PAD, lists_y()
                        }, {
                            BANK_W, ROWS * ROW_H
                        }
    };
}

static tRectangle slots_rect(void) {
    return (tRectangle){{
                            gWin.panel.coord.x + PAD + BANK_W + PAD, lists_y()
                        }, {
                            PANEL_W - BANK_W - (3.0 * PAD), ROWS * ROW_H
                        }
    };
}

static tRectangle button_rect(eThing thing) {
    double width = get_text_width((thing == eThingStore) ? "Store Here..." : "Close", TEXT_H, eNoCache);
    double x     = (thing == eThingStore) ? gWin.panel.coord.x + PAD + 4.0 : gWin.panel.coord.x + PANEL_W - PAD - width - 6.0;

    return (tRectangle){{
                            x, buttons_y()
                        }, {
                            width, TEXT_H
                        }
    };
}

static uint32_t slot_count(void) {
    return object_store_slots(gWin.object, gWin.bank);
}

static double last_scroll(void) {
    return fmax(0.0, (double)slot_count() - ROWS);
}

static uint32_t first_row(void) {
    return (uint32_t)fmax(0.0, fmin(gWin.scroll, last_scroll()));
}

static bool busy(void) {
    tStoreState state;

    object_store_state(&state);
    return state.busy;
}

static bool usable(eThing thing) {
    return (thing != eThingStore) || ((gWin.slot != NO_SLOT) && gDevice.connected && !busy());
}

static eThing thing_at(tCoord coord, uint32_t * at) {
    if (within_rectangle(coord, panel_close_button_rect(gWin.panel))) {
        return eThingCloseBox;
    }

    if (within_rectangle(coord, banks_rect())) {
        *at = (uint32_t)((coord.y - lists_y()) / ROW_H);
        return (*at < gWin.object->bankCount) ? eThingBank : eThingNone;
    }

    if (within_rectangle(coord, slots_rect())) {
        *at = first_row() + (uint32_t)((coord.y - lists_y()) / ROW_H);
        return (*at < slot_count()) ? eThingSlot : eThingNone;
    }

    for (eThing thing = eThingStore; thing <= eThingClose; thing++) {
        if (within_rectangle(coord, draw_button_bounds(button_rect(thing)))) {
            return thing;
        }
    }

    return eThingNone;
}

// ── Drawing ───────────────────────────────────────────────────────────────────

static void text_at(double x, double y, tRgb colour, const char * text) {
    set_rgb_colour(colour);
    render_text(mainArea, (tRectangle){{x, y}, {BLANK_SIZE, TEXT_H}}, text);
}

static void draw_row(double x, double y, double width, bool chosen, bool pressed) {
    if (chosen || pressed) {
        set_rgb_colour(chosen ? (tRgb){0.78, 0.93, 0.78}
                                                         : (tRgb)RGB_GREY_7);
        render_rectangle(mainArea, (tRectangle){{x, y}, {width, ROW_H}});
    }
}

static void draw_lists(void) {
    tRectangle banks = banks_rect();
    tRectangle slots = slots_rect();

    text_at(banks.coord.x + 4.0, lists_y() - ROW_H + 3.0, (tRgb)RGB_BLACK, "Bank");
    text_at(slots.coord.x + 4.0, lists_y() - ROW_H + 3.0, (tRgb)RGB_BLACK, "What is there now");
    set_rgb_colour((tRgb)RGB_WHITE);
    render_rectangle(mainArea, banks);
    render_rectangle(mainArea, slots);

    for (uint32_t b = 0; b < gWin.object->bankCount; b++) {
        double y = banks.coord.y + (b * ROW_H);

        draw_row(banks.coord.x, y, BANK_W, b == gWin.bank, (gWin.pressed == eThingBank) && (gWin.pressedAt == b));
        text_at(banks.coord.x + 4.0, y + 3.0, (tRgb)RGB_BLACK, gWin.object->banks[b].name);
    }

    for (uint32_t v = 0; (v < ROWS) && ((first_row() + v) < slot_count()); v++) {
        uint32_t i = first_row() + v;
        double   y = slots.coord.y + (v * ROW_H);
        char     number[12];
        char     name[64];

        draw_row(slots.coord.x, y, slots.size.w - LIST_SCROLLBAR_WIDTH, i == gWin.slot, (gWin.pressed == eThingSlot) && (gWin.pressedAt == i));
        snprintf(number, sizeof(number), "%03u", (unsigned)i);
        text_at(slots.coord.x + 4.0, y + 3.0, (tRgb)RGB_BACKGROUND_GREY, number);

        if (object_store_name(i, name, sizeof(name))) {
            text_at(slots.coord.x + 4.0 + NUMBER_W, y + 3.0, (tRgb)RGB_BLACK, name);
        }
    }

    render_list_scrollbar(slots, (int32_t)slot_count(), ROWS, gWin.scroll);
}

static void draw_window_button(eThing thing, const char * label, tRgb colour) {
    if (gWin.pressed == thing) {
        draw_button_next_pressed();
    }
    draw_button(mainArea, button_rect(thing), label, !usable(thing) ? (tRgb){0.58, 0.58, 0.60}
                                                                                               : (gWin.pressed == thing) ? (tRgb)RGB_GREY_7 : colour);
}

static const char * hint_of(eThing thing) {
    switch (thing) {
        case eThingBank:
            return "Shows what is in this bank of the instrument";

        case eThingSlot:
            return "Chooses where to store; nothing is written yet";

        case eThingStore:
            return (gWin.slot == NO_SLOT) ? "Choose a place in the list first" : "Asks once more, then writes it into the instrument's memory";

        case eThingClose:
        case eThingCloseBox:
            return "Closes this window; nothing is written";

        default:
            return "";
    }
}

static void take_here(void) {
    uint32_t bank = 0;
    uint32_t slot = 0;

    if (object_store_here(&bank, &slot) && (gWin.slot == NO_SLOT)) {
        if (bank != gWin.bank) {
            gWin.bank = bank;
            object_store_list(gWin.object, bank);
        }
        gWin.slot   = slot;
        gWin.scroll = fmax(0.0, fmin((double)slot - (ROWS / 2), last_scroll()));
    }
}

static void render_window(void) {
    double      renderW = get_render_width() / gGlobalGuiScale;
    double      renderH = get_render_height() / gGlobalGuiScale;
    char        title[PANEL_LABEL_LEN + 80];
    tStoreState state;

    if (!gWin.active) {
        return;
    }
    take_here();
    object_store_state(&state);
    gWin.panel = (tRectangle){{
                                  (renderW - PANEL_W) / 2.0, (renderH - panel_height()) / 2.0
                              }, {
                                  PANEL_W, panel_height()
                              }
    };
    set_rgb_colour((tRgb)RGB_GREY_2);
    render_rectangle(mainArea, (tRectangle){{0.0, 0.0}, {renderW, renderH}});
    snprintf(title, sizeof(title), "Store %s - %s", gWin.object->name, gWin.what);
    draw_panel_chrome(mainArea, gWin.panel, TITLE_H, title);
    draw_panel_close_button(mainArea, gWin.panel, gWin.pressed == eThingCloseBox);
    draw_lists();
    text_at(gWin.panel.coord.x + PAD, status_y() + 3.0, state.failed ? (tRgb){0.55, 0.0, 0.0}
                                                                                              : (tRgb)RGB_BLACK, state.text);
    draw_window_button(eThingStore, "Store Here...", (tRgb)RGB_GREEN_ON);
    draw_window_button(eThingClose, "Close", (tRgb)RGB_BACKGROUND_GREY);
    text_at(gWin.panel.coord.x + PAD, buttons_y() + ROW_H + PAD, (tRgb)RGB_GREY_2, hint_of(gWin.hover));
}

// ── Doing ─────────────────────────────────────────────────────────────────────

static void store_answer(bool yes) {
    if (yes && gWin.active && (gWin.slot != NO_SLOT)) {
        object_store_put(gWin.object, gWin.bank, gWin.slot, gWin.mode);
    }
}

static void ask_store(void) {
    char message[300];
    char place[48];
    char there[64];
    bool known = object_store_name(gWin.slot, there, sizeof(there));

    object_store_place(gWin.object, gWin.bank, gWin.slot, place, sizeof(place));
    snprintf(message, sizeof(message), "Store \"%s\" in %s? %s%s%s is overwritten in the instrument's memory. This can't be undone.", gWin.what, place,
             (known && (there[0] != '\0')) ? "\"" : "", (known && (there[0] != '\0')) ? there : "What is there now", (known && (there[0] != '\0')) ? "\"" : "");
    show_confirm("Store", message, "Store", store_answer);
}

static void close_window(void) {
    gWin.active = false;
    object_store_list(NULL, 0);
}

static void do_thing(eThing thing, uint32_t at) {
    switch (thing) {
        case eThingBank:

            if (at != gWin.bank) {
                gWin.bank   = at;
                gWin.slot   = NO_SLOT;
                gWin.scroll = 0.0;
                object_store_list(gWin.object, at);
            }
            break;

        case eThingSlot:
            gWin.slot = at;
            break;

        case eThingStore:
            ask_store();
            break;

        case eThingClose:
        case eThingCloseBox:
            close_window();
            break;

        default:
            break;
    }
}

// ── The popup ─────────────────────────────────────────────────────────────────

static bool window_active(void) {
    return gWin.active;
}

static bool window_mouse(tCoord coord, tMouseButton button) {
    uint32_t at    = 0;

    if (!gWin.active) {
        return false;
    }
    eThing   thing = thing_at(coord, &at);

    synthlib_request_redraw();

    if (button == mouseButtonLeftDown) {
        if (list_scrollbar_mouse_down(slots_rect(), (int32_t)slot_count(), ROWS, gWin.scroll, coord)) {
            gWin.pressed = eThingNone;
            return true;
        }
        gWin.pressed   = usable(thing) ? thing : eThingNone;
        gWin.pressedAt = at;
    } else if (button == mouseButtonLeftUp) {
        eThing was = gWin.pressed;

        gWin.pressed = eThingNone;

        if (list_scrollbar_dragging()) {
            list_scrollbar_mouse_up();
        } else if ((was == thing) && (at == gWin.pressedAt)) {
            do_thing(thing, at);
        }
    }
    return true;
}

bool store_window_pointer(tCoord coord) {
    uint32_t at    = 0;

    if (!gWin.active || alert_dialog_active()) {
        return false;
    }

    if (list_scrollbar_dragging()) {
        gWin.scroll = list_scrollbar_mouse_drag(coord);
        synthlib_request_redraw();
        return true;
    }
    eThing   thing = thing_at(coord, &at);

    if (thing != gWin.hover) {
        gWin.hover = thing;
        synthlib_request_redraw();
    }
    return true;
}

static bool window_key(int key, int mods, int action) {
    (void)mods;

    if (!gWin.active) {
        return false;
    }

    if ((key == GLFW_KEY_ESCAPE) && (action == GLFW_PRESS)) {
        close_window();
        synthlib_request_redraw();
    }
    return true;
}

static bool window_scroll(double yDelta) {
    if (!gWin.active) {
        return false;
    }
    gWin.scroll = fmax(0.0, fmin(gWin.scroll - yDelta, last_scroll()));
    synthlib_request_redraw();
    return true;
}

static bool window_character(unsigned int codepoint) {
    (void)codepoint;
    return gWin.active;
}

static const tSynthLibPopup kPopup = {
    "store", LAYER, true, window_active, render_window, NULL, window_mouse, window_key, window_scroll, window_character
};

const tSynthLibPopup * store_window_popup(void) {
    return &kPopup;
}

void store_window_forget(void) {
    gWin.active = false;
}

bool store_window_offered(void) {
    const tStoreObject * object = synth_shown_object();

    return gDevice.connected && (object != NULL) && (object->bankCount > 0);
}

void store_window_open(void) {
    if (!store_window_offered()) {
        return;
    }
    memset(&gWin, 0, sizeof(gWin));
    gWin.object = synth_shown_object();
    gWin.slot   = NO_SLOT;
    gWin.mode   = synth_page_mode();
    snprintf(gWin.what, sizeof(gWin.what), "%s", synth_shown_name());
    gWin.active = true;
    object_store_list(gWin.object, gWin.bank);
    object_store_find_here(gWin.object);
    synthlib_request_redraw();
}
