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

#ifdef __cplusplus
extern "C" {
#endif

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audioFile.h"
#include "waveTable.h"

#define FULL_SCALE       1048575.0  // 21 bits, signed
#define FILE_MOST        (8 * 1024 * 1024)
#define AUDIO_SECONDS    60.0
#define TWO_PI           6.283185307179586

static float clamped(double v) {
    return (float)((v > 1.0) ? 1.0 : (v < -1.0) ? -1.0 : v);
}

// ---- The message - notes §1 ------------------------------------------------------------------------------------

uint32_t wave_table_message(const tWaveFormat * format, const tWaveTable * table, uint32_t wave, uint8_t * out) {
    uint32_t at         = format->headLen;
    size_t   nameLength = strlen(table->name);
    uint32_t sum        = 0;

    memcpy(out, format->head, format->headLen);

    if (format->slotAt >= 0) {
        out[format->slotAt] = (uint8_t)((format->slotFirst + (uint32_t)((table->slot < 0) ? 0 : table->slot)) & 0x7F);
    }

    if (format->waveAt >= 0) {
        out[format->waveAt] = (uint8_t)(wave & 0x7F);
    }

    for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
        uint32_t v = (uint32_t)(int32_t)lround(clamped(table->wave[wave][i]) * FULL_SCALE) & 0x1FFFFF;

        out[at++] = (uint8_t)(v >> 14);
        out[at++] = (uint8_t)((v >> 7) & 0x7F);
        out[at++] = (uint8_t)(v & 0x7F);
    }

    for (uint32_t c = 0; c < format->nameLen; c++) {
        out[at++] = (uint8_t)((c < nameLength) ? (table->name[c] & 0x7F) : ' ');
    }

    for (uint32_t t = 0; t < format->tail; t++) {
        out[at++] = 0;
    }

    for (uint32_t b = format->sumFrom; b < at; b++) {
        sum += out[b];
    }

    out[at++] = (uint8_t)(sum & 0x7F);
    out[at++] = 0xF7;
    return at;
}

bool wave_table_write(const char * path, const tWaveFormat * format, const tWaveTable * table) {
    FILE * file = fopen(path, "wb");
    bool   ok   = (file != NULL);

    for (uint32_t w = 0; ok && (w < WAVE_TABLE_WAVES); w++) {
        uint8_t  message[WAVE_TABLE_MESSAGE];
        uint32_t length = wave_table_message(format, table, w, message);

        ok = (fwrite(message, 1, length, file) == length);
    }

    if (file != NULL) {
        ok = (fclose(file) == 0) && ok;
    }
    return ok;
}

// ---- Harmonics and tools - notes §3 ----------------------------------------------------------------------------

static void harmonic_parts(const float * wave, uint32_t points, uint32_t harmonic, double * cosine, double * sine) {
    *cosine  = 0.0;
    *sine    = 0.0;

    for (uint32_t i = 0; i < points; i++) {
        double angle = TWO_PI * (double)(((uint64_t)i * harmonic) % points) / (double)points;

        *cosine += wave[i] * cos(angle);
        *sine   += wave[i] * sin(angle);
    }

    *cosine *= 2.0 / (double)points;
    *sine   *= 2.0 / (double)points;
}

void wave_harmonics(const float * wave, float * amount, float * phase) {
    for (uint32_t h = 0; h < WAVE_TABLE_HARMONICS; h++) {
        double c = 0.0;
        double s = 0.0;

        harmonic_parts(wave, WAVE_TABLE_POINTS, h + 1, &c, &s);
        amount[h] = (float)hypot(c, s);

        if (phase != NULL) {
            phase[h] = (float)atan2(c, s);
        }
    }
}

void wave_set_harmonic(float * wave, uint32_t harmonic, float amount) {
    double c     = 0.0;
    double s     = 0.0;

    harmonic_parts(wave, WAVE_TABLE_POINTS, harmonic + 1, &c, &s);
    double now   = hypot(c, s);
    double phase = (now > 1e-5) ? atan2(c, s) : 0.0;

    for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
        double angle = TWO_PI * (double)((i * (harmonic + 1)) % WAVE_TABLE_POINTS) / WAVE_TABLE_POINTS;

        wave[i] = (float)(wave[i] - (c * cos(angle)) - (s * sin(angle)) + (amount * sin(angle + phase)));
    }

    // too loud: the whole wave comes down, so its shape stays what the harmonics say
    float  peak  = 0.0f;

    for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
        peak = fmaxf(peak, fabsf(wave[i]));
    }

    for (uint32_t i = 0; (peak > 1.0f) && (i < WAVE_TABLE_POINTS); i++) {
        wave[i] /= peak;
    }
}

static float shape_point(eWaveTool tool, uint32_t i) {
    double t = (i + 0.5) / WAVE_TABLE_POINTS;

    switch (tool) {
        case eWaveTriangle:
            return (float)((t < 0.25) ? (4.0 * t) : (t < 0.75) ? (2.0 - (4.0 * t)) : ((4.0 * t) - 4.0));

        case eWaveSaw:
            return (float)(1.0 - (2.0 * t));

        case eWaveSquare:
            return (t < 0.5) ? 1.0f : -1.0f;

        default:
            return (float)sin(TWO_PI * i / WAVE_TABLE_POINTS);
    }
}

static void wave_apply(float * wave, eWaveTool tool, float peak) {
    float was[WAVE_TABLE_POINTS];

    memcpy(was, wave, sizeof(was));

    for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
        uint32_t before = (i + WAVE_TABLE_POINTS - 1) % WAVE_TABLE_POINTS;
        uint32_t after  = (i + 1) % WAVE_TABLE_POINTS;

        switch (tool) {
            case eWaveSmooth:
                wave[i] = (was[before] + (2.0f * was[i]) + was[after]) * 0.25f;
                break;

            case eWaveNormalise:
                wave[i] = (peak > 0.0f) ? (was[i] / peak) : was[i];
                break;

            case eWaveInvert:
                wave[i] = -was[i];
                break;

            case eWaveReverse:
                wave[i] = was[WAVE_TABLE_POINTS - 1 - i];
                break;

            default:
                wave[i] = shape_point(tool, i);
                break;
        }
    }
}

void wave_table_apply(tWaveTable * table, eWaveTool tool, uint32_t first, uint32_t last) {
    float peak = 0.0f;

    if ((first > last) || (last >= WAVE_TABLE_WAVES)) {
        return;
    }

    if (tool == eWaveFill) {
        for (uint32_t w = first + 1; w < last; w++) {
            float t = (float)(w - first) / (float)(last - first);

            for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
                table->wave[w][i] = table->wave[first][i] + (t * (table->wave[last][i] - table->wave[first][i]));
            }
        }

        return;
    }

    for (uint32_t w = first; w <= last; w++) {
        for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
            peak = fmaxf(peak, fabsf(table->wave[w][i]));
        }
    }

    for (uint32_t w = first; w <= last; w++) {
        wave_apply(table->wave[w], tool, peak);
    }
}

// ---- Reading - notes §2 ----------------------------------------------------------------------------------------

static uint8_t * file_read(const char * path, size_t * size) {
    FILE *    file = fopen(path, "rb");
    uint8_t * data = (file != NULL) ? (uint8_t *)malloc(FILE_MOST) : NULL;

    *size = (data != NULL) ? fread(data, 1, FILE_MOST, file) : 0;

    if (file != NULL) {
        fclose(file);
    }
    return data;
}

static bool message_is_wave(const tWaveFormat * format, const uint8_t * m, uint32_t * slot, uint32_t * wave) {
    for (uint32_t i = 0; i < format->headLen; i++) {
        if (((int32_t)i != format->deviceAt) && ((int32_t)i != format->slotAt) && ((int32_t)i != format->waveAt) && (m[i] != format->head[i])) {
            return false;
        }
    }

    *slot = (format->slotAt >= 0) ? ((uint32_t)m[format->slotAt] - format->slotFirst) : 0;
    *wave = (format->waveAt >= 0) ? m[format->waveAt] : 0;
    return (*slot < format->slots) && (*wave < WAVE_TABLE_WAVES);
}

static void message_take(const tWaveFormat * format, const uint8_t * m, uint32_t wave, tWaveTable * out) {
    const uint8_t * at     = m + format->headLen;
    uint32_t        length = (format->nameLen < WAVE_TABLE_NAME) ? format->nameLen : WAVE_TABLE_NAME;

    for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++, at += 3) {
        int32_t v = ((at[0] & 0x7F) << 14) | ((at[1] & 0x7F) << 7) | (at[2] & 0x7F);

        out->wave[wave][i] = clamped((double)((v ^ 0x100000) - 0x100000) / FULL_SCALE);
    }

    for (uint32_t c = 0; c < length; c++) {
        out->name[c] = (char)(isprint(at[c]) ? at[c] : ' ');
    }

    while ((length > 0) && (out->name[length - 1] == ' ')) {
        length--;
    }
    out->name[length] = '\0';
}

static uint32_t read_messages(const uint8_t * data, size_t size, const tWaveFormat * format, uint32_t which, tWaveTable * out, const char ** why) {
    uint32_t length  = format->headLen + (WAVE_TABLE_POINTS * 3) + format->nameLen + format->tail + 2;
    int32_t  order[128];                    // a slot's place among the tables, by first appearance
    uint32_t tables  = 0;
    uint32_t damaged = 0;

    memset(order, 0xFF, sizeof(order));

    for (size_t at = 0; (at + length) <= size;) {
        const uint8_t * m    = data + at;
        uint32_t        slot = 0;
        uint32_t        wave = 0;
        uint32_t        sum  = 0;

        if ((m[0] != 0xF0) || !message_is_wave(format, m, &slot, &wave)) {
            at++;
            continue;
        }

        for (uint32_t b = format->sumFrom; b < (length - 2); b++) {
            sum += m[b];
        }

        if ((m[length - 1] != 0xF7) || ((sum & 0x7F) != m[length - 2])) {
            damaged++;
            at++;
            continue;
        }

        if (order[slot] < 0) {
            order[slot] = (int32_t)tables++;
        }

        if ((uint32_t)order[slot] == which) {
            out->slot = (int)slot;
            message_take(format, m, wave, out);
        }
        at += length;
    }

    *why = (tables > 0) ? NULL : (damaged > 0) ? "The wavetable in that file is damaged." : "That file holds no wavetable for this instrument.";
    return (damaged > 0) ? 0 : tables;
}

static uint32_t stated_cycle(const char * path) {              // the "clm " chunk some editors write: "<!>2048 ..."
    size_t    size  = 0;
    uint8_t * data  = file_read(path, &size);
    uint32_t  cycle = 0;

    for (size_t at = 12; (data != NULL) && ((at + 8) <= size);) {
        size_t length = (size_t)data[at + 4] | ((size_t)data[at + 5] << 8) | ((size_t)data[at + 6] << 16) | ((size_t)data[at + 7] << 24);

        if (length > (size - at - 8)) {
            break;
        }

        if ((memcmp(data + at, "clm ", 4) == 0) && (length >= 7)) {
            char text[8] = {0};

            memcpy(text, data + at + 11, (length - 3 < 7) ? (length - 3) : 7);
            cycle = (uint32_t)strtoul(text, NULL, 10);
            break;
        }
        at += 8 + length + (length & 1);
    }

    free(data);
    return cycle;
}

// one cycle of any length as 128 points, nothing above the last harmonic folding back
static void cycle_to_wave(const float * cycle, uint32_t length, float * wave) {
    double points[WAVE_TABLE_POINTS] = {0};

    for (uint32_t h = 1; (h <= WAVE_TABLE_HARMONICS) && ((h * 2) < length); h++) {
        double c = 0.0;
        double s = 0.0;

        harmonic_parts(cycle, length, h, &c, &s);

        for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
            double angle = TWO_PI * (double)((i * h) % WAVE_TABLE_POINTS) / WAVE_TABLE_POINTS;

            points[i] += (c * cos(angle)) + (s * sin(angle));
        }
    }

    for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
        wave[i] = (float)points[i];
    }
}

static uint32_t read_audio(const char * path, uint32_t cycle, tWaveTable * out, const char ** why) {
    static char error[128];
    tAudioFile  file = {0};

    if (!audio_file_load(path, AUDIO_SECONDS, &file, error, sizeof(error))) {
        *why = error;
        return 0;
    }

    if (cycle == 0) {
        cycle = stated_cycle(path);
    }

    if ((cycle < 8) || (cycle > file.frames)) {
        cycle = (file.frames <= 4096) ? file.frames : ((file.frames % 2048) == 0) ? 2048 : (file.frames / WAVE_TABLE_WAVES);
        cycle = (cycle > 4096) ? 2048 : cycle;
    }

    if (cycle < 8) {
        audio_file_free(&file);
        *why = "That recording is too short to hold a wave.";
        return 0;
    }
    uint32_t cycles = file.frames / cycle;
    float    peak   = 0.0f;
    float    low[WAVE_TABLE_POINTS];
    float    high[WAVE_TABLE_POINTS];

    for (uint32_t w = 0; w < WAVE_TABLE_WAVES; w++) {          // the cycles spread over the table, morphed between
        double   place = (double)w * (cycles - 1) / (WAVE_TABLE_WAVES - 1);
        uint32_t under = (uint32_t)place;
        uint32_t over  = (under + 1 < cycles) ? (under + 1) : under;
        double   part  = place - under;

        cycle_to_wave(file.data + ((size_t)under * cycle), cycle, low);

        if (part > 1e-9) {
            cycle_to_wave(file.data + ((size_t)over * cycle), cycle, high);
        }

        for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
            out->wave[w][i] = (part > 1e-9) ? (float)(low[i] + (part * (high[i] - low[i]))) : low[i];
            peak            = fmaxf(peak, fabsf(out->wave[w][i]));
        }
    }

    for (uint32_t w = 0; (peak > 1.0f) && (w < WAVE_TABLE_WAVES); w++) {
        for (uint32_t i = 0; i < WAVE_TABLE_POINTS; i++) {
            out->wave[w][i] /= peak;
        }
    }

    audio_file_free(&file);
    return 1;
}

static void name_from_path(const char * path, uint32_t most, char * name) {
    const char * base   = strrchr(path, '/');
    uint32_t     length = 0;

    base         = (base != NULL) ? (base + 1) : path;

    while ((length < most) && (base[length] != '\0') && (strcmp(base + length, strrchr(base, '.') ? strrchr(base, '.') : "") != 0)) {
        name[length] = (char)(isprint((unsigned char)base[length]) ? base[length] : '_');
        length++;
    }
    name[length] = '\0';
}

uint32_t wave_table_read(const char * path, const tWaveFormat * format, uint32_t which, uint32_t cycle, tWaveTable * out, const char ** why) {
    memset(out, 0, sizeof(*out));
    out->slot = -1;

    if (audio_file_is_one(path)) {
        name_from_path(path, (format->nameLen < WAVE_TABLE_NAME) ? format->nameLen : WAVE_TABLE_NAME, out->name);
        return read_audio(path, cycle, out, why);
    }
    size_t    size   = 0;
    uint8_t * data   = file_read(path, &size);

    if (data == NULL) {
        *why = "That file cannot be read.";
        return 0;
    }
    uint32_t  tables = read_messages(data, size, format, which, out, why);

    free(data);
    return tables;
}

#ifdef __cplusplus
}
#endif
