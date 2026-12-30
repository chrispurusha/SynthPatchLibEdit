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

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <string.h>

#include "payloadWrap.h"

#define SUM_BYTES    4

static const char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static uint32_t inverted_crc32(const uint8_t * bytes, uint32_t length) {
    uint32_t crc = 0xFFFFFFFFu;

    for (uint32_t i = 0; i < length; i++) {
        crc ^= bytes[i];

        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
        }
    }

    return crc;    // a plain CRC-32 is turned over once more at the end
}

static int32_t digit_of(uint8_t c) {
    const char * at = (c != 0) ? strchr(kDigits, c) : NULL;

    return (at != NULL) ? (int32_t)(at - kDigits) : -1;
}

uint32_t payload_wrap(const uint8_t * head, uint32_t headLength, const uint8_t * payload, uint32_t length, uint8_t * out, uint32_t outMost) {
    uint32_t crc   = inverted_crc32(payload, length);
    uint32_t total = length + SUM_BYTES;
    uint32_t n     = headLength;

    if (headLength + (((total + 2) / 3) * 4) + 1 > outMost) {
        return 0;
    }
    memcpy(out, head, headLength);

    for (uint32_t i = 0; i < total; i += 3) {
        uint32_t three = 0;

        for (uint32_t k = i; k < i + 3; k++) {
            uint32_t byte = (k >= total) ? 0 : (k < SUM_BYTES) ? ((crc >> (8 * k)) & 0xFF) : payload[k - SUM_BYTES];

            three = (three << 8) | byte;
        }

        out[n++] = (uint8_t)kDigits[(three >> 18) & 63];
        out[n++] = (uint8_t)kDigits[(three >> 12) & 63];
        out[n++] = (i + 1 < total) ? (uint8_t)kDigits[(three >> 6) & 63] : '=';
        out[n++] = (i + 2 < total) ? (uint8_t)kDigits[three & 63] : '=';
    }

    out[n++] = 0xF7;
    return n;
}

uint32_t payload_unwrap(const uint8_t * head, uint32_t headLength, const uint8_t * message, uint32_t length, uint8_t * payload, uint32_t payloadMost) {
    uint32_t sum = 0;
    uint32_t n   = 0;       // bytes so far, the sum's among them

    if (  (length < headLength + 9) || (message[length - 1] != 0xF7) || (memcmp(message, head, headLength) != 0)
       || (((length - headLength - 1) % 4) != 0)) {
        return 0;
    }

    for (uint32_t i = headLength; i < length - 1; i += 4) {
        bool     last  = (i + 4 == length - 1);
        uint32_t ends  = (last && (message[i + 3] == '=')) ? ((message[i + 2] == '=') ? 2 : 1) : 0;
        uint32_t three = 0;

        for (uint32_t k = 0; k < 4; k++) {
            int32_t digit = (k + ends >= 4) ? 0 : digit_of(message[i + k]);

            if (digit < 0) {
                return 0;
            }
            three = (three << 6) | (uint32_t)digit;
        }

        for (uint32_t k = 0; k < 3 - ends; k++, n++) {
            uint8_t byte = (uint8_t)(three >> (16 - (8 * k)));

            if (n < SUM_BYTES) {
                sum |= (uint32_t)byte << (8 * n);
            } else if (n - SUM_BYTES < payloadMost) {
                payload[n - SUM_BYTES] = byte;
            } else {
                return 0;
            }
        }
    }

    return ((n > SUM_BYTES) && (sum == inverted_crc32(payload, n - SUM_BYTES))) ? n - SUM_BYTES : 0;
}

#ifdef __cplusplus
}
#endif
