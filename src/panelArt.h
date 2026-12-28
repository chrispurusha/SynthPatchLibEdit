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


#ifndef __PANEL_ART_H__
#define __PANEL_ART_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "panelConfig.h"

// The drawn pages for `configFile`'s device, if there are any. The layout must be loaded.
void panel_art_load(const char * configFile);

// Before the layout is freed: nothing may point into it afterwards.
void panel_art_unload(void);

uint32_t panel_art_page_count(void);
const char * panel_art_page_name(uint32_t index);

// The drawing for a page, or NULL. `shown` says whether a section of the layout is showing.
typedef bool (*tPanelArtShown)(const tPanelSection * section, int32_t variant);
typedef struct sPanelArtPage tPanelArtPage;

const tPanelArtPage * panel_art_find(const char * page, int32_t variant, tPanelArtShown shown);
// What the pages' own switch is called: the file's `switch` line
const char * panel_art_switch_name(void);

// A slider or drawbar being held: the pointer's moves go to it until the release.
bool panel_art_dragging(void);
void panel_art_drag(tCoord coord);
void panel_art_release(void);

void panel_art_render(tPanelConfig * config, const tPanelArtPage * page, tRectangle area);

#ifdef __cplusplus
}
#endif

#endif // __PANEL_ART_H__
