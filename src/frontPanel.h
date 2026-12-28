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

#ifndef __FRONT_PANEL_H__
#define __FRONT_PANEL_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "panelConfig.h"
#include "synthlibFrontPanel.h"
#include "synthlibPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FRONT_PANEL_PAGE    "Front Panel"

// notes §2: which dial of the layout one of a panel's parameters is
typedef struct {
    uint32_t     param;
    const char * dial;   // its id, or "@80", "@bend": a controller played and not stored. Twice for one: the second while the first is disabled
    const char * page;   // a pageVariant's tab, NULL for its base's
} tFrontPanelDial;

typedef struct {
    const char *                name;              // the layout's "frontPanel" line
    const tSynthLibFrontPanel * panel;
    const tFrontPanelDial *     dials;
    uint32_t                    dialCount;
    tSynthLibParam *            params;            // filled from the layout, for the panel's own use
    uint32_t                    paramCount;
    void (*loaded)(void);                          // the layout is in and the dials are found
    // notes §3: parameters that are not one dial; true for one it has dealt with
    bool (*get)(uint32_t param, const double * values, double * out);
    bool (*set)(uint32_t param, double normalized);
} tFrontPanelDef;

// frontPanel<Synth>.c each; name NULL where AllAlike was not there to build it from
extern const tFrontPanelDef gFrontPanelSn2;
extern const tFrontPanelDef gFrontPanelTi;
extern const tFrontPanelDef gFrontPanelP2;
extern const tFrontPanelDef gFrontPanelNl3;
extern const tFrontPanelDef gFrontPanelVoyager;
extern const tFrontPanelDef gFrontPanelZ1;
extern const tFrontPanelDef gFrontPanelMinitaur;

// The page
void front_panel_unbind(void);                              // before a layout is replaced
void front_panel_bind(void);                                // after: the one its "frontPanel" line names
bool front_panel_present(void);
void front_panel_render(tRectangle area);

// The mouse, in the canvas's own units
void front_panel_press(tCoord at);
bool front_panel_release(tCoord at, const void * held, bool repeated);
void front_panel_scroll(double by);                         // slides a panel too wide to show whole
bool front_panel_holding(void);                             // a knob, wheel, pad or key
bool front_panel_drags_blind(void);                         // the pointer may be hidden and locked meanwhile
void front_panel_pointer(tCoord at, bool drag);             // drag false: only where it is now

// For the panels' own code
const double * front_panel_values(void);
void front_panel_edit(void * user, uint32_t param, double normalized);
void front_panel_bind_dial(uint32_t param, tPanelDial * dial, int32_t variant);
int32_t front_panel_variant(const char * page);
uint32_t front_panel_dial(const char * id, uint32_t missing); // a dial's shown value
void front_panel_set_dial(const char * id, uint32_t value);
bool front_panel_is_list(uint32_t param);                     // its values have names
bool front_panel_unit_text(uint32_t param, const double * values, char * out, size_t len);
void front_panel_play_key(void * user, int note, double velocity);

void front_panel_rest(char * label, size_t labelLen, char * name, size_t nameLen);
void front_panel_rest_lines(void * user, char * upper, char * lower, size_t len);
int front_panel_program(void);                                // from 1; 0 not known
int front_panel_banks(void);
void front_panel_load(int number);
void front_panel_step(int direction);
void front_panel_step_bank(int direction);
void front_panel_load_browser(void);
void front_panel_store_browser(void);
void front_panel_reload(void);
void front_panel_rename(void);
const char * front_panel_sound_name(void);

#ifdef __cplusplus
}
#endif

#endif // __FRONT_PANEL_H__
