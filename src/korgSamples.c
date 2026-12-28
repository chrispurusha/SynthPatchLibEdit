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

#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "emuBank.h"
#include "korgSamples.h"

#define PATH_LEN            1200
#define FILES_MAX           1000
#define LAYERS_MAX          16
#define ZONES_MAX           128
#define MULTISAMPLES_MAX    500
#define KEYS                128
#define FIRST_DRUM_KEY      36
#define FILE_NAME_LEN       12            // the 8.3 names the format holds

#define SMD_LOOP_OFF        0x80
#define SMD_NO_2ND_START    0x20
#define RLP_FIXED_PITCH     0x80

typedef struct {
    const tEmuZone * zone;
    uint8_t          top;
} tKey;

typedef struct {
    int32_t  low, high;
    tKey     key[ZONES_MAX];
    uint32_t keys;
    bool     stereo;
} tLayer;

typedef struct {
    char               folder[PATH_LEN];   // where the .KMP files go
    FILE *             list;               // the .KSC
    double             gain;               // for the whole source, so nothing clips
    uint32_t           number;             // the next multisample's
    uint32_t           leftOut;
    tKorgSamplesMade * made;
} tMaking;

// ── Writing ───────────────────────────────────────────────────────────────────

static void put_u32(FILE * f, uint32_t v) {
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};

    fwrite(b, 1, sizeof(b), f);
}

static void put_u8(FILE * f, int v) {
    fputc(v & 0xFF, f);
}

static void put_text(FILE * f, const char * text, uint32_t length) {
    size_t n = strlen(text);

    for (uint32_t i = 0; i < length; i++) {
        fputc((i < n) ? text[i] : ' ', f);
    }
}

static void put_chunk(FILE * f, const char * id, uint32_t size) {
    fwrite(id, 1, 4, f);
    put_u32(f, size);
}

// notes §1: 24 characters, the last two telling the side of a stereo pair
static void side_name(const char * name, const char * side, uint32_t length, char out[25]) {
    if (side[0] == '\0') {
        snprintf(out, 25, "%-*.*s", (int)length, (int)length, name);
    } else {
        snprintf(out, 25, "%-*.*s%s", (int)length - 2, (int)length - 2, name, side);
    }
}

static bool write_sample(const char * path, const char * name, const char * side, uint32_t number, const tEmuSample * s, uint32_t channel, double gain) {
    FILE *   f          = fopen(path, "wb");
    char     shown[25];
    uint32_t last       = (s->frames > 0) ? (s->frames - 1) : 0;
    uint32_t loopStart  = s->looped ? s->loopStart : 0;
    uint32_t loopEnd    = (s->looped && (s->loopEnd > 0)) ? (s->loopEnd - 1) : last;
    int      attributes = s->looped ? 0 : (SMD_LOOP_OFF | SMD_NO_2ND_START);

    if (f == NULL) {
        return false;
    }
    put_chunk(f, "SMP1", 32);
    side_name(name, side, 16, shown);
    put_text(f, shown, 16);
    put_u32(f, 0);
    put_u32(f, loopStart);          // the 2nd start: a program's Start Offset begins here
    put_u32(f, loopStart);
    put_u32(f, loopEnd);

    put_chunk(f, "SMD1", 12 + (s->frames * 2));
    put_u32(f, (uint32_t)lrint(s->rate));
    put_u8(f, attributes);
    put_u8(f, 0);
    put_u8(f, 1);
    put_u8(f, 16);
    put_u32(f, s->frames);

    for (uint32_t i = 0; i < s->frames; i++) {
        long v = lrint((double)s->data[channel][i] * gain * 32768.0);

        v = (v > 32767) ? 32767 : ((v < -32768) ? -32768 : v);
        put_u8(f, (int)(v >> 8));
        put_u8(f, (int)v);
    }

    put_chunk(f, "SNO1", 4);
    put_u32(f, number);
    put_chunk(f, "NAME", 24);
    side_name(name, side, 24, shown);
    put_text(f, shown, 24);

    bool wrote = (ferror(f) == 0);

    return (fclose(f) == 0) && wrote;
}

static double zone_gain(const tEmuZone * z) {
    return pow(10.0, z->volume / 20.0);
}

// Two keys that sound the same sample at the same level share one file
static uint32_t shared_file(const tLayer * layer, uint32_t k) {
    for (uint32_t i = 0; i < k; i++) {
        if ((layer->key[i].zone->sample == layer->key[k].zone->sample) && (layer->key[i].zone->volume == layer->key[k].zone->volume)) {
            return i;
        }
    }

    return k;
}

static bool write_multisample(tMaking * m, const tLayer * layer, const char * name, uint32_t channel) {
    char         stem[FILE_NAME_LEN + 1], path[PATH_LEN + 64], shown[25];
    const char * side   = layer->stereo ? ((channel == 0) ? "-L" : "-R") : "";
    uint32_t     o      = 0;
    bool         looped = false;

    for (const char * c = name; (*c != '\0') && (o < 5); c++) {
        if (isalnum((unsigned char)*c)) {
            stem[o++] = (char)toupper((unsigned char)*c);
        }
    }

    while (o < 5) {
        stem[o++] = '_';
    }
    snprintf(stem + 5, sizeof(stem) - 5, "%03u", (unsigned)(m->number % 1000));

    snprintf(path, sizeof(path), "%s/%s", m->folder, stem);

    if (mkdir(path, 0755) != 0) {
        return false;
    }

    for (uint32_t k = 0; k < layer->keys; k++) {
        const tEmuSample * s = layer->key[k].zone->sample;
        char               sampleName[32];

        looped            = looped || s->looped;

        if (shared_file(layer, k) != k) {
            continue;
        }
        snprintf(sampleName, sizeof(sampleName), "%.17s %03u", name, (unsigned)k);
        snprintf(path, sizeof(path), "%s/%s/MS%03u%03u.KSF", m->folder, stem, (unsigned)(m->number % 1000), (unsigned)k);

        if (!write_sample(path, sampleName, side, k, s, (s->channels > 1) ? channel : 0, m->gain * zone_gain(layer->key[k].zone))) {
            return false;
        }
        m->made->samples += (channel == 0) ? 1 : 0;
        m->made->bytes   += (uint64_t)s->frames * 2;
    }

    snprintf(path, sizeof(path), "%s/%s.KMP", m->folder, stem);
    FILE * f = fopen(path, "wb");

    if (f == NULL) {
        return false;
    }
    put_chunk(f, "MSP1", 18);
    side_name(name, side, 16, shown);
    put_text(f, shown, 16);
    put_u8(f, (int)layer->keys);
    put_u8(f, looped ? 0 : 1);
    put_chunk(f, "NAME", 24);
    side_name(name, side, 24, shown);
    put_text(f, shown, 24);

    put_chunk(f, "RLP1", 18 * layer->keys);

    for (uint32_t k = 0; k < layer->keys; k++) {
        const tEmuZone * z     = layer->key[k].zone;
        long             up    = lrint(z->tune);            // whole semitones move the key it plays unchanged at
        long             root  = z->rootNote - up;
        long             cents = lrint((z->tune - (double)up) * 100.0);
        char             file[FILE_NAME_LEN + 8];

        root = (root < 0) ? 0 : ((root > 127) ? 127 : root);
        snprintf(file, sizeof(file), "MS%03u%03u.KSF", (unsigned)(m->number % 1000), (unsigned)shared_file(layer, k));
        put_u8(f, (int)root | (z->start.fixedPitch ? RLP_FIXED_PITCH : 0));
        put_u8(f, layer->key[k].top);
        put_u8(f, (int)cents);
        put_u8(f, 0);
        put_u8(f, 64);
        put_u8(f, 0);
        put_text(f, file, FILE_NAME_LEN);
    }

    put_chunk(f, "RLP2", 4 * layer->keys);

    for (uint32_t i = 0; i < (4 * layer->keys); i++) {
        put_u8(f, 0);
    }

    put_chunk(f, "RLP3", 6 * layer->keys);

    for (uint32_t i = 0; i < (6 * layer->keys); i++) {
        put_u8(f, 0);
    }

    put_chunk(f, "MNO1", 4);
    put_u32(f, m->number);

    bool wrote = (ferror(f) == 0);

    wrote = (fclose(f) == 0) && wrote;
    fprintf(m->list, "%s.KMP\r\n", stem);
    m->number++;
    return wrote;
}

// ── Zones to keys ─────────────────────────────────────────────────────────────

static int by_top_key(const void * a, const void * b) {
    const tEmuZone *const * x = a;
    const tEmuZone *const * y = b;

    if ((*x)->keyHigh != (*y)->keyHigh) {
        return (*x)->keyHigh - (*y)->keyHigh;
    }
    return ((*x)->voice < (*y)->voice) ? -1 : (((*x)->voice > (*y)->voice) ? 1 : 0);
}

// notes §2: one multisample a velocity range; a key sounds one sample, up to its top key
static uint32_t make_layers(const tEmuPreset * preset, tLayer * layer, uint32_t * leftOut) {
    const tEmuZone ** sorted = calloc(preset->zoneCount + 1, sizeof(*sorted));
    uint32_t          count = 0, layers = 0;

    if (sorted == NULL) {
        return 0;
    }

    for (uint32_t i = 0; i < preset->zoneCount; i++) {
        const tEmuZone * z = &preset->zone[i];

        if (z->release || (z->sample == NULL) || (z->sample->frames == 0) || (z->keyHigh < 0) || (z->keyLow > 127)) {
            (*leftOut)++;
        } else {
            sorted[count++] = z;
        }
    }

    qsort(sorted, count, sizeof(*sorted), by_top_key);

    for (uint32_t i = 0; i < count; i++) {
        const tEmuZone * z   = sorted[i];
        int32_t          top = (z->keyHigh > 127) ? 127 : z->keyHigh;
        uint32_t         l   = 0;

        while ((l < layers) && ((layer[l].low != z->velLow) || (layer[l].high != z->velHigh))) {
            l++;
        }

        if (l == layers) {
            if (layers >= LAYERS_MAX) {
                (*leftOut)++;
                continue;
            }
            memset(&layer[l], 0, sizeof(layer[l]));
            layer[l].low  = z->velLow;
            layer[l].high = z->velHigh;
            layers++;
        }
        tLayer *         to  = &layer[l];

        if ((to->keys >= ZONES_MAX) || ((to->keys > 0) && (top <= to->key[to->keys - 1].top))) {
            (*leftOut)++;               // another sample already has these keys
            continue;
        }
        to->key[to->keys++] = (tKey){
            z, (uint8_t)top
        };
        to->stereo          = to->stereo || (z->sample->channels > 1);
    }

    free(sorted);

    for (uint32_t a = 1; a < layers; a++) {   // softest first
        for (uint32_t b = a; (b > 0) && (layer[b].low < layer[b - 1].low); b--) {
            tLayer swap = layer[b];

            layer[b]     = layer[b - 1];
            layer[b - 1] = swap;
        }
    }

    return layers;
}

static double loudest(const tEmuPreset * preset) {
    double most = 0.0;

    for (uint32_t i = 0; i < preset->zoneCount; i++) {
        const tEmuSample * s    = preset->zone[i].sample;
        double             peak = 0.0;

        if ((s == NULL) || ((i > 0) && (preset->zone[i - 1].sample == s) && (preset->zone[i - 1].volume == preset->zone[i].volume))) {
            continue;
        }

        for (uint32_t c = 0; c < s->channels; c++) {
            for (uint32_t n = 0; n < s->frames; n++) {
                peak = fmax(peak, fabs((double)s->data[c][n]));
            }
        }

        most = fmax(most, peak * zone_gain(&preset->zone[i]));
    }

    return most;
}

static bool write_preset(tMaking * m, const tEmuPreset * preset, const char * name, char * layerText, size_t layerTextLen) {
    tLayer * layer  = calloc(LAYERS_MAX, sizeof(tLayer));
    uint32_t layers = (layer != NULL) ? make_layers(preset, layer, &m->leftOut) : 0;
    double   most   = loudest(preset);
    bool     wrote  = true;
    size_t   used   = 0;

    m->gain = (most > 1.0) ? (1.0 / most) : 1.0;

    for (uint32_t l = 0; wrote && (l < layers) && (m->number < MULTISAMPLES_MAX); l++) {
        char full[32];

        if (layers > 1) {
            snprintf(full, sizeof(full), "%.18s V%u", name, (unsigned)(l + 1));

            if (used < layerTextLen) {
                used += (size_t)snprintf(layerText + used, layerTextLen - used, "%sV%u = velocity %d to %d", (l > 0) ? ", " : "",
                                         (unsigned)(l + 1), (int)layer[l].low, (int)layer[l].high);
            }
        } else {
            snprintf(full, sizeof(full), "%s", name);
        }
        wrote = write_multisample(m, &layer[l], full, 0) && (!layer[l].stereo || write_multisample(m, &layer[l], full, 1));
        m->made->multisamples++;
    }

    free(layer);
    return wrote;
}

// ── A folder of WAV files ─────────────────────────────────────────────────────

typedef struct {
    char name[256];
    int  note;
} tWav;

int korg_samples_note_in_name(const char * name) {
    static const int kStep[7] = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G
    const char *     dot      = strrchr(name, '.');
    const char *     end      = (dot != NULL) ? dot : (name + strlen(name));
    int              note     = -1;

    for (const char * p = name; p < end; p++) {
        const char * q = p;
        char         c = (char)toupper((unsigned char)*p);

        if (((p > name) && isalnum((unsigned char)p[-1])) || (c < 'A') || (c > 'G')) {
            continue;                                     // a note stands apart from the word before it
        }
        int          n = kStep[c - 'A'];

        q++;

        if ((*q == '#') || (*q == 's')) {
            n++;
            q++;
        } else if (*q == 'b') {
            n--;
            q++;
        }

        if (!isdigit((unsigned char)*q) || isalnum((unsigned char)q[1])) {
            continue;
        }
        n   += 12 * ((*q - '0') + 1);
        note = (n <= 127) ? n : note;                     // the last one in the name
    }

    return note;
}

static int number_in_name(const char * name) {
    const char * dot  = strrchr(name, '.');
    const char * end  = (dot != NULL) ? dot : (name + strlen(name));
    int          last = -1;

    for (const char * p = name; p < end;) {
        if (!isdigit((unsigned char)*p)) {
            p++;
            continue;
        }
        const char * from = p;

        while ((p < end) && isdigit((unsigned char)*p)) {
            p++;
        }
        last = (((p - from) >= 2) && ((p - from) <= 3)) ? atoi(from) : -1;
    }

    return ((last >= 0) && (last < KEYS)) ? last : -1;
}

// The key a WAV's own smpl chunk names, -1 none
static int key_in_file(const char * path) {
    FILE *  f   = fopen(path, "rb");
    uint8_t h[24];
    int     key = -1;

    if (f == NULL) {
        return -1;
    }

    if ((fread(h, 1, 12, f) == 12) && (memcmp(h, "RIFF", 4) == 0)) {
        while ((key < 0) && (fread(h, 1, 8, f) == 8)) {
            uint32_t size = (uint32_t)h[4] | ((uint32_t)h[5] << 8) | ((uint32_t)h[6] << 16) | ((uint32_t)h[7] << 24);

            if ((memcmp(h, "smpl", 4) == 0) && (size >= 16)) {
                key = (fread(h, 1, 16, f) == 16) ? h[12] : -1;
                break;
            }

            if ((size > 0x7FFFFFFE) || (fseek(f, (long)(size + (size & 1)), SEEK_CUR) != 0)) {
                break;
            }
        }
    }
    fclose(f);
    return (key < KEYS) ? key : -1;
}

static int by_name(const void * a, const void * b) {
    return strcasecmp(((const tWav *)a)->name, ((const tWav *)b)->name);
}

static int by_note(const void * a, const void * b) {
    const tWav * x = a;
    const tWav * y = b;

    return (x->note != y->note) ? (x->note - y->note) : by_name(a, b);
}

static uint32_t find_wavs(const char * folder, tWav * wav) {
    DIR *           d     = opendir(folder);
    struct dirent * e     = NULL;
    uint32_t        count = 0;

    while ((d != NULL) && ((e = readdir(d)) != NULL) && (count < FILES_MAX)) {
        const char * dot = strrchr(e->d_name, '.');

        if ((e->d_name[0] != '.') && (dot != NULL) && ((strcasecmp(dot, ".wav") == 0) || (strcasecmp(dot, ".wave") == 0))) {
            snprintf(wav[count].name, sizeof(wav[count].name), "%s", e->d_name);
            wav[count++].note = -1;
        }
    }

    if (d != NULL) {
        closedir(d);
    }
    qsort(wav, count, sizeof(*wav), by_name);
    return count;
}

// Notes that place a set of files: most have one, and they are not all the same
static bool notes_tell(const tWav * wav, uint32_t count, int spread) {
    uint32_t have = 0;
    int      low = KEYS, high = -1;

    for (uint32_t i = 0; i < count; i++) {
        if (wav[i].note >= 0) {
            have++;
            low  = (wav[i].note < low) ? wav[i].note : low;
            high = (wav[i].note > high) ? wav[i].note : high;
        }
    }

    return (count == 1) ? (have == 1) : (((have * 2) > count) && ((high - low) >= spread));
}

// notes §3: what tells each file's key, in words for the report
static const char * place_wavs(const char * folder, tWav * wav, uint32_t count, bool middleCIsC3) {
    for (uint32_t i = 0; i < count; i++) {
        int n = korg_samples_note_in_name(wav[i].name);

        wav[i].note = ((n >= 0) && middleCIsC3) ? (((n + 12) < KEYS) ? (n + 12) : -1) : n;
    }

    if (notes_tell(wav, count, 1)) {
        return "keys from the note names";
    }

    for (uint32_t i = 0; i < count; i++) {
        wav[i].note = number_in_name(wav[i].name);
    }

    if ((count > 1) && notes_tell(wav, count, 12)) {
        return "keys from the numbers in the names";
    }

    for (uint32_t i = 0; i < count; i++) {
        char path[PATH_LEN + 300];

        snprintf(path, sizeof(path), "%s/%s", folder, wav[i].name);
        wav[i].note = key_in_file(path);
    }

    if (notes_tell(wav, count, 1)) {
        return "keys from inside the files";
    }

    for (uint32_t i = 0; i < count; i++) {
        wav[i].note = ((FIRST_DRUM_KEY + (int)i) < KEYS) ? (FIRST_DRUM_KEY + (int)i) : -1;
    }

    return "no notes in the names, so one key each from C2 up";
}

static bool bring_file(const char * from, const char * to) {
#if !defined (_WIN32)
    return symlink(from, to) == 0;
#else
    FILE * in     = fopen(from, "rb");
    FILE * out    = (in != NULL) ? fopen(to, "wb") : NULL;
    char   block[16384];
    size_t n      = 0;
    bool   copied = (out != NULL);

    while (copied && ((n = fread(block, 1, sizeof(block), in)) > 0)) {
        copied = (fwrite(block, 1, n, out) == n);
    }

    if (in != NULL) {
        fclose(in);
    }

    if (out != NULL) {
        fclose(out);
    }
    return copied;
#endif
}

// notes §3: written out as an SFZ over plainly named files, so one reader does for every source
static bool folder_to_sfz(const char * source, bool middleCIsC3, const char * work, char * sfz, size_t sfzLen, uint32_t * leftOut, const char ** how) {
    tWav *   wav     = calloc(FILES_MAX, sizeof(tWav));
    uint32_t count   = (wav != NULL) ? find_wavs(source, wav) : 0;
    bool     single  = false;
    FILE *   f       = NULL;
    int      low     = 0;
    uint32_t written = 0;

    snprintf(sfz, sfzLen, "%s/folder.sfz", work);

    if ((count == 0) || ((f = fopen(sfz, "wb")) == NULL)) {
        free(wav);
        return false;
    }
    *how   = place_wavs(source, wav, count, middleCIsC3);
    single = (strncmp(*how, "no notes", 8) == 0);
    qsort(wav, count, sizeof(*wav), by_note);

    for (uint32_t i = 0; i < count; i++) {
        char from[PATH_LEN + 300], to[PATH_LEN + 32];

        if ((wav[i].note < 0) || ((i > 0) && (wav[i].note == wav[i - 1].note))) {
            (*leftOut)++;
            continue;
        }
        int  high = 127;

        for (uint32_t n = i + 1; n < count; n++) {
            if (wav[n].note > wav[i].note) {
                high = (wav[i].note + wav[n].note) / 2;
                break;
            }
        }

        if (single) {
            low  = wav[i].note;
            high = wav[i].note;
        }
        snprintf(from, sizeof(from), "%s/%s", source, wav[i].name);
        snprintf(to, sizeof(to), "%s/%04u.wav", work, (unsigned)i);

        if (!bring_file(from, to)) {
            (*leftOut)++;
            continue;
        }
        fprintf(f, "<region> sample=%04u.wav pitch_keycenter=%d lokey=%d hikey=%d\n", (unsigned)i, wav[i].note, low, high);
        low = high + 1;
        written++;
    }

    free(wav);
    return (fclose(f) == 0) && (written > 0);
}

static void clear_work(const char * work) {
    DIR *           d = opendir(work);
    struct dirent * e = NULL;

    while ((d != NULL) && ((e = readdir(d)) != NULL)) {
        char path[PATH_LEN + 300];

        if ((strcmp(e->d_name, ".") != 0) && (strcmp(e->d_name, "..") != 0)) {
            snprintf(path, sizeof(path), "%s/%s", work, e->d_name);
            (void)remove(path);                      // the links, never what they lead to
        }
    }

    if (d != NULL) {
        closedir(d);
    }
    (void)rmdir(work);
}

// ── The whole ─────────────────────────────────────────────────────────────────

bool korg_samples_source(const char * name) {
    return emu_bank_is_bank_file(name);
}

void korg_samples_clean_name(const char * name, char out[25]) {
    uint32_t o = 0;

    for (const char * c = name; (*c != '\0') && (o < 24); c++) {
        bool fine = isalnum((unsigned char)*c) || (strchr(" _-()&+", *c) != NULL);

        if (((unsigned char)*c < 0x80) && ((o > 0) || (*c != ' '))) {
            out[o++] = fine ? *c : '_';
        }
    }

    while ((o > 0) && (out[o - 1] == ' ')) {
        o--;
    }
    out[o] = '\0';
}

static bool make_from_bank(tMaking * m, const char * path, const char * name, char * why, size_t whyLen, char * layers, size_t layersLen) {
    tEmuBank *   bank    = emu_bank_open(path, why, whyLen);
    tEmuPreset * preset  = calloc(1, sizeof(tEmuPreset));
    uint32_t     presets = (bank != NULL) ? emu_bank_preset_count(bank) : 0;
    bool         wrote   = (preset != NULL);

    for (uint32_t p = 0; wrote && (p < presets); p++) {
        char shown[25];

        if (!emu_bank_preset(bank, p, preset)) {
            continue;
        }
        korg_samples_clean_name((presets > 1) ? emu_bank_preset_name(bank, p) : name, shown);
        wrote = write_preset(m, preset, shown, layers, layersLen);

        if (!wrote) {
            snprintf(why, whyLen, "The converted files could not be written on this computer");
        }
    }

    emu_bank_free(bank);
    free(preset);
    return wrote && (bank != NULL);
}

bool korg_samples_make(const char * source, const tKorgSamplesWant * want, const char * folder, tKorgSamplesMade * made) {
    struct stat  st;
    tMaking      m        = {.made = made};
    char         path[PATH_LEN + 64], work[PATH_LEN], sfz[PATH_LEN + 32], why[160] = "", layers[160] = "", out[64] = "";
    const char * how      = NULL;
    bool         isFolder = (stat(source, &st) == 0) && S_ISDIR(st.st_mode);
    bool         done     = false;

    memset(made, 0, sizeof(*made));

    if (want->name[0] == '\0') {
        snprintf(made->text, sizeof(made->text), "It needs a name");
        return false;
    }
    snprintf(work, sizeof(work), "%.1100s/work", folder);
    snprintf(m.folder, sizeof(m.folder), "%.1100s/%s", folder, want->name);
    snprintf(path, sizeof(path), "%.1100s/%s.KSC", folder, want->name);

    if ((mkdir(m.folder, 0755) != 0) || ((m.list = fopen(path, "wb")) == NULL)) {
        snprintf(made->text, sizeof(made->text), "The converted files could not be written on this computer");
        return false;
    }
    fprintf(m.list, "#KORG Script Version 1.0\r\n");

    if (!isFolder) {
        done = make_from_bank(&m, source, want->name, why, sizeof(why), layers, sizeof(layers));
    } else if (mkdir(work, 0755) == 0) {
        if (folder_to_sfz(source, want->middleCIsC3, work, sfz, sizeof(sfz), &m.leftOut, &how)) {
            done = make_from_bank(&m, sfz, want->name, why, sizeof(why), layers, sizeof(layers));
        } else {
            snprintf(why, sizeof(why), "That folder holds no WAV files");
        }
        clear_work(work);
    }
    done = (fclose(m.list) == 0) && done;

    if (!done || (made->multisamples == 0)) {
        snprintf(made->text, sizeof(made->text), "%s", (why[0] != '\0') ? why : "No sample in it could be read");
        return false;
    }

    if (m.leftOut > 0) {
        snprintf(out, sizeof(out), "; %u left out", (unsigned)m.leftOut);
    }
    snprintf(made->text, sizeof(made->text), "%u multisample%s, %u sample%s%s%s%s%s%s", (unsigned)made->multisamples, (made->multisamples == 1) ? "" : "s",
             (unsigned)made->samples, (made->samples == 1) ? "" : "s", (how != NULL) ? "; " : "", (how != NULL) ? how : "",
             (layers[0] != '\0') ? "; " : "", layers, out);
    return true;
}
