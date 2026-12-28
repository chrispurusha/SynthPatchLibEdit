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
// Notes: Docs/code-notes/fileServer.md - "// notes §k" refers there.

#ifndef __FILE_SERVER_WINDOW_H__
#define __FILE_SERVER_WINDOW_H__

#include <stdbool.h>

#include "synthlibPopups.h"

#ifdef __cplusplus
extern "C" {
#endif

// notes §11: the instrument's own drive, over the network
void file_server_window_open(void);
bool file_server_window_pointer(tCoord coord);    // true: it was for the window
const tSynthLibPopup * file_server_window_popup(void);

#ifdef __cplusplus
}
#endif

#endif // __FILE_SERVER_WINDOW_H__
