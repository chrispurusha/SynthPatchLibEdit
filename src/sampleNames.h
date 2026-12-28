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
// Notes: Docs/code-notes/sampleNames.md - "// notes §k" refers there.

#ifndef __SAMPLE_NAMES_H__
#define __SAMPLE_NAMES_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define SAMPLE_BANK_ID         16
#define SAMPLE_BANK_CHOICES    128 // two a bank: mono, then stereo

// notes §1. `kind`: 1 = multisamples, 3 = drum samples
void sample_names_want(void);                                                                             // the bank list, once a connection
void sample_names_reset(void);                                                                            // a new connection
bool sample_names_reply(const uint8_t * decoded, uint32_t length, uint32_t kind, const uint8_t * bankId); // true: a bank list, so the bank dials want reading again
bool sample_names_next_request(uint32_t * kind, uint8_t * bankId);                                        // what to ask for next, if anything

const char * sample_name(uint32_t kind, const uint8_t * bankId, uint32_t number);                         // NULL until it is known; asks for it
int32_t sample_bank_choice(const uint8_t * bankId);                                                       // -1 = not in the list
bool sample_bank_id(uint32_t choice, uint8_t * bankId);
uint32_t sample_bank_names(char(**names)[32]);                                                            // how many

#ifdef __cplusplus
}
#endif

#endif // __SAMPLE_NAMES_H__
