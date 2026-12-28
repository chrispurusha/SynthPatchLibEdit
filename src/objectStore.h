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

#ifndef __OBJECT_STORE_H__
#define __OBJECT_STORE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "panelConfig.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool busy;
    bool failed;
    char text[200];
} tStoreState;

// UI thread, all but the last
const tStoreObject * object_store_of_block(int32_t block);                                                 // NULL: nothing the layout names
bool object_store_write(const tStoreObject * object, uint32_t offset, uint32_t length, const char * text); // notes §2; false while busy
void object_store_put(const tStoreObject * object, uint32_t bank, uint32_t slot, int32_t mode);            // notes §3, §8
void object_store_list(const tStoreObject * object, uint32_t bank);                                        // notes §4: asks for the bank's names
bool object_store_name(uint32_t slot, char * out, size_t size);                                            // false: not come yet
void object_store_find_here(const tStoreObject * object);                                                  // notes §5
bool object_store_here(uint32_t * bank, uint32_t * slot);                                                  // true once, when that has come
uint32_t object_store_slots(const tStoreObject * object, uint32_t bank);
void object_store_place(const tStoreObject * object, uint32_t bank, uint32_t slot, char * out, size_t size);
void object_store_state(tStoreState * out);
void object_store_flush(void);                                                 // each frame, with the layout held
void object_store_forget(void);                                                // before a layout load

bool object_store_hear(const uint8_t * data, uint32_t length, uint8_t funcId); // MIDI thread; true: it was only for this

#ifdef __cplusplus
}
#endif

#endif // __OBJECT_STORE_H__
