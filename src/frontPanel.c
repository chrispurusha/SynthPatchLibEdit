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

// Notes: Docs/code-notes/frontPanel.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "defs.h"
#include "synthlibDefs.h"
#include "types.h"
#include "globalVars.h"
#include "buttonPress.h"
#include "geometry.h"
#include "inputState.h"
#include "panelHelp.h"
#include "tooltip.h"
#include "utilsGraphics.h"
#include "midiComms.h"
#include "mouseHandle.h"
#include "synthBackup.h"
#include "synthComms.h"
#include "synthGraphics.h"
#include "frontPanel.h"

#define MAX_PARAMS         (4096)
#define PAGE_MARGIN        (12.0)
#define MAP_HEIGHT         (32.0)      // of a panel that slides, on the canvas, with its surround
#define MAP_SURROUND       (12.0)
#define PLATE_GAP          (2.0)       // synthlibFrontPanel.c's own
#define SWITCH_PIXELS      (40.0)      // a drag that only turns something on and off
#define DOUBLE_CLICK_S     (0.35)
#define KNOB_TRAVEL        (270.0)     // degrees
#define TURN_RANGE         (1000)
#define BEND               (129)       // after the 128 controllers
#define BEND_STEPS         (16383)
#define PROGRAMS_A_BANK    (128)

typedef struct {
    tPanelDial *    dial;
    tPanelDial *    second;     // while the first is disabled
    tPanelSection * section;
    int32_t         variant;
    uint32_t        played;     // one more than the controller, 0 for a dial
} tBound;

static const tFrontPanelDef *const kPanels[] = {&gFrontPanelSn2, &gFrontPanelTi, &gFrontPanelP2, &gFrontPanelNl3, &gFrontPanelVoyager, &gFrontPanelZ1, &gFrontPanelMinitaur};

static const tFrontPanelDef *      gDef;
static tSynthLibFrontPanel         gPanel;     // the panel's, moved to where the page has room
static double                      gScale    = 1.0;
static tBound                      gBound[MAX_PARAMS];
static double                      gValues[MAX_PARAMS];

static struct {
    bool               on;
    double             value;
    int32_t            steps;
    tCoord             from;
    tCoord             last;
    tSynthLibFrontGrab what;
}                                  gGrab;

static tCoord                      gMouse; // in the panel's units
static uint32_t                    gLastPressed;
static double                      gLastPressAt;

// ---- The parameters - notes §2 ------------------------------------------------------------------------------

static bool derived(uint32_t param, double * out) {
    return (gDef->get != NULL) && gDef->get(param, gValues, out);
}

static bool has(uint32_t param) {
    double unused;

    return (gDef != NULL) && (param < gDef->paramCount) && ((gBound[param].dial != NULL) || (gBound[param].played != 0) || derived(param, &unused));
}

static tPanelDial * live_dial(const tBound * b) {
    tPanelConfig * cfg = synth_panel_config();

    return ((b->second != NULL) && panel_dial_is_disabled(b->dial, cfg) && !panel_dial_is_disabled(b->second, cfg)) ? b->second : b->dial;
}

static uint32_t dial_places(const tBound * b, const tPanelDial * dial) {
    uint32_t max = ((b->variant >= 0) && (dial->variantMax > 0)) ? dial->variantMax : dial->max;

    return (max > 1) ? max : 2;
}

static uint32_t shown_value(const tBound * b) {
    tPanelDial * dial = live_dial(b);

    return (b->variant < 0) ? get_panel_dial_value(dial) : synth_variant_dial_value(dial, b->section, b->variant);
}

static int32_t steps(uint32_t param) {
    if (!has(param)) {
        return 0;
    }

    if (gBound[param].dial != NULL) {
        return (int32_t)dial_places(&gBound[param], live_dial(&gBound[param])) - 1;
    }
    return gDef->params[param].stepCount;
}

static void read_values(void) {
    for (uint32_t i = 0; (gDef != NULL) && (i < gDef->paramCount); i++) {
        if (gBound[i].dial != NULL) {
            gValues[i] = fmin(1.0, (double)shown_value(&gBound[i]) / (dial_places(&gBound[i], live_dial(&gBound[i])) - 1));
        }
    }

    for (uint32_t i = 0; (gDef != NULL) && (gDef->get != NULL) && (i < gDef->paramCount); i++) {
        double value;

        if (derived(i, &value)) {
            gValues[i] = value;
        }
    }
}

const double * front_panel_values(void) {
    return gValues;
}

static void set_variant(int32_t variant) {
    midi_hold_layout(true);
    synth_set_active_page_variant(variant);
    midi_hold_layout(false);
}

static void play_controller(uint32_t controller, double value) {
    if (!gDevice.connected) {
        return;
    }

    if (controller == BEND) {
        int           bend   = (int)lround(value * BEND_STEPS);
        const uint8_t msg[3] = {(uint8_t)(0xE0 | (gDevice.id & 0x0F)), (uint8_t)(bend & 0x7F), (uint8_t)(bend >> 7)};

        (void)midi_send(msg, sizeof(msg));
    } else {
        midi_send_cc(gDevice.id, (uint8_t)controller, (uint8_t)lround(value * 127.0));
    }
}

void front_panel_edit(void * user, uint32_t param, double normalized) {
    double         value = fmin(1.0, fmax(0.0, normalized));

    (void)user;

    if ((gDef == NULL) || (param >= gDef->paramCount)) {
        return;
    }
    const tBound * b     = &gBound[param];

    if ((gDef->set != NULL) && gDef->set(param, value)) {
        // its own dials
    } else if (b->played != 0) {
        if (value != gValues[param]) {
            gValues[param] = value;
            play_controller(b->played - 1, value);
        }
    } else if ((b->dial != NULL) && !live_dial(b)->readOnly) {
        tPanelDial * dial = live_dial(b);
        uint32_t     to   = (uint32_t)lround(value * (dial_places(b, dial) - 1));

        if (b->variant >= 0) {
            set_variant(b->variant);   // the page is the base's: notes §2
        }
        synth_set_panel_dial_value(dial, to);

        if (b->variant >= 0) {
            set_variant(-1);
        }
    }
    read_values();
    synthlib_request_redraw();
}

static bool dial_text(uint32_t param, uint32_t value, char * out, size_t len) {
    const tBound * b    = &gBound[param];

    if (b->dial == NULL) {
        return false;
    }
    tPanelDial *   dial = live_dial(b);

    panel_dial_value_text(synth_panel_config(), dial, value, out, len);

    if ((dial->display != dialDisplayNames) && (strstr(out, " (") != NULL)) {
        *strstr(out, " (") = '\0';   // the value alone, not what goes to the synth for it
    }
    return true;
}

static int32_t text(uint32_t param, char * out, size_t len) {
    int32_t last = steps(param);
    int32_t step = (int32_t)lround(gValues[param] * last);

    if (!dial_text(param, (uint32_t)step, out, len)) {
        snprintf(out, len, "%d", (int)step);
    }
    return step;
}

static void name(uint32_t param, bool full, char * out, size_t len) {
    const char * title = (full && (gBound[param].section != NULL)) ? gBound[param].section->title : "";
    const char * label = (gDef->params[param].title != NULL) ? gDef->params[param].title : "";

    snprintf(out, len, "%s%s%s", title, (title[0] != '\0') ? " " : "", label);
}

bool front_panel_unit_text(uint32_t param, const double * values, char * out, size_t len) {
    const tBound * b    = &gBound[param];

    if (b->dial == NULL) {
        return false;
    }
    tPanelDial *   dial = live_dial(b);

    return panel_dial_scale_text(synth_panel_config(), dial, (uint32_t)lround(values[param] * (dial_places(b, dial) - 1)), out, len);
}

bool front_panel_is_list(uint32_t param) {
    return (gBound[param].dial != NULL) && (gBound[param].dial->display == dialDisplayNames);
}

uint32_t front_panel_dial(const char * id, uint32_t missing) {
    const tPanelDial * dial = find_panel_dial_anywhere(synth_panel_config(), id);

    return (dial != NULL) ? get_panel_dial_value(dial) : missing;
}

void front_panel_set_dial(const char * id, uint32_t value) {
    tPanelDial * dial = find_panel_dial_anywhere(synth_panel_config(), id);

    if (dial != NULL) {
        synth_set_panel_dial_value(dial, value);
        read_values();
    }
}

// ---- Finding them - notes §2 --------------------------------------------------------------------------------

int32_t front_panel_variant(const char * page) {
    const tPanelConfig * cfg = synth_panel_config();

    for (uint32_t v = 0; (page != NULL) && (v < cfg->pageVariantCount); v++) {
        if (strcmp(cfg->pageVariants[v].variant, page) == 0) {
            return (int32_t)v;
        }
    }

    return -1;
}

void front_panel_bind_dial(uint32_t param, tPanelDial * dial, int32_t variant) {
    if ((gDef == NULL) || (param >= gDef->paramCount) || (dial == NULL)) {
        return;
    }
    tBound *         b = &gBound[param];

    if (b->dial != NULL) {
        b->second = dial;
        return;
    }
    b->dial      = dial;
    b->section   = panel_section_of_dial(synth_panel_config(), dial);
    b->variant   = variant;

    tSynthLibParam * p = &gDef->params[param];

    p->id        = param;
    p->title     = dial->label;
    p->stepCount = (int32_t)dial_places(b, dial) - 1;
    p->plainMin  = -(double)dial->displayOffset;
    p->plainMax  = p->plainMin + p->stepCount;
}

static void bind_played(uint32_t param, const char * which) {
    bool bend = strcmp(which, "bend") == 0;

    gBound[param].played          = 1 + (bend ? BEND : (uint32_t)atoi(which));
    gDef->params[param].stepCount = bend ? BEND_STEPS : 127;
    gValues[param]                = bend ? 0.5 : 0.0;
}

void front_panel_unbind(void) {
    gDef     = NULL;
    gGrab.on = false;
    synthlib_button_cancel();
    synthlib_front_panel_close();

    for (uint32_t g = 0; g < SYNTHLIB_FRONT_GROUPS; g++) {
        synthlib_front_panel_select(g, 0);
    }
}

void front_panel_bind(void) {
    const tPanelConfig * cfg = synth_panel_config();

    front_panel_unbind();

    for (uint32_t i = 0; (cfg->frontPanel[0] != '\0') && (i < (sizeof(kPanels) / sizeof(kPanels[0]))); i++) {
        if ((kPanels[i]->name != NULL) && (strcmp(kPanels[i]->name, cfg->frontPanel) == 0) && (kPanels[i]->paramCount <= MAX_PARAMS)) {
            gDef = kPanels[i];
        }
    }

    if (gDef == NULL) {
        return;
    }
    memset(gBound, 0, sizeof(gBound));
    memset(gValues, 0, sizeof(gValues));
    memset(gDef->params, 0, gDef->paramCount * sizeof(gDef->params[0]));

    for (uint32_t i = 0; i < gDef->dialCount; i++) {
        const tFrontPanelDial * d    = &gDef->dials[i];

        if (d->dial[0] == '@') {
            bind_played(d->param, d->dial + 1);
            continue;
        }
        tPanelDial *            dial = find_panel_dial_anywhere(synth_panel_config(), d->dial);

        if (dial == NULL) {
            LOG_ERROR("Front panel %s: the layout has no dial '%s'\n", gDef->name, d->dial);
            continue;
        }
        front_panel_bind_dial(d->param, dial, front_panel_variant(d->page));
    }

    if (gDef->loaded != NULL) {
        gDef->loaded();
    }
    read_values();
}

bool front_panel_present(void) {
    return gDef != NULL;
}

// ---- Turning a knob - notes §5 ------------------------------------------------------------------------------

static bool double_clicked(uint32_t what) {
    double now   = synthlib_front_panel_time();
    bool   again = (what == gLastPressed) && ((now - gLastPressAt) < DOUBLE_CLICK_S);

    gLastPressed = again ? 0 : what;
    gLastPressAt = now;
    return again;
}

static bool grab(void * user, const tSynthLibFrontGrab * what) {
    if (what->turn != NULL) {
        if (!what->places && double_clicked(what->id + 1)) {
            what->turn(user, what->id, what->reset);
            return false;
        }
    } else if (!has(what->paramId) || ((gBound[what->paramId].dial != NULL) && live_dial(&gBound[what->paramId])->readOnly)) {
        return false;
    }
    gGrab.on    = true;
    gGrab.what  = *what;
    gGrab.value = (what->turn != NULL) ? what->at : gValues[what->paramId];
    gGrab.steps = (what->turn != NULL) ? what->steps : steps(what->paramId);
    gGrab.steps = (gGrab.steps > 0) ? gGrab.steps : 1;
    gGrab.from  = gMouse;
    gGrab.last  = gMouse;
    return true;
}

static void grabbed_to(double value) {
    gGrab.value = fmin(1.0, fmax(0.0, value));

    if (gGrab.what.turn != NULL) {
        gGrab.what.turn(NULL, gGrab.what.id, gGrab.value);
        synthlib_request_redraw();
    } else {
        front_panel_edit(NULL, gGrab.what.paramId, gGrab.value);
    }
}

static bool slides(void) {
    return (gGrab.what.slideX != 0.0) || (gGrab.what.slideY != 0.0);
}

static double on_step(double value) {
    return round(fmin(1.0, fmax(0.0, value)) * gGrab.steps) / gGrab.steps;
}

static void drag_slider(void) {
    double moved = (gGrab.what.slideX != 0.0) ? ((gMouse.x - gGrab.from.x) / gGrab.what.slideX) : ((gGrab.from.y - gMouse.y) / gGrab.what.slideY);

    grabbed_to(on_step(gGrab.what.at + (moved * (shift_modifier_held() ? 0.25 : 1.0))));
}

// round its middle, a selector's travel narrower than a knob's
static void drag_round(void) {
    tRectangle dial = gGrab.what.dial;
    double     a    = -gGrab.what.middle * M_PI / 180.0;
    double     cx = dial.coord.x + (dial.size.w / 2.0), cy = dial.coord.y + (dial.size.h / 2.0);
    double     dx = gMouse.x - cx, dy = gMouse.y - cy;
    tCoord     at   = {cx + (dx * cos(a)) - (dy * sin(a)), cy + (dx * sin(a)) + (dy * cos(a))};
    double     turn = (double)angle_to_value(calculate_mouse_angle(at, dial), TURN_RANGE) / (TURN_RANGE - 1.0);

    grabbed_to(on_step(0.5 + ((turn - 0.5) * KNOB_TRAVEL / gGrab.what.sweep)));
}

static void drag_along(tCoord moved) {
    double way    = (synthlib_dial_mode() == eDialModeHorizontal) ? moved.x : -moved.y;
    double pixels = (gGrab.steps == 1) ? SWITCH_PIXELS : dial_drag_pixels_for_full_range((uint32_t)gGrab.steps + 1);

    grabbed_to(gGrab.value + (way * gScale / pixels));   // as far on the screen as any other dial
}

// ---- The page -----------------------------------------------------------------------------------------------

static void undo(bool redo) {
    (void)redo;
}

static const tSynthLibFrontSource kSource = {
    .has  = has,      .values = front_panel_values, .steps = steps, .text = text,
    .name = name,     .edit   = front_panel_edit,   .grab  = grab,  .undo = undo,
    .host = "editor",
};

static bool has_extent(const tSynthLibFrontPart * p) {
    return (p->kind == eSynthLibFrontPlate) || (p->kind == eSynthLibFrontRound) || (p->kind == eSynthLibFrontKeys);
}

// As large as fits, in the middle, and without the plug-ins' blanking plates - notes §1
static void place(tRectangle area) {
    const tSynthLibFrontPanel * from = gDef->panel;
    double                      left = 1e9, right = -1e9, top = 1e9, bottom = -1e9;

    for (uint32_t i = 0; i < from->count; i++) {
        const tSynthLibFrontPart * p = &from->parts[i];

        if (has_extent(p)) {
            left   = fmin(left, (p->x - from->originX) * from->scaleX);
            right  = fmax(right, (p->x + p->w - from->originX) * from->scaleX);
            top    = fmin(top, p->y * from->scaleY);
            bottom = fmax(bottom, (p->y + p->h) * from->scaleY);
        }
    }

    double                      w = area.size.w - (2.0 * PAGE_MARGIN), h = area.size.h - (2.0 * PAGE_MARGIN);

    gScale            = fmax(0.1, fmin(w / (right - left), h / (bottom - top)));
    gPanel            = *from;
    gPanel.x          = ((area.coord.x + (area.size.w / 2.0)) / gScale) - ((left + right) / 2.0);
    gPanel.y          = ((area.coord.y + PAGE_MARGIN) / gScale) - top;
    gPanel.viewWidth  = 0.0;
    gPanel.fillTop    = 0.0;
    gPanel.fillBottom = 0.0;

    if (from->viewWidth > 0.0) {
        double slid = h / (bottom - top + MAP_HEIGHT + MAP_SURROUND);

        if (slid > gScale) {   // too wide to be read whole: as high as fits, slid by its map
            gScale            = slid;
            gPanel.viewWidth  = area.size.w / gScale;
            gPanel.x          = (area.coord.x / gScale) - left;
            gPanel.y          = ((area.coord.y + PAGE_MARGIN) / gScale) - top;
            gPanel.mapHeight  = MAP_HEIGHT;
            gPanel.fillTop    = gPanel.y + top - PLATE_GAP;
            gPanel.fillBottom = gPanel.y + bottom + MAP_HEIGHT + MAP_SURROUND;
        }
    }
}

// notes §1
void front_panel_scroll(double by) {
    if (gDef != NULL) {
        (void)synthlib_front_panel_scroll(&gPanel, by);
        synthlib_request_redraw();
    }
}

// notes §11
static void show_tip(void) {
    tSynthLibFrontUnder under;
    char                text[256];

    if (!tooltip_on() || !synthlib_front_panel_under(&gPanel, &kSource, NULL, gMouse, &under)) {
        return;
    }
    tRectangle          area = {{under.area.coord.x * gScale, under.area.coord.y * gScale}, {under.area.size.w * gScale, under.area.size.h * gScale}};

    if ((under.paramId < MAX_PARAMS) && (gBound[under.paramId].dial != NULL)) {
        const tBound * b = &gBound[under.paramId];

        panel_help_tip(area, synth_panel_config(), b->section, live_dial(b), shown_value(b));
        return;
    }
    const char *        own  = synthlib_front_panel_tip(&gPanel, under.part);
    const char *        name = (own != NULL) ? own : (under.part->text != NULL) ? under.part->text : (under.part->second != NULL) ? under.part->second : "";
    char                legend[64];

    snprintf(legend, sizeof(legend), "%.*s", (int)strcspn(name, "\n"), name);

    for (char * p = legend; *p != '\0'; p++) {   // one in two lines
        *p = (*p == '|') ? ' ' : *p;
    }

    if (legend[0] == '\0') {
        return;
    }
    const char *        help = under.works ? panel_help_own(synth_panel_config(), "PANEL", legend) : "Only on the instrument itself: it does nothing here.";

    if ((help == NULL) && (own != NULL)) {
        tooltip_at(area, own);
        return;
    }
    help = (help != NULL) ? help : panel_help_button(synth_panel_config(), legend);

    if (help != NULL) {
        snprintf(text, sizeof(text), "%s\n%s", legend, help);
        tooltip_at(area, text);
    }
}

void front_panel_render(tRectangle area) {
    if (gDef == NULL) {
        return;
    }
    double       scale = gGlobalGuiScale;
    const void * due   = synthlib_button_repeat_due();

    place(area);
    read_values();

    if (due != NULL) {
        synthlib_front_panel_repeat(&gPanel, &kSource, NULL, due, gMouse);
    }
    gGlobalGuiScale = scale * gScale;
    synthlib_front_panel_draw(&gPanel, &kSource, NULL);
    gGlobalGuiScale = scale;
    show_tip();
    synthlib_request_redraw();   // its lamps blink and its buttons move
}

static tCoord on_panel(tCoord at) {
    return (tCoord){
        at.x / gScale, at.y / gScale
    };
}

void front_panel_press(tCoord at) {
    if (gDef != NULL) {
        gMouse = on_panel(at);
        (void)synthlib_front_panel_press(&gPanel, &kSource, NULL, gMouse);
        synthlib_request_redraw();
    }
}

bool front_panel_holding(void) {
    return gGrab.on || ((gDef != NULL) && synthlib_front_panel_drags());
}

bool front_panel_drags_blind(void) {
    return gGrab.on && !slides() && (synthlib_dial_mode() != eDialModeRotary);
}

bool front_panel_release(tCoord at, const void * held, bool repeated) {
    bool was = gGrab.on;

    if (gDef == NULL) {
        return false;
    }
    gGrab.on = false;
    gMouse   = on_panel(at);
    return synthlib_front_panel_release(&gPanel, &kSource, NULL, held, gMouse, repeated) || was;
}

void front_panel_pointer(tCoord at, bool drag) {
    tCoord to    = on_panel(at);
    tCoord moved = {to.x - gGrab.last.x, to.y - gGrab.last.y};

    gMouse     = to;
    gGrab.last = to;

    if (!drag || (gDef == NULL)) {
        return;
    }

    if (synthlib_front_panel_drags()) {
        synthlib_front_panel_drag_to(&gPanel, &kSource, NULL, gMouse);
        synthlib_request_redraw();
    } else if (gGrab.on && slides()) {
        drag_slider();
    } else if (gGrab.on && (synthlib_dial_mode() == eDialModeRotary)) {
        drag_round();
    } else if (gGrab.on) {
        drag_along(moved);
    }
}

// ---- Programs and keys - notes §4 ---------------------------------------------------------------------------

const char * front_panel_sound_name(void) {
    static char flat[SYNTH_PROG_NAME_MAXLEN];
    size_t      n = 0;

    for (const char * p = gDevice.progName; (*p != '\0') && (n < (sizeof(flat) - 1)); p++) {
        flat[n++] = (*p == '\n') ? ' ' : *p;
    }

    flat[n] = '\0';
    return (n > 0) ? flat : (gDevice.connected ? synth_panel_config()->deviceName : "Not connected");
}

void front_panel_rest(char * label, size_t labelLen, char * nameOut, size_t nameLen) {
    const tPanelConfig * cfg     = synth_panel_config();
    int32_t              program = gDevice.currentProgram;

    if (label != NULL) {
        label[0] = '\0';

        if ((program >= 0) && (cfg->bankCount > 0)) {
            uint32_t bank = (uint32_t)program / PROGRAMS_A_BANK;

            snprintf(label, labelLen, "%s%03d", (bank < cfg->bankCount) ? cfg->banks[bank].name : "?", (int)(program % PROGRAMS_A_BANK));
        } else if (program >= 0) {
            snprintf(label, labelLen, "%d", (int)program + 1);
        }
    }
    snprintf(nameOut, nameLen, "%s", front_panel_sound_name());
}

void front_panel_rest_lines(void * user, char * upper, char * lower, size_t len) {
    (void)user;
    front_panel_rest(upper, len, lower, len);
}

int front_panel_program(void) {
    return (gDevice.currentProgram >= 0) ? ((int)gDevice.currentProgram + 1) : 0;
}

int front_panel_banks(void) {
    return (synth_panel_config()->bankCount > 0) ? (int)synth_panel_config()->bankCount : 1;
}

void front_panel_load(int number) {
    if ((number >= 1) && (number <= (front_panel_banks() * PROGRAMS_A_BANK))) {
        midi_hold_layout(true);
        synth_load_patch_from_bank((uint8_t)((number - 1) / PROGRAMS_A_BANK), (uint32_t)((number - 1) % PROGRAMS_A_BANK) + 1);
        midi_hold_layout(false);
    }
}

void front_panel_step(int direction) {
    if (front_panel_program() > 0) {
        midi_hold_layout(true);
        synth_navigate_preset(direction);
        midi_hold_layout(false);
    }
}

void front_panel_step_bank(int direction) {
    if (front_panel_program() > 0) {
        front_panel_load(front_panel_program() + (direction * PROGRAMS_A_BANK));
    }
}

void front_panel_reload(void) {
    front_panel_load(front_panel_program());
}

void front_panel_load_browser(void) {
    synth_backup_start_name_sweep(eNameSweepPurposeLoad);
}

void front_panel_store_browser(void) {
    synth_backup_start_name_sweep(eNameSweepPurposeStore);
}

void front_panel_rename(void) {
    prog_name_click_handler((tCoord){0.0, 0.0}, eClickPress, NULL);
}

void front_panel_play_key(void * user, int note, double velocity) {
    const uint8_t msg[3] = {(uint8_t)(((velocity > 0.0) ? 0x90 : 0x80) | (gDevice.id & 0x0F)), (uint8_t)(note & 0x7F), (uint8_t)lround(fmin(1.0, fmax(0.0, velocity)) * 127.0)};

    (void)user;

    if (gDevice.connected) {
        (void)midi_send(msg, sizeof(msg));
    }
}
