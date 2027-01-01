/*
 * SynthPatchLibEdit - what each control does, for its tooltip.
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

#ifndef __PANEL_HELP_H__
#define __PANEL_HELP_H__

#include <stdbool.h>

#include "panelConfig.h"

#ifdef __cplusplus
extern "C" {
#endif

// Notes: Docs/code-notes/panelHelp.md

// The layout's own words for a dial, else the ones every synth shares; NULL where neither has any
const char * panel_help_find(const tPanelConfig * config, const tPanelSection * section, const tPanelDial * dial);

// "section / label: value" and what it does, over `area`; straight after the dial is drawn. section NULL: looked for
void panel_help_tip(tRectangle area, tPanelConfig * config, const tPanelSection * section, const tPanelDial * dial, uint32_t value);

// A front panel's button by its legend: the layout's words for PANEL, else those of the usual buttons
const char * panel_help_button(const tPanelConfig * config, const char * legend);

// Words for one thing by where it stands and its name, for what is not a dial
const char * panel_help_own(const tPanelConfig * config, const char * where, const char * name);      // the layout file's, NULL for none
const char * panel_help_words(const tPanelConfig * config, const char * where, const char * name);

#ifdef __cplusplus
}
#endif

#endif // __PANEL_HELP_H__
