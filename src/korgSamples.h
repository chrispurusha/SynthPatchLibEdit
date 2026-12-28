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
// Notes: Docs/code-notes/korgSamples.md - "// notes §k" refers there.

#ifndef __KORG_SAMPLES_H__
#define __KORG_SAMPLES_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char name[25];                 // what the instrument will call it, and its files' name
    bool middleCIsC3;              // the note names in WAV file names count from C3 = 60, not C4
} tKorgSamplesWant;

typedef struct {
    uint32_t multisamples;         // stereo ones count once
    uint32_t samples;
    uint64_t bytes;
    char     text[256];            // what was made, and what was left out
} tKorgSamplesMade;

// notes §1: makes <folder>/<name>.KSC and the folder <name> beside it, from a folder of WAV files or a bank SynthLib reads
// (SFZ, E4B, Emulator X). false: why, in made->text
bool korg_samples_make(const char * source, const tKorgSamplesWant * want, const char * folder, tKorgSamplesMade * made);
bool korg_samples_source(const char * name);                        // a bank file it takes, by its extension
void korg_samples_clean_name(const char * name, char out[25]);      // the characters its names may hold

// notes §3: the note a file name tells, -1 for none. C4 = 60
int korg_samples_note_in_name(const char * name);

#ifdef __cplusplus
}
#endif

#endif // __KORG_SAMPLES_H__
