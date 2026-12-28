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
// Notes: Docs/code-notes/panelConfig.h.md §87 - "text" in a layout.

#ifndef __PANEL_TEXT_H__
#define __PANEL_TEXT_H__

#include <stdbool.h>
#include <stdint.h>

#include "panelConfig.h"

#ifdef __cplusplus
extern "C" {
#endif

void panel_text_render(tArea area, tPanelSection * section, tCoord origin, double colWidth, double rowHeight);
bool panel_text_press(tPanelSection ** sections, uint32_t count, tCoord at);  // true: it was for a field
bool panel_text_key(int key, int action);
bool panel_text_char(unsigned int codepoint);
void panel_text_forget(void);                                                 // before a layout load

#ifdef __cplusplus
}
#endif

#endif // __PANEL_TEXT_H__
