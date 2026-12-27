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
// Notes: Docs/code-notes/waveEditor.md - "// notes §k" refers there.

#ifndef __WAVE_EDITOR_H__
#define __WAVE_EDITOR_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

#include "panelConfig.h"

void wave_editor_render(tArea area, const tPanelWaves * waves, tRectangle place);   // notes §4

bool wave_editor_press(tCoord at, bool extend);
bool wave_editor_pointer(tCoord at);      // true: a drag of its own took it
void wave_editor_release(tCoord at);
bool wave_editor_holding(void);
bool wave_editor_key(int key, int action);
bool wave_editor_char(unsigned int codepoint);

void wave_editor_flush_send(void);        // notes §5: each frame; the next wave when it is due

#ifdef __cplusplus
}
#endif

#endif // __WAVE_EDITOR_H__
