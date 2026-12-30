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
// Notes: Docs/code-notes/libraryPage.md - "// notes §k" refers there.

#ifndef __LIBRARY_PAGE_H__
#define __LIBRARY_PAGE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "panelConfig.h"

void library_page_render(tArea area, const tPanelLibrary * library, tRectangle place);

bool library_page_press(tCoord at, bool extend);
bool library_page_pointer(tCoord at);      // true: a drag of its own took it
void library_page_release(tCoord at);
bool library_page_holding(void);
void library_page_scroll(double dy);
bool library_page_key(int key, int action);
bool library_page_char(unsigned int codepoint);

// notes §2: both with the layout held
bool library_page_hear(const uint8_t * data, uint32_t length);  // MIDI thread; true: a sound it had asked for
bool library_page_can_step(void);                               // notes §6: sounds held here that this instrument can be sent
void library_page_step(int delta);                              // the layout held
bool library_page_loaded(char * label, size_t length);          // false: what is shown is not known to be one of the list's
void library_page_flush(void);                                  // UI thread, each frame; the next request when it is due
bool library_page_reading(void);                                // the layout held
void library_page_forget(void);                                 // before a layout load: the old instrument is asked nothing more

#ifdef __cplusplus
}
#endif

#endif // __LIBRARY_PAGE_H__
