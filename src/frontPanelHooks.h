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

// Included by a frontPanel<Synth>.c after the instrument's headers and before its panel: what the panel asks of a
// plug-in is answered by the editor. Notes: Docs/code-notes/frontPanel.md §4

#ifndef __FRONT_PANEL_HOOKS_H__
#define __FRONT_PANEL_HOOKS_H__

#include "presetPanel.h"
#include "synthlibPanelUi.h"

#include "frontPanel.h"

static inline void front_panel_not_here(void) {
}

static inline bool front_panel_never(void) {
    return false;
}

#define synthlib_panel_ui_values      front_panel_values
#define synthlib_panel_ui_comparing(user)    front_panel_never()

#define preset_panel_rest             front_panel_rest
#define preset_panel_name             front_panel_sound_name
#define preset_panel_edited           front_panel_never
#define preset_panel_preset           front_panel_program
#define preset_panel_load             front_panel_load
#define preset_panel_step             front_panel_step
#define preset_panel_step_bank        front_panel_step_bank
#define preset_panel_load_browser     front_panel_load_browser
#define preset_panel_store_browser    front_panel_store_browser
#define preset_panel_revert           front_panel_reload
#define preset_panel_rename           front_panel_rename
#define preset_panel_init_sound       front_panel_not_here
#define preset_panel_compare          front_panel_not_here

#endif // __FRONT_PANEL_HOOKS_H__
