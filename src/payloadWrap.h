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
// Notes: Docs/code-notes/soundLibrary.md - "// notes §k" refers there.

#ifndef __PAYLOAD_WRAP_H__
#define __PAYLOAD_WRAP_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

// notes §4: bytes of 8 bits in a SysEx message - head, Base64 of an inverted CRC-32 (low byte first) and the bytes, F7
uint32_t payload_wrap(const uint8_t * head, uint32_t headLength, const uint8_t * payload, uint32_t length, uint8_t * out, uint32_t outMost);

// how many bytes there were; 0: another head, damaged, or more than payloadMost
uint32_t payload_unwrap(const uint8_t * head, uint32_t headLength, const uint8_t * message, uint32_t length, uint8_t * payload, uint32_t payloadMost);

#ifdef __cplusplus
}
#endif

#endif // __PAYLOAD_WRAP_H__
