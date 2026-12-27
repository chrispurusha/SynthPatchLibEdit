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

#ifndef __WAVE_TABLE_H__
#define __WAVE_TABLE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define WAVE_TABLE_WAVES        64
#define WAVE_TABLE_POINTS       128
#define WAVE_TABLE_HARMONICS    63
#define WAVE_TABLE_NAME         24
#define WAVE_TABLE_HEAD         16
#define WAVE_TABLE_MESSAGE      (WAVE_TABLE_HEAD + (WAVE_TABLE_POINTS * 3) + WAVE_TABLE_NAME + 16)

typedef struct {
    float wave[WAVE_TABLE_WAVES][WAVE_TABLE_POINTS];   // -1 to 1
    char  name[WAVE_TABLE_NAME + 1];
    int   slot;                                        // from 0; -1 = the file named none
} tWaveTable;

// notes §1: one wave a message
typedef struct {
    uint8_t  head[WAVE_TABLE_HEAD];
    uint32_t headLen;
    int32_t  deviceAt;     // these three: where in head; -1 = nowhere
    int32_t  slotAt;
    int32_t  waveAt;
    uint32_t sumFrom;      // the first byte in the sum
    uint32_t slotFirst;    // the first slot's byte
    uint32_t slots;
    uint32_t nameLen;
    uint32_t tail;         // spare bytes after the name
} tWaveFormat;

uint32_t wave_table_message(const tWaveFormat * format, const tWaveTable * table, uint32_t wave, uint8_t * out);   // its length

// notes §2: `which` counts the tables in the file, from 0; returns how many there are, or 0 with `why`
uint32_t wave_table_read(const char * path, const tWaveFormat * format, uint32_t which, uint32_t cycle, tWaveTable * out, const char ** why);
bool wave_table_write(const char * path, const tWaveFormat * format, const tWaveTable * table);

typedef enum {
    eWaveSine = 0,
    eWaveTriangle,
    eWaveSaw,
    eWaveSquare,
    eWaveSmooth,
    eWaveNormalise,
    eWaveInvert,
    eWaveReverse,
    eWaveFill
} eWaveTool;

void wave_table_apply(tWaveTable * table, eWaveTool tool, uint32_t first, uint32_t last);   // notes §3
void wave_harmonics(const float * wave, float * amount, float * phase);                     // both WAVE_TABLE_HARMONICS long, amount 1 = full scale
void wave_set_harmonic(float * wave, uint32_t harmonic, float amount);                      // from 0; keeps its phase

#ifdef __cplusplus
}
#endif

#endif // __WAVE_TABLE_H__
