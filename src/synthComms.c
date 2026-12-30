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
// Notes: Docs/code-notes/synthComms.c.md - "// notes §k" refers there.

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "defs.h"
#include "synthlibDefs.h"
#include "types.h"
#include "globalVars.h"
#include "midiComms.h"
#include "synthlibMidi.h"
#include "synthGraphics.h"
#include "synthComms.h"
#include "objectStore.h"
#include "libraryPage.h"
#include "synthBackup.h"
#include "sampleNames.h"

// notes §1

static bool is_synth_sysex(const uint8_t * data, uint32_t length) {
    tPanelConfig * cfg = synth_panel_config();
    uint32_t       n   = cfg->manufacturerIdLen;

    if (length < (uint32_t)(4 + n)) { // F0 + mfr(n) + channel + familyId
        return false;
    }
    return (data[0] == MIDI_SYSEX_START)
           && (memcmp(&data[1], cfg->manufacturerId, n) == 0)
           && ((data[n + 1] & 0xF0) == 0x30)
           && (data[n + 2] == cfg->familyId);
}

// notes §2
static bool is_moog_sysex(const uint8_t * data, uint32_t length) {
    tPanelConfig * cfg = synth_panel_config();

    if (length < 5) { // F0 + mfrId(1) + productId + deviceId + mode
        return false;
    }
    return (data[0] == MIDI_SYSEX_START)
           && (data[1] == cfg->manufacturerId[0])
           && (data[2] == cfg->productId);
}

// notes §3
static void moog_learn_device_id(const uint8_t * data) {
    if (data[3] != gDevice.moogDeviceId) {
        LOG_DEBUG("Moog device ID learned from traffic: 0x%02X (was 0x%02X) — future requests will use it\n",
                  (unsigned)data[3], (unsigned)gDevice.moogDeviceId);
        gDevice.moogDeviceId = data[3];
    }
}

// notes §4
static void moog_apply_device_id(uint8_t * msg) {
    msg[3] = gDevice.moogDeviceId;
}

// notes §5
static uint32_t decode_7to8(const uint8_t * midi, uint32_t midiLen, uint8_t * out, uint32_t outMax) {
    uint32_t outLen = 0;

    for (uint32_t i = 0; (i + 1) < midiLen && outLen < outMax; i += 8) {
        uint8_t msbs = midi[i];

        for (uint32_t j = 0; j < 7 && (i + 1 + j) < midiLen && outLen < outMax; j++) {   // the last group may be short
            out[outLen++] = (uint8_t)(midi[i + 1 + j] | (((msbs >> j) & 1) << 7));
        }
    }

    return outLen;
}

// notes §7
static uint32_t read_korg_bitpacked_field(const uint8_t * decoded, uint32_t decodedLen,
                                          int32_t byteOffset, uint32_t bitOffset, uint32_t bitWidth) {
    uint32_t value       = 0;
    uint32_t globalStart = ((uint32_t)byteOffset * 8) + bitOffset;

    for (uint32_t k = 0; k < bitWidth; k++) {
        uint32_t globalBit = globalStart + k;
        uint32_t byteIdx   = globalBit / 8;
        uint32_t column    = globalBit % 8;

        if (byteIdx >= decodedLen) {
            break;
        }
        uint32_t bit       = (decoded[byteIdx] >> column) & 1;
        value |= bit << k;
    }

    return value;
}

static void write_korg_bitpacked_field(uint8_t * decoded, uint32_t decodedLen,
                                       int32_t byteOffset, uint32_t bitOffset, uint32_t bitWidth, uint32_t value) {
    uint32_t globalStart = ((uint32_t)byteOffset * 8) + bitOffset;

    for (uint32_t k = 0; k < bitWidth; k++) {
        uint32_t globalBit = globalStart + k;
        uint32_t byteIdx   = globalBit / 8;
        uint8_t  mask      = (uint8_t)(1u << (globalBit % 8));

        if (byteIdx >= decodedLen) {
            break;
        }
        decoded[byteIdx] = (uint8_t)(((value >> k) & 1u) ? (decoded[byteIdx] | mask) : (decoded[byteIdx] & ~mask));
    }
}

static uint32_t encode_8to7(const uint8_t * bytes, uint32_t count, uint8_t * midi) {
    uint32_t out = 0;

    for (uint32_t at = 0; at < count; at += 7) {
        uint32_t head = out++;

        midi[head] = 0;

        for (uint32_t i = 0; (i < 7) && (at + i < count); i++) {
            midi[head] |= (uint8_t)((bytes[at + i] >> 7) << i);
            midi[out++] = bytes[at + i] & 0x7F;
        }
    }

    return out;
}

// notes §90
static pthread_mutex_t  gProgCacheLock = PTHREAD_MUTEX_INITIALIZER;
static uint8_t          gProgCache[8192];
static uint32_t         gProgCacheLen  = 0;
static _Atomic int32_t  gActiveVariant = -1;

// notes §105
static uint8_t          gBlockCache[PANEL_MAX_DUMP_BLOCKS][72 * 1024];
static uint32_t         gBlockCacheLen[PANEL_MAX_DUMP_BLOCKS];
static bool             gBlockShown[PANEL_MAX_DUMP_BLOCKS];  // notes §114
static _Atomic uint32_t gBlocksWanted  = 0;                  // one bit a block, for those asked for one at a time
static _Atomic double   gBlockWantedMs = 0.0;
static _Atomic bool     gProgramWanted = false;              // the program's dump, asked for the same way
static _Atomic int32_t  gBlockObject[PANEL_MAX_DUMP_BLOCKS]; // 1 + which object it holds, 0 = not known

static uint32_t read_block_dials(int32_t block);
static double monotonic_ms(void);

// The cached dump `block` names: a dump block's, or the program dump's for -1. Call with gProgCacheLock held.
static uint8_t * dump_cache(int32_t block, uint32_t * len) {
    if ((block >= 0) && (block < PANEL_MAX_DUMP_BLOCKS)) {
        *len = gBlockCacheLen[block];
        return gBlockCache[block];
    }
    *len = gProgCacheLen;
    return gProgCache;
}

// The pageVariant `variant` applies to `section` (its pages are under the variant's base), or NULL.
static const tPageVariant * section_variant(const tPanelSection * section, int32_t variant) {
    const tPanelConfig * cfg = synth_panel_config();

    if (  (variant < 0) || ((uint32_t)variant >= cfg->pageVariantCount) || !section
       || !panel_page_is_under(section->page, cfg->pageVariants[variant].base)) {
        return NULL;
    }
    return &cfg->pageVariants[variant];
}

// The pageVariant in force for `section` right now: the active one if it covers the section, else -1.
static int32_t section_active_variant(const tPanelSection * section) {
    int32_t active = atomic_load(&gActiveVariant);

    return section_variant(section, active) ? active : -1;
}

// panelConfig.h notes §74
static int32_t section_follow_value(const tPanelSection * section) {
    if (!section || (section->followDial[0] == '\0')) {
        return 0;
    }
    return section->followed ? (int32_t)get_panel_dial_value(section->followed) : 0;
}

// panelConfig.h notes §76
static int32_t follow_offset(const tPanelSection * section, int32_t step) {
    if (section->followAtCount > 0) {
        return section->followAt[(step < 0) ? 0 : (step >= (int32_t)section->followAtCount) ? (int32_t)section->followAtCount - 1 : step];
    }
    return step * section->followStride;
}

// The section's offset in the dump with the dial it follows at `step`
static int32_t section_dump_delta_at(const tPanelSection * section, int32_t variant, int32_t step) {
    const tPageVariant * v = section_variant(section, variant);

    return (v ? v->dumpDelta : 0) + (section ? follow_offset(section, step) : 0);
}

static int32_t section_dump_delta(const tPanelSection * section, int32_t variant) {
    return section_dump_delta_at(section, variant, section_follow_value(section));
}

// panelConfig.h notes §77
int32_t synth_section_block(const tPanelSection * section, int32_t variant) {
    const tPageVariant * v = section_variant(section, variant);

    return (v && (v->dumpBlock >= 0)) ? v->dumpBlock : section ? section->dumpBlock : -1;
}

static int32_t active_block(const tPanelSection * section) {
    return synth_section_block(section, section_active_variant(section));
}

int32_t synth_shown_block(const tPanelSection * section) {
    return active_block(section);
}

int32_t synth_section_delta(const tPanelSection * section) {
    return section_dump_delta(section, section_active_variant(section));
}

// Asks for a dump again shortly: a block's, or the program's for -1
static void want_dump_again(int32_t block) {
    atomic_store(&gBlockWantedMs, monotonic_ms());

    if (block >= 0) {
        atomic_fetch_or(&gBlocksWanted, 1u << block);
    } else {
        atomic_store(&gProgramWanted, true);
    }
}

void synth_want_dump(int32_t block) {
    want_dump_again(block);
}

typedef struct {
    uint32_t typ;
    uint32_t soc;
    uint32_t sub;
    uint32_t pid;
    uint32_t idx;
    uint8_t  func;    // the message that carries it
} tKronosAddress;

#define KRONOS_PARAMETER               0x43
#define KRONOS_KARMA_PARAMETER         0x6D
#define KRONOS_DRUM_TRACK_PARAMETER    0x6E
#define KRONOS_LONG_PID                0x7F    // in the PID's place: two bytes of it follow

static uint8_t section_message(const tPanelSection * section) {
    return (section->message != 0) ? section->message : KRONOS_PARAMETER;
}

static tKronosAddress dial_address(const tPanelDial * dial, const tPanelSection * section, int32_t variant) {
    const tPageVariant * v     = section_variant(section, variant);
    uint32_t             moved = (uint32_t)section_follow_value(section);
    tKronosAddress       at    = {(uint32_t)((int32_t)dial->kronosTyp + (v ? v->typDelta : 0)), dial->kronosSoc, dial->kronosSub, dial->kronosPid, dial->kronosIdx, section_message(section)};

    if (dial->subFrom > 0) {    // panelConfig.h notes §85
        at.sub = ((uint32_t)get_panel_dial_value(dial) + (uint32_t)dial->storageOffset) >> dial->subFrom;
    }

    if (moved != 0) {
        at.typ += (section->followPart == 't') ? moved : 0;
        at.soc += (section->followPart == 'c') ? moved : 0;
        at.sub += (section->followPart == 's') ? moved : 0;
        at.idx += (section->followPart == 'i') ? moved : 0;
    }
    return at;
}

// notes §92
static int32_t section_param_delta(const tPanelSection * section, int32_t variant) {
    const tPageVariant * v = section_variant(section, variant);

    if (!v) {
        return 0;
    }
    return section->hasVariantParamDelta ? section->variantParamDelta : v->paramDelta;
}

// The Parameter Change ID `dial` edits right now: its own, moved by the active pageVariant.
static uint32_t dial_param_id(const tPanelDial * dial) {
    const tPanelSection * section = panel_section_of_dial(synth_panel_config(), dial);

    return (uint32_t)((int32_t)dial->paramId + section_param_delta(section, section_active_variant(section)));
}

uint32_t synth_dial_max(const tPanelDial * dial) {
    const tPanelSection * section = panel_section_of_dial(synth_panel_config(), dial);

    return ((dial->variantMax != 0) && (section_active_variant(section) >= 0)) ? dial->variantMax : dial->max;
}

// Records a dial's value in the cached dump at the place `variant` reads it from, so switching variant or
// re-reading the cache shows it.
static void cache_store_dial_value_at(const tPanelDial * dial, const tPanelSection * section, int32_t variant, int32_t step, int32_t value) {
    int32_t block = synth_section_block(section, variant);
    int32_t delta = section_dump_delta_at(section, variant, step);

    if (section && !panel_section_fits_dump(section, (uint32_t)synth_dump_length(block))) {
        return; // the cached dump is the other format (panelConfig.h notes §59)
    }

    if (dial->wireSigned && (dial->dumpBitWidth == 0) && (dial->dumpShift == 0) && (dial->dumpMask == 0xFF)) {
        value = (value - dial->displayOffset) & 0xFF; // notes §93: the dump's two's-complement byte
    } else if (dial->wireSigned) {
        return;
    }

    if ((dial->dumpOffset >= 0) && (dial->dumpBitWidth == 0)) {
        // notes §93
        uint32_t  at    = (uint32_t)(dial->dumpOffset + delta);
        uint32_t  len;

        pthread_mutex_lock(&gProgCacheLock);
        uint8_t * cache = dump_cache(block, &len);

        if (at < len) {
            uint32_t mask = (uint32_t)dial->dumpMask << dial->dumpShift;

            cache[at] = (uint8_t)((cache[at] & ~mask) | (((uint32_t)value << dial->dumpShift) & mask));
        }
        pthread_mutex_unlock(&gProgCacheLock);
        return;
    }

    if ((dial->dumpOffset < 0) || (dial->dumpBitWidth == 0) || (dial->dumpBitWidth >= 32)) {
        return;
    }
    uint32_t  bits  = (uint32_t)(dial->dumpInvert ? ~value : value) & ((1u << dial->dumpBitWidth) - 1u);
    uint32_t  len;

    pthread_mutex_lock(&gProgCacheLock);
    uint8_t * cache = dump_cache(block, &len);

    if (len > 0) {
        write_korg_bitpacked_field(cache, len, dial->dumpOffset + delta, dial->dumpBitOffset, dial->dumpBitWidth, bits);
    }
    pthread_mutex_unlock(&gProgCacheLock);
}

static void cache_store_dial_value(const tPanelDial * dial, const tPanelSection * section, int32_t variant, int32_t value) {
    cache_store_dial_value_at(dial, section, variant, section_follow_value(section), value);
}

// ── Build outgoing synth SysEx header ───────────────────────────────────────────
#define SHORT_MSG_MAX    (24)    // a request: the header with any maker's id, its few arguments, F7

static uint32_t build_header(uint8_t * buf, uint8_t funcId) {
    tPanelConfig * cfg = synth_panel_config();
    uint32_t       pos = 0;

    buf[pos++] = MIDI_SYSEX_START;

    for (uint32_t b = 0; b < cfg->manufacturerIdLen; b++) {
        buf[pos++] = cfg->manufacturerId[b];
    }

    buf[pos++] = SYNTH_SYSEX_CHANNEL_BYTE(gDevice.id);
    buf[pos++] = (uint8_t)cfg->familyId;
    buf[pos++] = funcId;
    return pos;
}

double synth_monotonic_ms(void) {
    return monotonic_ms();
}

uint32_t synth_decode_7to8(const uint8_t * midi, uint32_t midiLen, uint8_t * out, uint32_t outMax) {
    return decode_7to8(midi, midiLen, out, outMax);
}

void synth_send_object_message(uint8_t funcId, const uint8_t * head, uint32_t headLen, const uint8_t * data, uint32_t dataLen) {
    static uint8_t msg[SYNTHLIB_MIDI_MAX_MESSAGE];    // UI thread only
    uint32_t       pos = build_header(msg, funcId);

    if (pos + headLen + (((dataLen / 7) + 1) * 8) + 1 > sizeof(msg)) {
        LOG_ERROR("Object of %u bytes is too long to send\n", (unsigned)dataLen);
        return;
    }
    memcpy(msg + pos, head, headLen);
    pos       += headLen;
    pos       += (dataLen > 0) ? encode_8to7(data, dataLen, msg + pos) : 0;
    msg[pos++] = MIDI_SYSEX_END;

    if (!midi_send(msg, pos)) {
        return;
    }
    LOG_DEBUG("Sent func 0x%02X, object 0x%02X, %u bytes\n", (unsigned)funcId, (unsigned)head[0], (unsigned)pos);
}

// notes §8
static void apply_dial_wire_value(tPanelDial * dial, uint32_t rawValue, uint32_t nativeMax) {
    if (!dial) {
        return;
    }

    if (nativeMax != 0) {
        uint32_t native = (rawValue <= nativeMax) ? rawValue : nativeMax;

        dial->nativeValue = (uint8_t)native;
        dial->value       = (dial->max > 1)
                            ? (uint8_t)(((native * (dial->max - 1)) + (nativeMax / 2)) / nativeMax)
                            : 0;
    } else {
        int32_t lo = dial->storageOffset;
        int32_t hi = dial->storageOffset + (int32_t)dial->max - 1;
        int32_t v  = (int32_t)rawValue;

        if (v < lo) {
            v = lo;
        }

        if (v > hi) {
            v = hi;
        }
        // notes §9
        dial->value = (uint32_t)v;
    }
}

// notes §10
static uint32_t decode_signed_param_wire_value(tPanelDial * dial, uint16_t wireValue) {
    int32_t signedValue = (wireValue >= 8192) ? ((int32_t)wireValue - 16384) : (int32_t)wireValue;

    return (uint32_t)(signedValue + dial->displayOffset);
}

// notes §11
static uint16_t encode_signed_param_wire_value(tPanelDial * dial, uint32_t storageValue) {
    int32_t signedValue = (int32_t)storageValue - dial->displayOffset;

    return (uint16_t)((signedValue < 0) ? (signedValue + 16384) : signedValue);
}

// notes §12
static uint32_t decode_signed_dump_byte(tPanelDial * dial, uint32_t rawByte) {
    int32_t signedValue = (rawByte >= 128) ? ((int32_t)rawByte - 256) : (int32_t)rawByte;

    return (uint32_t)(signedValue + dial->displayOffset);
}

// Sets `dial` from its field at `dumpOffset` in a decoded dump; false if the dump does not reach it.
static bool read_dial_from_dump(tPanelDial * dial, int32_t dumpOffset, const uint8_t * decoded, uint32_t decodedLen) {
    if ((dumpOffset < 0) || (decodedLen <= (uint32_t)dumpOffset)) {
        return false;
    }
    // notes §15
    uint32_t raw = (dial->dumpBitWidth > 0)
                  ? read_korg_bitpacked_field(decoded, decodedLen, dumpOffset, dial->dumpBitOffset, dial->dumpBitWidth)
                  : (decoded[dumpOffset] >> dial->dumpShift) & dial->dumpMask;

    if (dial->dumpInvert && dial->hasKronosParam && (dial->dumpBitWidth > 0)) {
        raw = ~raw & ((1u << dial->dumpBitWidth) - 1u);
    }

    if (dial->dumpSigned && (dial->dumpBitWidth > 0) && (dial->dumpBitWidth < 32) && (raw >> (dial->dumpBitWidth - 1))) {
        raw |= ~0u << dial->dumpBitWidth;
    }

    if (dial->wireSigned) {
        // notes §16
        raw = decode_signed_dump_byte(dial, raw);
    }
    // notes §17
    apply_dial_wire_value(dial, raw, (dial->dumpNativeMax != 0) ? dial->dumpNativeMax : dial->nativeMax);
    return true;
}

// notes §13
static void extract_prog_info(const uint8_t * decoded, uint32_t decodedLen) {
    tPanelConfig * cfg     = synth_panel_config();
    uint32_t       nameLen = (decodedLen >= cfg->progNameLen) ? cfg->progNameLen : decodedLen;

    if (nameLen >= sizeof(gDevice.progName)) {
        nameLen = sizeof(gDevice.progName) - 1;
    }
    uint32_t       i;

    for (i = 0; i < nameLen; i++) {
        char c = (char)decoded[i];

        if (c == '\0') {
            break; // the Kronos pads its name with NULs, the Z1 with spaces
        }
        gDevice.progName[i] = ((c >= 0x20) && (c <= 0x7F)) ? c : '?';
    }

    while ((i > 0) && (gDevice.progName[i - 1] == ' ')) {
        i--;
    }
    gDevice.progName[i] = '\0';

    // notes §14
    uint32_t       updated = 0;

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        tPanelSection * dumpSection = &cfg->sections[s];

        if (active_block(dumpSection) >= 0) {
            continue; // its dials read another dump - notes §103
        }

        if (!panel_section_fits_dump(dumpSection, decodedLen)) {
            continue; // panelConfig.h notes §59
        }

        for (uint32_t d = 0; d < dumpSection->dialCount; d++) {
            tPanelDial * dial       = &dumpSection->dials[d];

            int32_t      dumpOffset = (dial->dumpOffset >= 0)
                                          ? dial->dumpOffset + section_dump_delta(dumpSection, section_active_variant(dumpSection))
                                          : -1;

            updated += read_dial_from_dump(dial, dumpOffset, decoded, decodedLen) ? 1 : 0;
        }
    }

    LOG_DEBUG("Synth prog: \"%s\" — %u dial(s) updated from dump\n", gDevice.progName, (unsigned)updated);
}

// notes §18
void synth_apply_korg_prog_dump_locally(const uint8_t * decoded, uint32_t decodedLen) {
    extract_prog_info(decoded, decodedLen);
}

// notes §19
static uint32_t read_bitpacked_field(const uint8_t * payload, uint32_t payloadLen,
                                     int32_t byteOffset, uint32_t bitOffset, uint32_t bitWidth) {
    uint32_t value       = 0;
    uint32_t globalStart = (uint32_t)byteOffset * 7 + bitOffset;

    for (uint32_t k = 0; k < bitWidth; k++) {
        uint32_t globalBit = globalStart + k;
        uint32_t byteIdx   = globalBit / 7;
        uint32_t column    = globalBit % 7;

        if (byteIdx >= payloadLen) {
            break; // truncated capture — leave remaining (higher) bits at 0
        }
        uint32_t bit       = (payload[byteIdx] >> column) & 1;
        value |= bit << k;
    }

    return value;
}

// notes §20
static void write_bitpacked_field(uint8_t * payload, uint32_t payloadLen,
                                  int32_t byteOffset, uint32_t bitOffset, uint32_t bitWidth, uint32_t value) {
    uint32_t globalStart = (uint32_t)byteOffset * 7 + bitOffset;

    for (uint32_t k = 0; k < bitWidth; k++) {
        uint32_t globalBit = globalStart + k;
        uint32_t byteIdx   = globalBit / 7;
        uint32_t column    = globalBit % 7;

        if (byteIdx >= payloadLen) {
            break; // matches read_bitpacked_field()'s own truncation behaviour
        }

        if ((value >> k) & 1) {
            payload[byteIdx] |= (uint8_t)(1 << column);
        } else {
            payload[byteIdx] &= (uint8_t) ~(1 << column);
        }
    }
}

// notes §21
static uint32_t synth_encode_dump_raw_value(tPanelDial * dial, uint32_t displayValue) {
    uint32_t totalWidth = dial->dumpBitWidth + dial->dumpBitWidth2;
    uint32_t dumpMax    = (dial->dumpNativeMax != 0) ? dial->dumpNativeMax : dial->nativeMax;
    uint32_t native;

    if ((dumpMax != 0) && (dial->max > 1)) {
        native = ((displayValue * dumpMax) + ((dial->max - 1) / 2)) / (dial->max - 1);
    } else {
        // notes §22
        native = (uint32_t)((int32_t)displayValue + dial->storageOffset);
    }

    if (dial->dumpInvert) {
        native = (~native) & ((totalWidth < 32) ? ((1u << totalWidth) - 1) : 0xFFFFFFFFu);
    }
    return native;
}

// notes §23
void synth_decode_moog_name(const uint8_t * payload, uint32_t payloadLen, int32_t offset, uint32_t bitOffset, uint32_t len, uint32_t lineWidth, char * outName, size_t outNameSize) {
    if ((offset < 0) || (len == 0) || (outNameSize == 0)) {
        return;
    }
    uint32_t globalBit    = (uint32_t)offset * 7 + bitOffset;
    uint32_t outLen       = 0;
    uint32_t lineChars    = 0;
    uint32_t width        = (lineWidth > 0) ? lineWidth : len;
    bool     lastWasSpace = false;

    for (uint32_t i = 0; (i < len) && (outLen < outNameSize - 1); i++) {
        uint32_t byteOffset = globalBit / 7;
        uint32_t bo         = globalBit % 7;
        uint32_t raw        = read_bitpacked_field(payload, payloadLen, (int32_t)byteOffset, bo, 8);
        uint8_t  ch         = (uint8_t)(raw & 0x7F); // strip the line-boundary marker's high bit — see comment above
        bool     printable  = (ch >= 0x20) && (ch < 0x7F) && (ch != ' ');

        if (printable) {
            outName[outLen++] = (char)ch;
            lastWasSpace      = false;
        } else if (!lastWasSpace && (outLen > 0)) {
            outName[outLen++] = ' ';
            lastWasSpace      = true;
        }
        lineChars++;
        globalBit += 8;

        if ((lineChars == width) && ((i + 1) < len) && (outLen < outNameSize - 1)) {
            outName[outLen++] = '\n';
            lastWasSpace      = true;  // a forced break also suppresses a leading collapsed space on the next line
            lineChars         = 0;
        }
    }

    while ((outLen > 0) && ((outName[outLen - 1] == ' ') || (outName[outLen - 1] == '\n'))) {
        outLen--;
    }
    outName[outLen] = '\0';
    LOG_DEBUG("Decoded name: \"%s\"\n", outName);
}

// notes §24
bool synth_moog_single_preset_dump_intact(const uint8_t * data, uint32_t length) {
    tPanelConfig *  cfg        = synth_panel_config();

    if (cfg->presetNameOffset < 0) {
        return true;
    }

    if (length < 2) {
        return false;
    }
    const uint8_t * payload    = data + 1;   // skip F0, matches every other Moog dump handler
    uint32_t        payloadLen = length - 2; // exclude leading skip + trailing F7
    uint32_t        globalBit  = (uint32_t)cfg->presetNameOffset * 7 + cfg->presetNameBitOffset;
    uint32_t        endBit     = globalBit + cfg->presetNameLen * 8;
    uint32_t        lastByte   = (endBit == 0) ? 0 : (endBit - 1) / 7;

    if (payloadLen <= lastByte) {
        return false; // truncated before the name field even finishes
    }
    uint32_t        bad        = 0;

    for (uint32_t i = 0; i < cfg->presetNameLen; i++) {
        uint32_t byteOffset = globalBit / 7;
        uint32_t bo         = globalBit % 7;
        uint32_t raw        = read_bitpacked_field(payload, payloadLen, (int32_t)byteOffset, bo, 8);
        uint8_t  ch         = (uint8_t)(raw & 0x7F);

        if ((ch != 0) && (ch != ' ') && ((ch < 0x20) || (ch >= 0x7F))) {
            bad++;
        }
        globalBit += 8;
    }

    return bad < 4;
}

// notes §25
void synth_decode_moog_category(const uint8_t * data, uint32_t length, char * outCategory, size_t outCategorySize, uint8_t * outIndex) {
    if (outIndex != NULL) {
        *outIndex = 0xFF; // "no category" (bankBrowser.h) — overwritten below only on a fully successful decode
    }

    if (outCategorySize == 0) {
        return;
    }
    tPanelDial *    dial       = find_panel_dial_by_label(synth_panel_config(), "Category");

    if (!dial || (dial->dumpBitWidth == 0)) {
        return;
    }

    if (length < 2) {
        return;
    }
    tPanelConfig *  cfg        = synth_panel_config();
    // See this function's own header comment — 0.0 (no shift) if either
    // offset isn't configured on this device, rather than a nonsense
    // negative-vs-unset arithmetic result.
    int32_t         shift      = ((cfg->presetNameOffset >= 0) && (cfg->panelNameOffset >= 0))
                                ? (cfg->presetNameOffset - cfg->panelNameOffset) : 0;
    const uint8_t * payload    = data + 1;    // skip F0, matches every other Moog dump handler
    uint32_t        payloadLen = length - 2;  // exclude leading skip + trailing F7
    uint32_t        raw        = read_bitpacked_field(payload, payloadLen, dial->dumpOffset + shift, dial->dumpBitOffset, dial->dumpBitWidth);
    uint32_t        totalWidth = dial->dumpBitWidth;

    if (dial->dumpBitWidth2 > 0) {
        uint32_t chunk2 = read_bitpacked_field(payload, payloadLen, dial->dumpOffset2 + shift, dial->dumpBitOffset2, dial->dumpBitWidth2);
        raw        |= chunk2 << dial->dumpBitWidth;
        totalWidth += dial->dumpBitWidth2;
    }

    if (dial->dumpInvert) {
        raw = (~raw) & ((totalWidth < 32) ? ((1u << totalWidth) - 1) : 0xFFFFFFFFu);
    }

    if (raw < dial->nameCount) {
        strncpy(outCategory, dial->names[raw], outCategorySize - 1);
        outCategory[outCategorySize - 1] = '\0';

        if (outIndex != NULL) {
            *outIndex = (uint8_t)raw; // dial->nameCount is realistically well under 256 for any device's Category list
        }
    }
}

// notes §87
static int32_t gProgramChangeSeen                               = -1;
static bool    gProgramChangeFromSynth                          = false;
static char    gNameBeforeProgramChange[SYNTH_PROG_NAME_MAXLEN] = ""; // the edit buffer's, when we sent ours - notes §88

static void normalise_prog_name(const char * name, char * out, size_t outSize) {
    size_t o            = 0;
    bool   spacePending = false;

    for (const char * p = name; (p != NULL) && (*p != '\0'); p++) {
        if ((*p == ' ') || (*p == '\n')) {
            spacePending = (o > 0);
            continue;
        }

        if (spacePending && ((o + 1) < outSize)) {
            out[o++] = ' ';
        }
        spacePending = false;

        if ((o + 1) < outSize) {
            out[o++] = *p;
        }
    }

    out[o] = '\0';
}

bool synth_prog_names_equal(const char * a, const char * b) {
    char na[SYNTH_PROG_NAME_MAXLEN * 2];
    char nb[SYNTH_PROG_NAME_MAXLEN * 2];

    normalise_prog_name(a, na, sizeof(na));
    normalise_prog_name(b, nb, sizeof(nb));
    return (na[0] != '\0') && (strcmp(na, nb) == 0);
}

static void remember_confirmed_name(const char * name) {
    normalise_prog_name(name, gDevice.confirmedSlotName, sizeof(gDevice.confirmedSlotName));
}

static void set_current_program(int32_t program, tProgramCertainty certainty, const char * confirmedName) {
    if ((gDevice.currentProgram != program) || (gDevice.programCertainty != certainty)) {
        LOG_DEBUG("Current program %d, certainty %d\n", (int)program, (int)certainty);
    }
    gDevice.currentProgram   = program;
    gDevice.programCertainty = certainty;
    remember_confirmed_name((certainty == eProgramConfirmed) ? confirmedName : NULL);
}

// notes §96
static int32_t gBankSelectMsb       = -1; // CC0 / CC32 received since the last Program Change
static int32_t gBankSelectLsb       = -1;
static int32_t gCurrentBank         = -1; // the bank the last Program Change landed in
static int32_t gProgramChangeInBank = -1; // its number within the bank, when the bank is not known

static int32_t bank_from_select(int32_t msb, int32_t lsb) {
    const tPanelConfig * cfg = synth_panel_config();

    if ((msb < 0) && (lsb < 0)) {
        return -1;
    }

    for (uint32_t b = 0; b < cfg->bankCount; b++) {
        const tBankSelect * bank = &cfg->banks[b];

        if (  ((bank->msb >= 0) || (bank->lsb >= 0))
           && ((bank->msb < 0) || (msb < 0) || (bank->msb == msb))
           && ((bank->lsb < 0) || (lsb < 0) || (bank->lsb == lsb))) {
            return (int32_t)b;
        }
    }

    return -1;
}

// The one bank the device selects with no Bank Select at all (both its values Off), or -1.
static int32_t silent_bank(void) {
    const tPanelConfig * cfg   = synth_panel_config();
    int32_t              found = -1;

    for (uint32_t b = 0; b < cfg->bankCount; b++) {
        if ((cfg->banks[b].msb < 0) && (cfg->banks[b].lsb < 0)) {
            if (found >= 0) {
                return -1;
            }
            found = (int32_t)b;
        }
    }

    return found;
}

void synth_note_bank_select(uint8_t cc, uint8_t value) {
    if (cc == 0) {
        gBankSelectMsb = value;
    } else if (cc == 32) {
        gBankSelectLsb = value;
    }
}

void synth_note_program_change(uint8_t program, bool fromSynth) {
    int32_t slot = program;

    gProgramChangeFromSynth = fromSynth;

    if (fromSynth) {
        gNameBeforeProgramChange[0] = '\0';
    }
    gProgramChangeInBank    = -1;

    if (synth_panel_config()->bankCount > 0) {
        int32_t bank = bank_from_select(gBankSelectMsb, gBankSelectLsb);

        if ((bank < 0) && (gBankSelectMsb < 0) && (gBankSelectLsb < 0)) {
            bank = silent_bank(); // a bank picked by sending no Bank Select at all
        }

        if (bank < 0) {
            bank = gCurrentBank; // no Bank Select and none silent: the device stayed in its bank
        }

        if (bank >= 0) {
            gCurrentBank = bank;
            slot         = (bank * 128) + program;
        } else {
            gProgramChangeInBank = program; // reconcile_current_program() looks for its bank by name
            slot                 = -1;
        }
    }
    gBankSelectMsb     = -1;
    gBankSelectLsb     = -1;
    gProgramChangeSeen = slot;
    set_current_program(slot, eProgramFromProgramChange, NULL);
}

// notes §88
static void reconcile_current_program(const char * editBufferName) {
    uint32_t uniquePreset = synth_backup_unique_preset_named(editBufferName);

    if (gProgramChangeSeen >= 0) {
        uint32_t presetNumber = (uint32_t)gProgramChangeSeen + 1;

        if (  synth_backup_cached_name_is(presetNumber, editBufferName)
           && (  gProgramChangeFromSynth || (uniquePreset == presetNumber)
              || ((gNameBeforeProgramChange[0] != '\0') && !synth_prog_names_equal(gNameBeforeProgramChange, editBufferName)))) {
            set_current_program(gProgramChangeSeen, eProgramConfirmed, editBufferName);
            return;
        }
    }

    if ((gDevice.programCertainty == eProgramConfirmed) && synth_prog_names_equal(gDevice.confirmedSlotName, editBufferName)) {
        return;
    }

    // notes §97
    for (uint32_t b = 0; (gProgramChangeInBank >= 0) && (b < synth_panel_config()->bankCount); b++) {
        uint32_t slot = (b * 128) + (uint32_t)gProgramChangeInBank;

        if (synth_backup_cached_name_is(slot + 1, editBufferName)) {
            gCurrentBank       = (int32_t)b;
            gProgramChangeSeen = (int32_t)slot;
            set_current_program((int32_t)slot, eProgramConfirmed, editBufferName);
            return;
        }
    }

    if (uniquePreset > 0) {
        set_current_program((int32_t)uniquePreset - 1, eProgramMatchedByName, NULL);
    } else if (gProgramChangeSeen >= 0) {
        set_current_program(gProgramChangeSeen, eProgramFromProgramChange, NULL);
    } else if (gDevice.programCertainty != eProgramAssumed) {
        set_current_program(-1, eProgramUnknown, NULL);
    }
}

// notes §26
static bool     gProgNameAwaitingFreshData                  = false;
static uint8_t  gPendingProgNameRaw[SYNTH_PROG_NAME_MAXLEN] = {0};
static uint32_t gPendingProgNameLen                         = 0;

static void extract_moog_panel_info(const uint8_t * payload, uint32_t payloadLen) {
    tPanelConfig * cfg                                 = synth_panel_config();
    uint32_t       updated                             = 0;

    char           synthName[sizeof(gDevice.progName)] = "";

    synth_decode_moog_name(payload, payloadLen, cfg->panelNameOffset, cfg->panelNameBitOffset, cfg->panelNameLen, cfg->nameLineWidth, synthName, sizeof(synthName));

    if (!gProgNameAwaitingFreshData && (cfg->panelNameOffset >= 0) && (cfg->panelNameLen > 0)) {
        // notes §27
        memcpy(gDevice.progName, synthName, sizeof(gDevice.progName));
    }
    reconcile_current_program(synthName);

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        tPanelSection * section = &cfg->sections[s];

        for (uint32_t d = 0; d < section->dialCount; d++) {
            tPanelDial * dial       = &section->dials[d];

            if (dial->dumpBitWidth == 0) {
                continue;
            }

            if (dial->dumpSendAwaitingFreshData || dial->hasPendingDumpSend) {
                // notes §28
                continue;
            }
            uint32_t     raw        = read_bitpacked_field(payload, payloadLen, dial->dumpOffset,
                                                           dial->dumpBitOffset, dial->dumpBitWidth);

            uint32_t     totalWidth = dial->dumpBitWidth;

            if (dial->dumpBitWidth2 > 0) {
                // Non-contiguous field (see dumpBitWidth2's comment in
                // panelConfig.h) — chunk2 contributes the next-significant
                // bits above chunk1, same shape as a CC MSB/LSB pair.
                uint32_t chunk2 = read_bitpacked_field(payload, payloadLen, dial->dumpOffset2,
                                                       dial->dumpBitOffset2, dial->dumpBitWidth2);
                raw        |= chunk2 << dial->dumpBitWidth;
                totalWidth += dial->dumpBitWidth2;
            }

            if (dial->dumpInvert) {
                // notes §29
                raw = (~raw) & ((totalWidth < 32) ? ((1u << totalWidth) - 1) : 0xFFFFFFFFu);
            }
            // notes §30
            uint32_t     oldValue   = dial->value;

            apply_dial_wire_value(dial, raw, (dial->dumpNativeMax != 0) ? dial->dumpNativeMax : dial->nativeMax);
            updated++;

            if (dial->value != oldValue) {
                LOG_DEBUG("  %-16s CC-tracked=%u -> dump-decoded=%u (raw=%u)\n",
                          dial->id, (unsigned)oldValue, (unsigned)dial->value, (unsigned)raw);
            }
        }
    }

    LOG_DEBUG("Moog panel dump: %u dial(s) updated (%u payload bytes)\n",
              (unsigned)updated, (unsigned)payloadLen);
}

// ── Message handlers ──────────────────────────────────────────────────────────

static void probe_startup_program(void);
static bool korg_decode_prog_dump(const uint8_t * data, uint32_t length, uint8_t * decoded, uint32_t decodedCap, uint32_t * outDecodedLen);

static void handle_curr_prog_dump(const uint8_t * data, uint32_t length) {
    // Format: F0 <mfrId> 3g 46 40 01 [7-bit encoded data...] F7
    // Payload starts right after the header (F0+mfrId+chan+fam+func = 4+n
    // bytes) plus the extra "01" sub-byte this dump function has.
    synth_backup_capture_dump(data, length, eBackupExpectLive); // no-op unless a live-edit-buffer Backup is pending — see synthBackup.c
    tPanelConfig *  cfg        = synth_panel_config();
    uint32_t        skip       = 5 + cfg->manufacturerIdLen;

    if (length < skip + 1) {
        LOG_ERROR("CURR_PROG_DUMP too short (%u)\n", (unsigned)length);
        return;
    }
    const uint8_t * payload    = data + skip;         // skip header + func + 0x01
    uint32_t        payloadLen = length - skip - 1;   // exclude leading skip + trailing F7

    static uint8_t  decoded[4096];
    uint32_t        decodedLen = decode_7to8(payload, payloadLen, decoded, sizeof(decoded));

    LOG_DEBUG("CURR_PROG_DUMP: %u MIDI bytes → %u decoded bytes\n",
              (unsigned)payloadLen, (unsigned)decodedLen);

    // notes §95
    pthread_mutex_lock(&gProgCacheLock);
    memcpy(gProgCache, decoded, decodedLen);
    gProgCacheLen = decodedLen;
    extract_prog_info(gProgCache, gProgCacheLen);
    pthread_mutex_unlock(&gProgCacheLock);
    reconcile_current_program(gDevice.progName); // notes §98
    probe_startup_program();
}

// notes §31
// notes §101
static bool gStartupProbeSent    = false;
static bool gStartupProbePending = false;

static void probe_startup_program(void) {
    const tPanelConfig * cfg = synth_panel_config();

    if (  (cfg->startupSlot < 0) || gStartupProbeSent || (gDevice.progName[0] == '\0')
       || ((gDevice.currentProgram >= 0) && (gDevice.programCertainty != eProgramAssumed))) {
        return;
    }
    gStartupProbeSent    = true;
    gStartupProbePending = true;
    synth_request_korg_program_dump((uint8_t)(cfg->startupSlot / 128), (uint32_t)(cfg->startupSlot % 128) + 1);
}

static void check_startup_probe(const uint8_t * data, uint32_t length) {
    const tPanelConfig * cfg                          = synth_panel_config();
    uint32_t             funcPos                      = 3 + cfg->manufacturerIdLen;
    static uint8_t       decoded[4096];
    uint32_t             decodedLen;

    if (  !gStartupProbePending || (length < funcPos + 3)
       || ((int32_t)((data[funcPos + 1] & 0x0F) * 128 + data[funcPos + 2]) != cfg->startupSlot)) {
        return;
    }
    gStartupProbePending = false;

    if (!korg_decode_prog_dump(data, length, decoded, sizeof(decoded), &decodedLen) || (decodedLen < cfg->progNameLen)) {
        return;
    }
    char                 name[SYNTH_PROG_NAME_MAXLEN] = "";
    uint32_t             n                            = (cfg->progNameLen < sizeof(name) - 1) ? cfg->progNameLen : (uint32_t)sizeof(name) - 1;

    memcpy(name, decoded, n);

    if (  ((gDevice.currentProgram < 0) || (gDevice.programCertainty == eProgramAssumed))
       && synth_prog_names_equal(name, gDevice.progName)) {
        gCurrentBank = cfg->startupSlot / 128;
        set_current_program(cfg->startupSlot, eProgramMatchedByName, NULL);
        LOG_DEBUG("Current program is the startup program by name\n");
    }
}

static void handle_prog_dump(const uint8_t * data, uint32_t length) {
    synth_backup_capture_dump(data, length, eBackupExpectKorgProgram);
    check_startup_probe(data, length);
    LOG_DEBUG("Received Program Data Dump (len=%u)\n", (unsigned)length);
}

// notes §32
static bool korg_decode_prog_dump(const uint8_t * data, uint32_t length, uint8_t * decoded, uint32_t decodedCap, uint32_t * outDecodedLen) {
    if (!is_synth_sysex(data, length)) {
        return false;
    }
    tPanelConfig *  cfg        = synth_panel_config();
    uint32_t        funcPos    = 3 + cfg->manufacturerIdLen;
    uint8_t         funcId     = data[funcPos];
    // notes §33
    uint32_t        extra;

    if (funcId == SYNTH_FUNC_CURR_PROG_DUMP) {
        extra = 1;
    } else if (funcId == SYNTH_FUNC_PROG_DUMP) {
        extra = 3;
    } else {
        return false;
    }
    uint32_t        skip       = funcPos + 1 + extra;

    if (length < skip + 1) {
        return false;
    }
    const uint8_t * payload    = data + skip;
    uint32_t        payloadLen = length - skip - 1; // exclude trailing F7

    *outDecodedLen = decode_7to8(payload, payloadLen, decoded, decodedCap);
    return true;
}

// notes §34
bool synth_decode_korg_prog_dump(const uint8_t * data, uint32_t length, uint8_t * decoded, uint32_t decodedCap, uint32_t * outDecodedLen) {
    return korg_decode_prog_dump(data, length, decoded, decodedCap, outDecodedLen);
}

bool synth_korg_program_dump_intact(const uint8_t * data, uint32_t length) {
    tPanelConfig * cfg        = synth_panel_config();
    static uint8_t decoded[4096];
    uint32_t       decodedLen = 0;

    if (!korg_decode_prog_dump(data, length, decoded, sizeof(decoded), &decodedLen)) {
        return false;
    }

    if (decodedLen < cfg->progNameLen) {
        return false;
    }
    uint32_t       bad        = 0;

    for (uint32_t i = 0; i < cfg->progNameLen; i++) {
        uint8_t ch = decoded[i];

        if ((ch != 0) && (ch != ' ') && ((ch < 0x20) || (ch >= 0x7F))) {
            bad++;
        }
    }

    return bad < 4;
}

void synth_decode_korg_name(const uint8_t * data, uint32_t length, char * outName, size_t outNameSize) {
    if (outNameSize == 0) {
        return;
    }
    tPanelConfig * cfg        = synth_panel_config();
    static uint8_t decoded[4096];
    uint32_t       decodedLen = 0;

    if (!korg_decode_prog_dump(data, length, decoded, sizeof(decoded), &decodedLen)) {
        return;
    }
    uint32_t       nameLen    = (decodedLen >= cfg->progNameLen) ? cfg->progNameLen : decodedLen;

    if (nameLen >= outNameSize) {
        nameLen = (uint32_t)(outNameSize - 1);
    }
    uint32_t       i;

    for (i = 0; i < nameLen; i++) {
        char c = (char)decoded[i];
        outName[i] = ((c >= 0x20) && (c <= 0x7F)) ? c : '?';
    }

    outName[i] = '\0';

    // notes §35
    while ((i > 0) && (outName[i - 1] == ' ')) {
        outName[--i] = '\0';
    }
}

// notes §36
void synth_decode_korg_category(const uint8_t * data, uint32_t length, char * outCategory, size_t outCategorySize, uint8_t * outIndex) {
    if (outIndex != NULL) {
        *outIndex = 0xFF; // "no category" (bankBrowser.h) — overwritten below only on a fully successful decode
    }

    if (outCategorySize == 0) {
        return;
    }
    tPanelDial *   dial       = find_panel_dial_by_label(synth_panel_config(), "Category");

    if (!dial || (dial->dumpOffset < 0)) {
        return;
    }
    static uint8_t decoded[4096];
    uint32_t       decodedLen = 0;

    if (!korg_decode_prog_dump(data, length, decoded, sizeof(decoded), &decodedLen)) {
        return;
    }

    if (decodedLen <= (uint32_t)dial->dumpOffset) {
        return;
    }
    uint32_t       raw        = (decoded[dial->dumpOffset] >> dial->dumpShift) & dial->dumpMask;

    if (raw < dial->nameCount) {
        strncpy(outCategory, dial->names[raw], outCategorySize - 1);
        outCategory[outCategorySize - 1] = '\0';

        if (outIndex != NULL) {
            *outIndex = (uint8_t)raw; // dial->nameCount is realistically well under 256 for any device's Category list
        }
    }
}

// notes §37
static uint8_t  gLastMoogDump[256];
static uint32_t gLastMoogDumpLen           = 0;

// notes §38
static bool     gAwaitingFreshDumpForPatch = false;

bool synth_dump_patch_in_flight(void) {
    return gAwaitingFreshDumpForPatch;
}

// notes §39
static bool synth_patch_moog_dump_cache(tPanelDial * dial, uint32_t rawValue) {
    if ((gLastMoogDumpLen == 0) || (dial->dumpBitWidth == 0)) {
        return false;
    }
    uint8_t * payload    = gLastMoogDump + 1;               // skip F0 — see handle_moog_panel_dump()'s own comment on why
    uint32_t  payloadLen = gLastMoogDumpLen - 1 - 1;        // exclude leading skip + trailing F7

    write_bitpacked_field(payload, payloadLen, dial->dumpOffset, dial->dumpBitOffset,
                          dial->dumpBitWidth, rawValue);

    if (dial->dumpBitWidth2 > 0) {
        write_bitpacked_field(payload, payloadLen, dial->dumpOffset2, dial->dumpBitOffset2,
                              dial->dumpBitWidth2, rawValue >> dial->dumpBitWidth);
    }
    return true;
}

// notes §40
static void synth_apply_pending_dump_patches(void) {
    tPanelConfig * cfg        = synth_panel_config();
    bool           anyPatched = false;

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        tPanelSection * section = &cfg->sections[s];

        for (uint32_t d = 0; d < section->dialCount; d++) {
            tPanelDial * dial = &section->dials[d];

            if (!dial->dumpSendAwaitingFreshData) {
                continue;
            }
            dial->dumpSendAwaitingFreshData = false;

            if (synth_patch_moog_dump_cache(dial, dial->pendingDumpRawValue)) {
                anyPatched = true;
                LOG_DEBUG("Patched %s=%u into freshly-fetched Panel Dump\n",
                          dial->id, (unsigned)dial->pendingDumpRawValue);
            }
        }
    }

    if (gProgNameAwaitingFreshData) {
        // notes §41
        gProgNameAwaitingFreshData = false;
        uint8_t * payload    = gLastMoogDump + 1;
        uint32_t  payloadLen = gLastMoogDumpLen - 1 - 1;
        uint32_t  globalBit  = (uint32_t)cfg->panelNameOffset * 7 + cfg->panelNameBitOffset;

        for (uint32_t c = 0; c < gPendingProgNameLen; c++) {
            uint32_t byteOffset = globalBit / 7;
            uint32_t bo         = globalBit % 7;

            write_bitpacked_field(payload, payloadLen, (int32_t)byteOffset, bo, 8, gPendingProgNameRaw[c]);
            globalBit += 8;
        }

        anyPatched                 = true;
        LOG_DEBUG("Patched program name into freshly-fetched Panel Dump\n");

        if (gDevice.programCertainty == eProgramConfirmed) {
            char renamed[sizeof(gDevice.progName)] = "";

            synth_decode_moog_name(payload, payloadLen, cfg->panelNameOffset, cfg->panelNameBitOffset, cfg->panelNameLen, cfg->nameLineWidth, renamed, sizeof(renamed));
            remember_confirmed_name(renamed); // our own rename of the confirmed slot's patch
        }
    }

    if (anyPatched) {
        midi_send(gLastMoogDump, gLastMoogDumpLen);
        LOG_DEBUG("Resent freshly-patched Panel Dump (%u bytes)\n", (unsigned)gLastMoogDumpLen);
    }
    gAwaitingFreshDumpForPatch = false;
}

// notes §107: "dumpFormat bitstream" - unpack, read every dial's field most significant bit first, take the name
static uint32_t read_msb_field(const uint8_t * body, uint32_t bodyLen, uint32_t at, uint32_t bits) {
    uint32_t value = 0;

    for (uint32_t i = 0; i < bits; i++) {
        uint32_t bit = at + i;

        value = (value << 1) | (((bit / 8) < bodyLen) ? ((body[bit / 8] >> (7 - (bit % 8))) & 1u) : 0u);
    }

    return value;
}

static void handle_bitstream_dump(const uint8_t * data, uint32_t length) {
    tPanelConfig * cfg                            = synth_panel_config();
    uint32_t       n                              = cfg->manufacturerIdLen;
    uint8_t        body[512];
    uint32_t       bodyLen                        = 0;
    uint32_t       acc                            = 0;
    uint32_t       have                           = 0;
    uint32_t       updated                        = 0;

    if (  (length < cfg->dumpPayloadAt + 2) || (length < n + 5) || (data[0] != MIDI_SYSEX_START) || (memcmp(&data[1], cfg->manufacturerId, n) != 0)
       || (data[n + 2] != cfg->familyId) || ((int32_t)data[n + 3] != cfg->dumpReplyCommand)) {
        LOG_DEBUG("Ignoring non-target SysEx (len=%u)\n", (unsigned)length);
        return;
    }

    for (uint32_t i = cfg->dumpPayloadAt; (i < length - 1) && (bodyLen < cfg->dumpBodyLength) && (bodyLen < sizeof(body)); i++) {
        acc   = (acc << 7) | (data[i] & 0x7Fu);
        have += 7;

        if (have >= 8) {
            have           -= 8;
            body[bodyLen++] = (uint8_t)(acc >> have);
            acc            &= (1u << have) - 1u;
        }
    }

    char           name[sizeof(gDevice.progName)] = "";

    for (uint32_t i = 0; (cfg->panelNameOffset >= 0) && (i < cfg->panelNameLen) && (i < sizeof(name) - 1); i++) {
        uint32_t at = (uint32_t)cfg->panelNameOffset + i;
        uint8_t  c  = (at < length - 1) ? data[at] : 0;

        if (c == 0) {
            break;
        }
        name[i] = ((c >= 32) && (c < 127)) ? (char)c : ' ';
    }

    for (size_t end = strlen(name); (end > 0) && (name[end - 1] == ' '); end--) {
        name[end - 1] = '\0';
    }

    if (name[0] != '\0') {
        memcpy(gDevice.progName, name, sizeof(gDevice.progName));
    }

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        tPanelSection * section = &cfg->sections[s];

        for (uint32_t d = 0; d < section->dialCount; d++) {
            tPanelDial * dial = &section->dials[d];

            if ((dial->dumpBitWidth == 0) || (dial->dumpOffset < 0)) {
                continue;
            }
            uint32_t     raw  = read_msb_field(body, bodyLen, ((uint32_t)dial->dumpOffset * 8) + dial->dumpBitOffset, dial->dumpBitWidth);

            if (dial->dumpSigned && (dial->dumpBitWidth < 32)) {
                raw ^= 1u << (dial->dumpBitWidth - 1); // two's complement to offset binary: -128..127 reads 0..255
            }
            apply_dial_wire_value(dial, raw, dial->dumpNativeMax);
            updated++;
        }
    }

    LOG_DEBUG("Bitstream dump: \"%s\", %u body bytes, %u dial(s) updated\n", name, (unsigned)bodyLen, (unsigned)updated);
}

// ---- The stored program, read as the library page reads it - notes §119 ----------------------------------------

static tSoundReader gSoundRead;
static bool         gSoundWanted;

static const tSoundLibraryFormat * library_format(void) {
    tPanelConfig * cfg = synth_panel_config();

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        if (cfg->sections[s].library.present) {
            return &cfg->sections[s].library.format;
        }
    }

    return NULL;
}

static void show_sound(const tSoundLibraryFormat * format, const uint8_t * sound) {
    tPanelConfig * cfg     = synth_panel_config();
    uint32_t       updated = 0;
    uint32_t       n       = 0;

    for (int32_t i = 0; (i < format->nameLength) && (n < sizeof(gDevice.progName) - 1) && (sound[format->nameAt + i] != 0); i++) {
        uint8_t c = sound[format->nameAt + i];

        gDevice.progName[n++] = ((c >= 32) && (c < 127)) ? (char)c : ' ';
    }

    gDevice.progName[n] = '\0';

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        for (uint32_t d = 0; d < cfg->sections[s].dialCount; d++) {
            tPanelDial * dial = &cfg->sections[s].dials[d];
            int32_t      at   = dial->dumpOffset;

            if ((at < 0) || (at + (dial->dumpWord ? 1 : 0) >= format->length)) {
                continue;
            }
            uint32_t     raw  = dial->dumpWord ? (uint32_t)(int32_t)(int16_t)(sound[at] | (sound[at + 1] << 8))
                                : ((uint32_t)sound[at] >> dial->dumpShift) & dial->dumpMask;

            dial->nrpnPending = false;
            apply_dial_wire_value(dial, raw, dial->dumpNativeMax);
            updated++;
        }
    }

    LOG_DEBUG("Stored program %d: \"%s\", %u dial(s) updated\n", (int)gDevice.currentProgram, gDevice.progName, (unsigned)updated);
}

void synth_put_off_sound_read(void) {
    if (gSoundRead.state == eSoundReadRunning) {
        sound_reader_stop(&gSoundRead);
        gSoundWanted = true;
    }
}

void synth_flush_sound_read(void) {
    const tSoundLibraryFormat * format  = synth_panel_config()->libraryDump ? library_format() : NULL;
    int32_t                     program = gDevice.currentProgram;

    if ((format == NULL) || library_page_reading()) {
        return;
    }

    if (gSoundWanted && gDevice.connected && (program >= 0) && (program < format->banks * format->perBank)) {
        gSoundWanted = false;
        sound_reader_stop(&gSoundRead);
        sound_reader_start(&gSoundRead, format, (uint32_t)program, 1);
    }

    if (sound_reader_tick(&gSoundRead, NULL, monotonic_ms() / 1000.0, midi_send) && (program == (int32_t)gSoundRead.first)) {
        show_sound(format, gSoundRead.sound);
        synthlib_request_redraw();
    }
}

// ---- NRPN edits, out and in - notes §120 -----------------------------------------------------------------------

#define NRPN_GAP_MS     (15.0)
#define NRPN_ECHO_MS    (600.0)    // what comes back this soon after an edit here is the instrument repeating it

static double  gNrpnSentMs;
static uint8_t gNrpnHigh = 127;
static uint8_t gNrpnLow  = 127;
static uint8_t gNrpnMsb;

static void send_nrpn(const tPanelDial * dial) {
    const tSendList * list  = (dial->nrpnList >= 0) ? &synth_panel_config()->sendLists[dial->nrpnList] : NULL;
    int32_t           value = (int32_t)get_panel_dial_value(dial) + dial->storageOffset;
    uint32_t          wire  = (uint32_t)(value * (int32_t)dial->nrpnScale) & 0x3FFF;

    if (list != NULL) {
        if ((value < 0) || ((uint32_t)value >= list->count)) {
            return;
        }
        wire = list->values[value];
    } else if (dial->nrpnMsb >= 0) {
        wire = ((uint32_t)dial->nrpnMsb << 7) | (wire & 0x7F);
    }
    midi_send_cc(gDevice.id, 99, (uint8_t)(dial->nrpn >> 7));
    midi_send_cc(gDevice.id, 98, (uint8_t)(dial->nrpn & 0x7F));
    midi_send_cc(gDevice.id, 6, (uint8_t)(wire >> 7));
    midi_send_cc(gDevice.id, 38, (uint8_t)(wire & 0x7F));
}

// One in each pass, the value it has by then
void synth_flush_nrpn_edits(void) {
    tPanelConfig * cfg = synth_panel_config();
    double         now = monotonic_ms();

    if ((now - gNrpnSentMs) < NRPN_GAP_MS) {
        return;
    }

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        for (uint32_t d = 0; d < cfg->sections[s].dialCount; d++) {
            tPanelDial * dial = &cfg->sections[s].dials[d];

            if (dial->nrpnPending) {
                dial->nrpnPending = false;
                gNrpnSentMs       = now;
                send_nrpn(dial);
                return;
            }
        }
    }
}

static void nrpn_heard(uint32_t number, uint8_t msb, uint8_t lsb) {
    tPanelConfig * cfg = synth_panel_config();
    double         now = monotonic_ms();

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        for (uint32_t d = 0; d < cfg->sections[s].dialCount; d++) {
            tPanelDial * dial  = &cfg->sections[s].dials[d];

            if (!dial->hasNrpn || (dial->nrpn != number) || ((dial->nrpnMsb >= 0) && (dial->nrpnMsb != msb)) || ((now - dial->nrpnSetMs) < NRPN_ECHO_MS)) {
                continue;
            }

            if (dial->nrpnList >= 0) {
                const tSendList * list = &cfg->sendLists[dial->nrpnList];

                for (uint32_t i = 0; i < list->count; i++) {
                    if (list->values[i] == (((uint32_t)msb << 7) | lsb)) {
                        apply_dial_wire_value(dial, i, 0);
                    }
                }

                continue;
            }
            int32_t      value = (dial->nrpnMsb >= 0) ? lsb : ((msb << 7) | lsb);
            int32_t      turn  = (dial->nrpnMsb >= 0) ? 128 : 16384;

            if ((dial->storageOffset < 0) && (value >= turn / 2)) {
                value -= turn;
            }
            apply_dial_wire_value(dial, (uint32_t)(value / (int32_t)dial->nrpnScale), 0);
        }
    }
}

// True for the four controllers an NRPN is made of
static bool handle_nrpn_cc(uint8_t cc, uint8_t value) {
    switch (cc) {
        case 99:
            gNrpnHigh = value;
            return true;

        case 98:
            gNrpnLow  = value;
            return true;

        case 6:
            gNrpnMsb  = value;
            return true;

        case 38:

            if ((gNrpnHigh != 127) || (gNrpnLow != 127)) {
                nrpn_heard(((uint32_t)gNrpnHigh << 7) | gNrpnLow, gNrpnMsb, value);
            }
            return true;

        default:
            return false;
    }
}

// notes §109: "dumpFormat parts" - the program's messages kept as they came, dials read from them, an edit written
// into them and the whole program sent back
#define PART_MAX_BYTES       (520)
#define PART_EDIT_MS         (20.0)     // notes §111: between passes of single-byte messages
#define PART_EDITS_A_PASS    (2)
#define PARTS_RESEND_MS      (500.0)    // a whole program at most this often
#define PARTS_BETWEEN_MS     (200.0)    // between one message of it and the next

static uint8_t  gPartData[PANEL_MAX_DUMP_PARTS][PART_MAX_BYTES];
static uint8_t  gPartHead[PANEL_MAX_DUMP_PARTS][16];   // each reply's bytes before its data, for "*" in a send
static bool     gPartHave[PANEL_MAX_DUMP_PARTS];
static bool     gPartsDirty;
static double   gPartsSentMs;
static uint32_t gPartsNext;             // the next message of a program being sent; 0 = none waiting
static double   gPartsNextAtMs;

static uint8_t * part_byte(uint32_t part, int32_t offset) {
    tPanelConfig * cfg = synth_panel_config();

    if ((part >= cfg->dumpPartCount) || (offset < 0) || ((uint32_t)offset >= cfg->dumpParts[part].length) || (cfg->dumpParts[part].length > PART_MAX_BYTES)) {
        return NULL;
    }
    return &gPartData[part][offset];
}

static int32_t matching_part(const uint8_t * data, uint32_t length) {
    tPanelConfig * cfg = synth_panel_config();

    for (uint32_t p = 0; p < cfg->dumpPartCount; p++) {
        bool match = (length >= cfg->dumpParts[p].dataAt + cfg->dumpParts[p].length + 1) && (length >= cfg->dumpParts[p].replyLen) && (cfg->dumpParts[p].replyLen > 0);

        for (uint32_t i = 0; match && (i < cfg->dumpParts[p].replyLen); i++) {
            match = (cfg->dumpParts[p].reply[i] == PANEL_DUMP_ANY_BYTE) || (data[i] == (uint8_t)cfg->dumpParts[p].reply[i]);
        }

        if (match) {
            return (int32_t)p;
        }
    }

    return -1;
}

static bool    gPartByteDirty[PANEL_MAX_DUMP_PARTS][PART_MAX_BYTES];  // notes §111
static bool    gPartBytesWaiting;
static double  gPartBytesSentMs;

// notes §110: every program of every bank read is kept, so a program change shows it without asking again
#define PARTS_REQUEST_WAIT_MS    (60000.0)   // a bank asked for and not finished is not asked for again before this

static uint8_t gPartCache[PANEL_MAX_BANKS][128][PANEL_MAX_DUMP_PARTS][PART_MAX_BYTES];
static uint8_t gPartCacheHead[PANEL_MAX_BANKS][128][PANEL_MAX_DUMP_PARTS][16];
static uint8_t gPartCacheHave[PANEL_MAX_BANKS][128];   // one bit per part
static bool    gPartsForceRead;
static int32_t gPartsRequestedBank = -1;
static double  gPartsRequestedMs;

static bool parts_cached(void) {
    tPanelConfig * cfg = synth_panel_config();

    return (cfg->dumpBankAt >= 0) && (cfg->dumpProgramAt >= 0);
}

static int32_t parts_current_bank(void) {
    return (gDevice.currentProgram >= 0) ? (gDevice.currentProgram / 128) : 0;
}

static int32_t parts_current_program(void) {
    return (gDevice.currentProgram >= 0) ? (gDevice.currentProgram % 128) : 0;
}

static void apply_part(int32_t part, const uint8_t * head, const uint8_t * bytes);

// True when the current program is shown from the copy, or its bank is already on its way
static bool parts_request_not_needed(int32_t bank) {
    tPanelConfig * cfg     = synth_panel_config();
    int32_t        program = parts_current_program();
    bool           force   = gPartsForceRead;
    uint8_t        all     = (uint8_t)((1u << cfg->dumpPartCount) - 1u);

    gPartsForceRead     = false;

    if (!parts_cached() || (bank < 0) || (bank >= PANEL_MAX_BANKS)) {
        return false;
    }

    if (!force && (gPartCacheHave[bank][program] == all)) {
        for (uint32_t p = 0; p < cfg->dumpPartCount; p++) {
            apply_part((int32_t)p, gPartCacheHead[bank][program][p], gPartCache[bank][program][p]);
        }

        LOG_DEBUG("Program %d of bank %d shown from the kept copy\n", (int)program, (int)bank);
        return true;
    }

    if (!force && (gPartsRequestedBank == bank) && ((monotonic_ms() - gPartsRequestedMs) < PARTS_REQUEST_WAIT_MS)) {
        return true;
    }
    gPartsRequestedBank = bank;
    gPartsRequestedMs   = monotonic_ms();
    return false;
}

void synth_request_state_dump_fresh(void) {
    gPartsForceRead = true;
    synth_request_state_dump();
}

static void handle_parts_dump(const uint8_t * data, uint32_t length) {
    tPanelConfig *  cfg   = synth_panel_config();
    int32_t         part  = matching_part(data, length);

    if (part < 0) {
        LOG_DEBUG("Ignoring non-target SysEx (len=%u)\n", (unsigned)length);
        return;
    }
    const uint8_t * bytes = &data[cfg->dumpParts[part].dataAt];

    if (parts_cached() && ((uint32_t)cfg->dumpBankAt < length) && ((uint32_t)cfg->dumpProgramAt < length)) {
        uint32_t bank    = PANEL_MAX_BANKS;   // the dump names its bank by the Bank Select value that picks it
        uint32_t program = data[cfg->dumpProgramAt];

        for (uint32_t b = 0; b < cfg->bankCount; b++) {
            if (data[cfg->dumpBankAt] == (uint8_t)((cfg->banks[b].lsb >= 0) ? cfg->banks[b].lsb : cfg->banks[b].msb)) {
                bank = b;
            }
        }

        if ((bank < PANEL_MAX_BANKS) && (program < 128)) {
            memcpy(gPartCache[bank][program][part], bytes, cfg->dumpParts[part].length);
            memcpy(gPartCacheHead[bank][program][part], data, (cfg->dumpParts[part].dataAt < 16) ? cfg->dumpParts[part].dataAt : 16);
            gPartCacheHave[bank][program] |= (uint8_t)(1u << part);

            if ((program == 127) && (part == (int32_t)cfg->dumpPartCount - 1) && (gPartsRequestedBank == (int32_t)bank)) {
                gPartsRequestedBank = -1;   // the whole bank is in
            }
        }

        if (((int32_t)bank != parts_current_bank()) || ((int32_t)program != parts_current_program()) || (bank >= PANEL_MAX_BANKS)) {
            return;   // another program of a bank being sent: kept, not shown
        }
    } else if ((cfg->dumpProgramAt >= 0) && ((uint32_t)cfg->dumpProgramAt < length) && (data[cfg->dumpProgramAt] != parts_current_program())) {
        return;
    }
    apply_part(part, data, bytes);
}

// panelConfig.h notes §69: a dial whose positions are a fixed distance apart in its byte
static uint32_t dial_from_byte(const tPanelDial * dial, uint8_t byte) {
    uint32_t raw = ((uint32_t)byte >> dial->dumpShift) & dial->dumpMask;

    return (dial->dumpStep == 0) ? raw : (raw <= dial->dumpFirst) ? 0 : ((raw - dial->dumpFirst + (dial->dumpStep / 2)) / dial->dumpStep);
}

static uint32_t dial_to_byte(const tPanelDial * dial, uint32_t position) {
    return (dial->dumpStep == 0) ? position : dial->dumpFirst + (position * dial->dumpStep);
}

// One message of the current program: the copy an edit is made to, the name, and the dials it holds
static void apply_part(int32_t part, const uint8_t * head, const uint8_t * bytes) {
    tPanelConfig * cfg     = synth_panel_config();
    uint32_t       updated = 0;

    memcpy(gPartData[part], bytes, cfg->dumpParts[part].length);
    memcpy(gPartHead[part], head, (cfg->dumpParts[part].dataAt < sizeof(gPartHead[part])) ? cfg->dumpParts[part].dataAt : sizeof(gPartHead[part]));
    gPartHave[part] = true;
    gPartsDirty     = false;   // what the synth sent replaces an edit not yet sent
    memset(gPartByteDirty[part], 0, sizeof(gPartByteDirty[part]));

    if (part == 0) {
        char name[sizeof(gDevice.progName)] = "";

        for (uint32_t i = 0; (cfg->panelNameOffset >= 0) && (i < cfg->panelNameLen) && (i < sizeof(name) - 1); i++) {
            const uint8_t * c = part_byte(0, cfg->panelNameOffset + (int32_t)i);

            name[i] = ((c != NULL) && (*c >= 32) && (*c < 127)) ? (char)*c : ' ';
        }

        for (size_t end = strlen(name); (end > 0) && (name[end - 1] == ' '); end--) {
            name[end - 1] = '\0';
        }

        if (name[0] != '\0') {
            memcpy(gDevice.progName, name, sizeof(gDevice.progName));
        }
    }

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        tPanelSection * section = &cfg->sections[s];

        for (uint32_t d = 0; d < section->dialCount; d++) {
            tPanelDial *    dial = &section->dials[d];
            const uint8_t * byte = (dial->dumpPart == (uint32_t)part) ? part_byte(dial->dumpPart, dial->dumpOffset) : NULL;

            if (byte != NULL) {
                apply_dial_wire_value(dial, dial_from_byte(dial, *byte), dial->dumpNativeMax);
                updated++;
            }
        }
    }

    LOG_DEBUG("Program part %d of program %d: \"%s\", %u dial(s) updated\n", (int)part, (int)parts_current_program(), gDevice.progName, (unsigned)updated);
}

// Every dial bound to a byte of a part, set from it - one parameter may be on several pages
static void show_part_byte(uint32_t part, int32_t offset, const tPanelDial * except) {
    tPanelConfig *  cfg  = synth_panel_config();
    const uint8_t * byte = part_byte(part, offset);

    for (uint32_t s = 0; (byte != NULL) && (s < cfg->sectionCount); s++) {
        for (uint32_t d = 0; d < cfg->sections[s].dialCount; d++) {
            tPanelDial * dial = &cfg->sections[s].dials[d];

            if ((dial != except) && (dial->dumpPart == part) && (dial->dumpOffset == offset)) {
                apply_dial_wire_value(dial, dial_from_byte(dial, *byte), dial->dumpNativeMax);
            }
        }
    }
}

static int32_t part_edit_for(uint32_t part, int32_t offset) {
    tPanelConfig * cfg = synth_panel_config();

    for (uint32_t e = 0; e < cfg->partEditCount; e++) {
        if ((cfg->partEdits[e].part == part) && (offset >= (int32_t)cfg->partEdits[e].from) && (offset <= (int32_t)cfg->partEdits[e].to)) {
            return (int32_t)e;
        }
    }

    return -1;
}

// notes §111: an edit the device takes as one byte; false if it has no message for it
static bool queue_part_byte(const tPanelDial * dial, uint32_t raw) {
    uint8_t * byte = part_byte(dial->dumpPart, dial->dumpOffset);

    if ((byte == NULL) || (part_edit_for(dial->dumpPart, dial->dumpOffset) < 0)) {
        return false;
    }

    if (!gPartHave[dial->dumpPart]) {
        if ((dial->dumpShift != 0) || ((dial->dumpMask & 0x7F) != 0x7F)) {
            return true;    // the byte's other bits are not known yet
        }
        *byte = (uint8_t)(dial_to_byte(dial, raw) & 0x7F);
        show_part_byte(dial->dumpPart, dial->dumpOffset, dial);
    }
    gPartByteDirty[dial->dumpPart][dial->dumpOffset] = true;
    gPartBytesWaiting                                = true;
    return true;
}

static void send_part_byte(uint32_t part, int32_t offset) {
    tPanelConfig * cfg = synth_panel_config();
    int32_t        e   = part_edit_for(part, offset);
    uint8_t        msg[17];
    uint32_t       n   = 0;

    if (e < 0) {
        return;
    }

    for (uint32_t i = 0; i < cfg->partEdits[e].sendLen; i++) {
        int16_t b = cfg->partEdits[e].send[i];

        msg[n++] = (b == PANEL_DUMP_DEVICE_BYTE) ? gDevice.id
                   : (b == PANEL_DUMP_AT_BYTE) ? (uint8_t)((uint32_t)offset - cfg->partEdits[e].from)
                   : (b == PANEL_DUMP_VALUE_BYTE) ? (uint8_t)(*part_byte(part, offset) & 0x7F) : (uint8_t)b;
    }

    msg[n++] = MIDI_SYSEX_END;
    midi_send(msg, n);
}

static void flush_part_bytes(double now) {
    tPanelConfig * cfg  = synth_panel_config();
    uint32_t       sent = 0;

    if (!gPartBytesWaiting || ((now - gPartBytesSentMs) < PART_EDIT_MS)) {
        return;
    }

    for (uint32_t part = 0; part < cfg->dumpPartCount; part++) {
        for (uint32_t offset = 0; (offset < cfg->dumpParts[part].length) && (offset < PART_MAX_BYTES); offset++) {
            if (!gPartByteDirty[part][offset]) {
                continue;
            }

            if (sent == PART_EDITS_A_PASS) {
                return;   // the rest next time
            }
            gPartByteDirty[part][offset] = false;
            send_part_byte(part, (int32_t)offset);
            gPartBytesSentMs             = now;
            sent++;
        }
    }

    gPartBytesWaiting = false;
}

// One byte of the program, as the device reports it
static void take_part_byte(uint32_t part, int32_t offset, uint8_t value) {
    uint8_t * byte = part_byte(part, offset);

    if (byte != NULL) {
        *byte                        = value;
        gPartByteDirty[part][offset] = false;
        show_part_byte(part, offset, NULL);
    }
}

static bool handle_part_edit(const uint8_t * data, uint32_t length) {
    tPanelConfig * cfg = synth_panel_config();

    for (uint32_t e = 0; e < cfg->partEditCount; e++) {
        int32_t offset = -1;
        int32_t value  = -1;
        bool    match  = length == (cfg->partEdits[e].sendLen + 1);

        for (uint32_t i = 0; match && (i < cfg->partEdits[e].sendLen); i++) {
            int16_t b = cfg->partEdits[e].send[i];

            if (b == PANEL_DUMP_AT_BYTE) {
                offset = (int32_t)cfg->partEdits[e].from + data[i];
            } else if (b == PANEL_DUMP_VALUE_BYTE) {
                value = data[i];
            } else if ((b >= 0) && (b < PANEL_DUMP_LOOSE_BYTE)) {
                match = data[i] == (uint8_t)b;
            }
        }

        if (match && (offset >= 0) && (offset <= (int32_t)cfg->partEdits[e].to) && (value >= 0)) {
            take_part_byte(cfg->partEdits[e].part, offset, (uint8_t)value);
            return true;
        }
    }

    return false;
}

// A device whose controllers are its program's bytes ("ccIn")
static bool handle_part_cc(uint8_t cc, uint8_t value) {
    tPanelConfig * cfg = synth_panel_config();

    if ((cc < 128) && (cfg->controllerByte[cc] != 0)) {   // panelConfig.h notes §70
        take_part_byte(0, (int32_t)cfg->controllerByte[cc], value);
        return true;
    }

    for (uint32_t e = 0; e < cfg->partEditCount; e++) {
        if (cfg->partEdits[e].ccIn && ((cfg->partEdits[e].from + cc) <= cfg->partEdits[e].to)) {
            take_part_byte(cfg->partEdits[e].part, (int32_t)(cfg->partEdits[e].from + cc), value);
            return true;
        }
    }

    return false;
}

// An edited dial's value, written into the part it lives in; true if it has a place there
static bool write_dial_to_parts(const tPanelDial * dial, uint32_t raw) {
    uint8_t * byte = part_byte(dial->dumpPart, dial->dumpOffset);

    if ((byte == NULL) || !gPartHave[dial->dumpPart]) {
        return false;
    }
    *byte = (uint8_t)((*byte & ~(dial->dumpMask << dial->dumpShift)) | ((dial_to_byte(dial, raw) & dial->dumpMask) << dial->dumpShift));
    show_part_byte(dial->dumpPart, dial->dumpOffset, dial);
    return true;
}

static void send_part(uint32_t part) {
    tPanelConfig * cfg = synth_panel_config();
    uint8_t        msg[16 + PART_MAX_BYTES + 2];   // prefix, data, checksum, F7
    uint32_t       n   = 0;

    for (uint32_t i = 0; i < cfg->dumpParts[part].sendLen; i++) {
        int16_t b = cfg->dumpParts[part].send[i];

        msg[n++] = (b == PANEL_DUMP_DEVICE_BYTE) ? gDevice.id : (b == PANEL_DUMP_COPY_BYTE) ? gPartHead[part][(i < 16) ? i : 15] : (uint8_t)b;
    }

    memcpy(&msg[n], gPartData[part], cfg->dumpParts[part].length);
    n       += cfg->dumpParts[part].length;

    if ((cfg->dumpChecksumFrom >= 0) && ((uint32_t)cfg->dumpChecksumFrom < n)) {
        uint32_t sum = 0;

        for (uint32_t i = (uint32_t)cfg->dumpChecksumFrom; i < n; i++) {
            sum += msg[i];
        }

        msg[n++] = (uint8_t)(sum & 0x7F);
    }
    msg[n++] = MIDI_SYSEX_END;
    midi_send(msg, n);
    LOG_DEBUG("Sent program part %u (%u bytes)\n", (unsigned)part, (unsigned)n);
}

// notes §121: a sound held on this computer, into the instrument's edit buffer
bool synth_can_load_sound(int32_t length) {
    const tPanelConfig * cfg = synth_panel_config();

    return gDevice.connected && cfg->partsDump && (cfg->dumpPartCount == 1) && (cfg->dumpParts[0].sendLen > 0)
           && (length > 0) && ((uint32_t)length == cfg->dumpParts[0].length) && (length <= PART_MAX_BYTES);
}

void synth_load_sound(const uint8_t * sound, int32_t length) {
    const tPanelConfig * cfg                        = synth_panel_config();
    uint8_t              head[sizeof(gPartHead[0])] = {0};

    if (!synth_can_load_sound(length)) {
        return;
    }

    for (uint32_t i = 0; (i < cfg->dumpParts[0].replyLen) && (i < sizeof(head)); i++) {
        head[i] = (cfg->dumpParts[0].reply[i] == PANEL_DUMP_ANY_BYTE) ? 0x7F : (uint8_t)cfg->dumpParts[0].reply[i];
    }

    if (gPartHave[0]) {
        memcpy(head, gPartHead[0], sizeof(head));   // the device number it answered with
    }
    apply_part(0, head, sound);
    gPartsNext  = 0;
    gPartsDirty = true;
}

void synth_forget_program_parts(void) {
    memset(gPartHave, 0, sizeof(gPartHave));
    memset(gPartData, 0, sizeof(gPartData));
    memset(gPartByteDirty, 0, sizeof(gPartByteDirty));
    memset(gPartCacheHave, 0, sizeof(gPartCacheHave));
    gPartsDirty         = false;
    gPartBytesWaiting   = false;
    gPartsNext          = 0;
    gPartsRequestedBank = -1;
    sound_reader_stop(&gSoundRead);   // before the layout it came from goes
    gSoundWanted        = false;
}

void synth_flush_pending_part_sends(void) {
    tPanelConfig * cfg = synth_panel_config();
    double         now = monotonic_ms();

    if (!cfg->partsDump || (cfg->dumpPartCount == 0)) {
        return;
    }
    flush_part_bytes(now);

    if (gPartsNext > 0) {
        if (now >= gPartsNextAtMs) {
            send_part(gPartsNext);
            gPartsNext     = ((gPartsNext + 1) < cfg->dumpPartCount) ? (gPartsNext + 1) : 0;
            gPartsNextAtMs = now + PARTS_BETWEEN_MS;
        }
        return;
    }

    if (!gPartsDirty || ((now - gPartsSentMs) < PARTS_RESEND_MS)) {
        return;
    }
    gPartsDirty    = false;
    gPartsSentMs   = now;
    send_part(0);
    gPartsNext     = (cfg->dumpPartCount > 1) ? 1 : 0;
    gPartsNextAtMs = now + PARTS_BETWEEN_MS;
}

static void handle_moog_panel_dump(const uint8_t * data, uint32_t length) {
    const uint32_t  skip       = 1; // F0 only

    if (length < skip + 1) {
        LOG_ERROR("Moog panel dump too short (%u)\n", (unsigned)length);
        return;
    }
    const uint8_t * payload    = data + skip;
    uint32_t        payloadLen = length - skip - 1; // exclude trailing F7

    if (length <= sizeof(gLastMoogDump)) {
        memcpy(gLastMoogDump, data, length);
        gLastMoogDumpLen = length;
    } else {
        LOG_ERROR("Moog panel dump (%u bytes) too big to cache for resend (max %u)\n",
                  (unsigned)length, (unsigned)sizeof(gLastMoogDump));
    }
    extract_moog_panel_info(payload, payloadLen);
    // notes §42
    synth_backup_capture_dump(data, length, eBackupExpectLive);
    synth_apply_pending_dump_patches();
}

// notes §43
void synth_apply_moog_panel_dump_locally(const uint8_t * data, uint32_t length) {
    const uint32_t skip = 1;    // F0 only, matching handle_moog_panel_dump()

    if ((data == NULL) || (length < (skip + 2))) {
        return;
    }
    extract_moog_panel_info(data + skip, length - skip - 1);   // trailing F7 excluded
}

// notes §44
static void handle_moog_single_preset_dump(const uint8_t * data, uint32_t length) {
    const uint32_t  skip            = 1; // F0 only — see handle_moog_panel_dump()'s comment on why

    if (length < skip + 1) {
        LOG_ERROR("Moog single preset dump too short (%u)\n", (unsigned)length);
        return;
    }
    const uint8_t * payload         = data + skip;
    uint32_t        payloadLen      = length - skip - 1; // exclude trailing F7
    tPanelConfig *  cfg             = synth_panel_config();

    // notes §45
    bool            nameSweepActive = synth_backup_export_progress_is_name_sweep();

    if (!nameSweepActive) {
        char name[sizeof(gDevice.progName)];

        name[0]                                        = '\0';
        synth_decode_moog_name(payload, payloadLen, cfg->presetNameOffset, cfg->presetNameBitOffset, cfg->presetNameLen, cfg->nameLineWidth, name, sizeof(name));

        // notes §46
        strncpy(gDevice.progName, name, sizeof(gDevice.progName) - 1);
        gDevice.progName[sizeof(gDevice.progName) - 1] = '\0';

        // notes §47
        if (length > 5) {
            synth_backup_note_preset_name((uint32_t)data[5] + 1, name);
        }
    }
    synth_backup_capture_dump(data, length, eBackupExpectPreset); // no-op unless a by-number Backup is pending — see synthBackup.c; after the name decode so a by-number backup's default filename can use it
}

// notes §48
static void handle_moog_all_presets_dump(const uint8_t * data, uint32_t length) {
    synth_backup_capture_dump(data, length, eBackupExpectBank);
}

static void handle_parameter_change(const uint8_t * data, uint32_t length) {
    // Format: F0 <mfrId> 3g 46 41 0mm pp pp vv vv F7
    // group(m), paramLSB, paramMSB, valueLSB, valueMSB start right after the
    // header (F0+mfrId+chan+fam+func = 4+n bytes).
    tPanelConfig * cfg     = synth_panel_config();
    uint32_t       base    = 4 + cfg->manufacturerIdLen;

    if (length < base + 5) {
        return;
    }
    uint8_t        group   = data[base] & 0x0F;
    uint16_t       paramId = (uint16_t)(data[base + 1] | ((uint16_t)(data[base + 2] & 0x7F) << 7));
    uint16_t       value   = (uint16_t)(data[base + 3] | ((uint16_t)(data[base + 4] & 0x7F) << 7));

    LOG_DEBUG("PARAM_CHANGE group=%u param=%u value=%u\n",
              (unsigned)group, (unsigned)paramId, (unsigned)value);

    if (  (group == SYNTH_PARAM_GROUP_PROG) && (paramId >= 1) && (paramId <= cfg->progNameLen)
       && (paramId < sizeof(gDevice.progName))) {
        char c = (char)(value & 0x7F);
        gDevice.progName[paramId - 1]                                                                                   = ((c >= 0x20) && (c <= 0x7F)) ? c : '?';
        gDevice.progName[cfg->progNameLen < sizeof(gDevice.progName) ? cfg->progNameLen : sizeof(gDevice.progName) - 1] = '\0';
        LOG_DEBUG("Program name updated: \"%s\"\n", gDevice.progName);
    } else {
        // notes §49, §104
        tPanelDial * dial    = NULL;

        int32_t      variant = -1;

        for (uint32_t s = 0; (s < cfg->sectionCount) && !dial; s++) {
            dial = find_panel_dial_by_param(&cfg->sections[s], group, paramId);
        }

        // notes §94
        for (uint32_t v = 0; !dial && (v < cfg->pageVariantCount); v++) {
            for (uint32_t s = 0; (s < cfg->sectionCount) && !dial; s++) {
                tPanelSection * section = &cfg->sections[s];

                if (section_variant(section, (int32_t)v)) {
                    dial    = find_panel_dial_by_param(section, group, (uint32_t)((int32_t)paramId - section_param_delta(section, (int32_t)v)));
                    variant = dial ? (int32_t)v : -1;
                }
            }
        }

        if (dial) {
            // notes §50
            uint32_t        rawForDial = dial->wireSigned ? decode_signed_param_wire_value(dial, value) : value;
            tPanelSection * section    = panel_section_of_dial(cfg, dial);

            cache_store_dial_value(dial, section, variant, (int32_t)rawForDial);

            if (variant == section_active_variant(section)) {
                apply_dial_wire_value(dial, rawForDial, (dial->dumpNativeMax != 0) ? dial->dumpNativeMax : dial->nativeMax);
            }
            synthlib_request_redraw();
            LOG_DEBUG("Param %u/%u (%s) = %u\n", (unsigned)group, (unsigned)paramId, dial->label, (unsigned)value);
        }
    }
}

// ── Public API ────────────────────────────────────────────────────────────────

void synth_on_connected(void) {
    LOG_DEBUG("Synth connected (channel byte 0x%02X)\n", SYNTH_SYSEX_CHANNEL_BYTE(gDevice.id));
    memset(gDevice.progName, 0, sizeof(gDevice.progName));
    gProgramChangeSeen               = -1;
    gNameBeforeProgramChange[0]      = '\0';
    gProgramChangeInBank             = -1;
    gCurrentBank                     = -1;
    gBankSelectMsb                   = -1;
    gBankSelectLsb                   = -1;
    gDevice.programChangeTransmitOff = false;
    gStartupProbeSent                = false;
    gStartupProbePending             = false;
    set_current_program(-1, eProgramUnknown, NULL); // types.h notes §2
    // notes §51

    // notes §52
    tPanelConfig * cfg = synth_panel_config();

    if (cfg->startupSlot >= 0) {
        set_current_program(cfg->startupSlot, eProgramAssumed, NULL); // notes §101
    }

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        tPanelSection * section = &cfg->sections[s];

        for (uint32_t d = 0; d < section->dialCount; d++) {
            apply_dial_wire_value(&section->dials[d], 0, section->dials[d].nativeMax);
        }
    }

    // panelConfig.h notes §73
    memset(gBlockShown, 0, sizeof(gBlockShown));
    sample_names_reset();

    for (uint32_t b = 0; b < PANEL_MAX_DUMP_BLOCKS; b++) {
        atomic_store(&gBlockObject[b], 0);
    }

    // notes §53
    synth_request_state_dump();
    synth_request_bank_map();
    synth_request_dump_blocks();
}

void synth_request_current_program(void) {
    // F0 42 3g 46 10 00 F7
    uint8_t  msg[SHORT_MSG_MAX];
    uint32_t pos = build_header(msg, SYNTH_FUNC_CURR_PROG_DUMP_REQ);

    msg[pos++] = 0x00;
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    LOG_DEBUG("Sent CURR_PROG_DUMP_REQ\n");
}

// notes §54
static void synth_request_kronos_current_object_dump(uint8_t obj) {
    uint8_t  msg[SHORT_MSG_MAX];
    uint32_t pos = build_header(msg, 0x74);

    msg[pos++] = obj;
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    LOG_DEBUG("Sent Kronos Current Object Dump Request (obj=0x%02X)\n", (unsigned)obj);
}

// notes §55
static void synth_send_kronos_parameter_change(tKronosAddress at, int32_t value) {
    uint8_t  msg[SHORT_MSG_MAX];
    uint32_t pos = build_header(msg, at.func);
    uint32_t v21 = (uint32_t)value & 0x1FFFFF; // 21-bit 2's complement — see *4 in KRONOS_MIDI_SysEx.txt

    msg[pos++] = (uint8_t)(at.typ & 0x7F);
    msg[pos++] = (uint8_t)(at.soc & 0x7F);
    msg[pos++] = (uint8_t)(at.sub & 0x7F);

    if (at.pid >= KRONOS_LONG_PID) {
        msg[pos++] = KRONOS_LONG_PID;
        msg[pos++] = (uint8_t)((at.pid >> 7) & 0x7F);
    }
    msg[pos++] = (uint8_t)(at.pid & 0x7F);
    msg[pos++] = (uint8_t)(at.idx & 0x7F);
    msg[pos++] = (uint8_t)((v21 >> 14) & 0x7F); // valueH: bit14-20
    msg[pos++] = (uint8_t)((v21 >> 7) & 0x7F);  // valueM: bit7-13
    msg[pos++] = (uint8_t)(v21 & 0x7F);         // valueL: bit0-6
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    LOG_DEBUG("Sent Kronos Parameter Change %02X: TYP=%u SOC=%u SUB=%u PID=%u IDX=%u value=%d\n",
              (unsigned)at.func, (unsigned)at.typ, (unsigned)at.soc, (unsigned)at.sub, (unsigned)at.pid, (unsigned)at.idx, (int)value);
}

int32_t synth_dump_length(int32_t block) {
    uint32_t len;

    pthread_mutex_lock(&gProgCacheLock);
    dump_cache(block, &len);
    pthread_mutex_unlock(&gProgCacheLock);
    return (int32_t)len;
}

int32_t synth_dump_byte(int32_t block, int32_t offset) {
    int32_t   value = -1;
    uint32_t  len;

    pthread_mutex_lock(&gProgCacheLock);
    uint8_t * cache = dump_cache(block, &len);

    if ((offset >= 0) && ((uint32_t)offset < len)) {
        value = cache[offset];
    }
    pthread_mutex_unlock(&gProgCacheLock);
    return value;
}

// panelConfig.h notes §84
static bool section_selected_at(const tPanelSection * section, int32_t variant, int32_t step) {
    int32_t block  = synth_section_block(section, variant);
    int32_t length = synth_dump_length(block);
    int32_t delta  = section_dump_delta_at(section, variant, step);

    if (length <= 0) {
        return (section->showIfOffset < 0) || ((block < 0) && !section->followed);   // notes §117
    }

    if (!panel_section_fits_dump(section, (uint32_t)length)) {
        return false;
    }

    if (section->showIfOffset >= 0) {
        int32_t value = synth_dump_byte(block, section->showIfOffset + delta);

        if ((value >= 0) && (((uint32_t)value < section->showIfValue) || ((uint32_t)value > section->showIfValueMax))) {
            return false;
        }
    }

    if (section->showIfBitsOffset >= 0) {
        int32_t low  = synth_dump_byte(block, section->showIfBitsOffset + delta);
        int32_t high = synth_dump_byte(block, section->showIfBitsOffset + delta + 1);

        if (low >= 0) {
            uint32_t word = (uint32_t)low | ((high > 0) ? ((uint32_t)high << 8) : 0);
            uint32_t bits = (word >> section->showIfBitsShift) & ((1U << section->showIfBitsWidth) - 1U);

            return (bits >= section->showIfBitsMin) && (bits <= section->showIfBitsMax);
        }
    }
    return true;
}

bool synth_section_selected(const tPanelSection * section, int32_t variant) {
    return section_selected_at(section, variant, section_follow_value(section));
}

void synth_set_active_page_variant(int32_t variant) {
    if (atomic_exchange(&gActiveVariant, variant) == variant) {
        return;
    }
    pthread_mutex_lock(&gProgCacheLock);

    if (gProgCacheLen > 0) {
        extract_prog_info(gProgCache, gProgCacheLen);
    }

    for (uint32_t b = 0; b < synth_panel_config()->dumpBlockCount; b++) {
        read_block_dials((int32_t)b);
    }

    pthread_mutex_unlock(&gProgCacheLock);
    synthlib_request_redraw();
}

// frontPanel.md notes §2
uint32_t synth_variant_dial_value(const tPanelDial * dial, const tPanelSection * section, int32_t variant) {
    tPanelDial copy = *dial;

    if (dial->dumpOffset >= 0) {
        pthread_mutex_lock(&gProgCacheLock);
        (void)read_dial_from_dump(&copy, dial->dumpOffset + section_dump_delta(section, variant), gProgCache, gProgCacheLen);
        pthread_mutex_unlock(&gProgCacheLock);
    }
    return get_panel_dial_value(&copy);
}

// notes §89
static _Atomic int32_t gReportedMode = -1;

int32_t synth_take_reported_mode(void) {
    return atomic_exchange(&gReportedMode, -1);
}

static bool synth_speaks_kronos_protocol(void) {
    tPanelConfig * cfg = synth_panel_config();

    return !cfg->moogStyleDump && !cfg->supportsKorgProgramDump && (cfg->stateRequestSysExLen == 0);   // notes §56
}

void synth_send_device_mode(uint32_t mode) {
    if (!synth_speaks_kronos_protocol()) {
        return;
    }
    uint8_t  msg[SHORT_MSG_MAX];
    uint32_t pos = build_header(msg, 0x4E); // Mode Change

    msg[pos++] = (uint8_t)(mode & 0x0F);
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    LOG_DEBUG("Sent Kronos Mode Change (mode=%u)\n", (unsigned)mode);
}

static void synth_request_kronos_mode(void) {
    uint8_t  msg[SHORT_MSG_MAX];
    uint32_t pos = build_header(msg, 0x12); // Mode Request

    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
}

// notes §71: a device answering a state request with CCs (the Minitaur) must not have that answer ask again
#define STATE_REPLY_CC_WINDOW_MS    (500.0)
static double gStateRequestSentMs = -1.0e9;

// notes §117: a combi, song or set list may be another one now
static void want_whole_blocks_again(void) {
    const tPanelConfig * cfg = synth_panel_config();

    for (uint32_t b = 0; b < cfg->dumpBlockCount; b++) {
        if (gBlockShown[b] && (cfg->dumpBlocks[b].selectFunc == 0)) {
            atomic_store(&gBlockWantedMs, monotonic_ms());
            atomic_fetch_or(&gBlocksWanted, 1u << b);
        }
    }
}

void synth_request_state_dump(void) {
    gStateRequestSentMs = monotonic_ms();
    tPanelConfig * cfg = synth_panel_config();

    if (cfg->libraryDump) {
        gSoundWanted = true;              // notes §119: once it is known which program is selected
        return;
    }

    if (cfg->partsDump && (cfg->stateRequestSysExLen > 0)) {
        uint8_t msg[sizeof(cfg->stateRequestSysEx)];
        int32_t bank = parts_current_bank();

        if (parts_request_not_needed(bank)) {
            return;
        }
        memcpy(msg, cfg->stateRequestSysEx, cfg->stateRequestSysExLen);

        if (cfg->stateRequestDeviceAt >= 0) {
            msg[cfg->stateRequestDeviceAt] = gDevice.id;
        }

        if ((cfg->stateRequestBankAt >= 0) && (bank < (int32_t)cfg->bankCount)) {
            msg[cfg->stateRequestBankAt] = (uint8_t)((cfg->banks[bank].lsb >= 0) ? cfg->banks[bank].lsb : cfg->banks[bank].msb);
        }
        midi_send(msg, cfg->stateRequestSysExLen);
        LOG_DEBUG("Sent the device state request (%u bytes, device byte %u)\n", (unsigned)cfg->stateRequestSysExLen, (unsigned)gDevice.id);
        return;
    }

    if (cfg->bitstreamDump) {
        if (cfg->stateRequestSysExLen > 0) {
            midi_send(cfg->stateRequestSysEx, cfg->stateRequestSysExLen);
            LOG_DEBUG("Sent the device state request (%u bytes)\n", (unsigned)cfg->stateRequestSysExLen);
        }
        return;
    }

    if (synth_speaks_kronos_protocol()) {
        // notes §56
        synth_request_kronos_mode();
        synth_request_kronos_current_object_dump(0x00); // Program
        want_whole_blocks_again();
        return;
    }

    if (cfg->stateRequestSysExLen > 0) {
        if (cfg->moogStyleDump && (cfg->stateRequestSysExLen > 3)) {
            // notes §57
            uint8_t msg[sizeof(cfg->stateRequestSysEx)];

            memcpy(msg, cfg->stateRequestSysEx, cfg->stateRequestSysExLen);
            moog_apply_device_id(msg);
            midi_send(msg, cfg->stateRequestSysExLen);
        } else {
            midi_send(cfg->stateRequestSysEx, cfg->stateRequestSysExLen);
        }
        LOG_DEBUG("Re-sent device state request (%u bytes)\n", (unsigned)cfg->stateRequestSysExLen);
    } else {
        synth_request_current_program();
    }
}

void synth_request_single_preset_dump(uint32_t presetNumber) {
    tPanelConfig * cfg       = synth_panel_config();

    if (!cfg->moogStyleDump) {
        LOG_ERROR("Single Preset Dump Request: not a Moog-style device\n");
        return;
    }

    if ((presetNumber < 1) || (presetNumber > 128) || (cfg->stateRequestSysExLen < 2)) {
        LOG_ERROR("Single Preset Dump Request: preset %u out of range\n", (unsigned)presetNumber);
        return;
    }
    // notes §58
    uint8_t        msg[sizeof(cfg->stateRequestSysEx) + 2];
    uint32_t       prefixLen = cfg->stateRequestSysExLen - 1; // everything up to (not including) the trailing F7

    memcpy(msg, cfg->stateRequestSysEx, prefixLen);
    moog_apply_device_id(msg);
    msg[prefixLen - 1] = 0x06;                        // mode byte: Single Preset Dump REQUEST
    msg[prefixLen]     = (uint8_t)(presetNumber - 1); // 0-based on the wire — see the header comment
    msg[prefixLen + 1] = MIDI_SYSEX_END;
    midi_send(msg, prefixLen + 2);
    LOG_DEBUG("Sent Single Preset Dump Request for preset %u\n", (unsigned)presetNumber);
}

void synth_request_all_presets_dump(void) {
    tPanelConfig * cfg       = synth_panel_config();

    if (!cfg->moogStyleDump) {
        LOG_ERROR("All Presets Dump Request: not a Moog-style device\n");
        return;
    }

    if (cfg->stateRequestSysExLen < 2) {
        LOG_ERROR("All Presets Dump Request: no stateRequestSysEx declared\n");
        return;
    }
    // notes §59
    uint8_t        msg[sizeof(cfg->stateRequestSysEx)];
    uint32_t       prefixLen = cfg->stateRequestSysExLen - 1; // everything up to (not including) the trailing F7

    memcpy(msg, cfg->stateRequestSysEx, prefixLen);
    moog_apply_device_id(msg);
    msg[prefixLen - 1] = 0x04; // mode byte: All Presets Dump REQUEST
    msg[prefixLen]     = MIDI_SYSEX_END;
    midi_send(msg, prefixLen + 1);
    LOG_DEBUG("Sent All Presets Dump Request\n");
}

// notes §60
static void synth_change_program(uint8_t program) {
    strncpy(gNameBeforeProgramChange, gDevice.progName, sizeof(gNameBeforeProgramChange) - 1);
    midi_send_program_change(gDevice.id, program);
    synth_note_program_change(program, false); // optimistic - types.h notes §2
    LOG_DEBUG("Preset navigation: sent Program Change %d\n", (int)program);
    // notes §61
    midi_arm_state_dump_debounce();
}

void synth_navigate_preset(int32_t delta) {
    if (!gDevice.connected) {
        LOG_ERROR("Preset navigation: no device connected\n");
        return;
    }

    if ((synth_panel_config()->bankCount == 0) && library_page_can_step()) {
        library_page_step(delta);         // notes §121
        return;
    }
    // notes §62
    int32_t next = gDevice.currentProgram + delta;

    if (!synth_panel_config()->moogStyleDump && (synth_panel_config()->bankCount > 0)) {
        int32_t last = ((int32_t)synth_panel_config()->bankCount * 128) - 1; // notes §99

        next = (next < 0) ? 0 : (next > last) ? last : next;
        synth_korg_select_program((uint8_t)(next / 128), (uint32_t)(next % 128) + 1);
        return;
    }

    if (next < 0) {
        next = 0;
    }

    if (next > 127) {
        next = 127;
    }
    synth_change_program((uint8_t)next);
}

void synth_load_patch_from_bank(uint8_t bank, uint32_t presetNumber) {
    if (!gDevice.connected) {
        LOG_ERROR("Load Patch: no device connected\n");
        return;
    }

    if ((presetNumber < 1) || (presetNumber > 128)) {
        LOG_ERROR("Load Patch: preset number %u out of range (1-128)\n", (unsigned)presetNumber);
        return;
    }

    // notes §63
    if (synth_panel_config()->moogStyleDump) {
        synth_change_program((uint8_t)(presetNumber - 1));
        return;
    }
    synth_korg_select_program(bank, presetNumber);
}

void synth_korg_select_program(uint8_t bank, uint32_t progNumber) {
    if (!gDevice.connected) {
        LOG_ERROR("Select Program: no device connected\n");
        return;
    }

    if (synth_panel_config()->moogStyleDump) {
        LOG_ERROR("Select Program: connected device isn't Korg-style\n");
        return;
    }

    if ((progNumber < 1) || (progNumber > 128)) {
        LOG_ERROR("Select Program: program number %u out of range (1-128)\n", (unsigned)progNumber);
        return;
    }
    // notes §64
    const tPanelConfig * cfg = synth_panel_config();

    if (bank < cfg->bankCount) {
        const tBankSelect * b   = &cfg->banks[bank];
        bool                off = (b->msb < 0) && (b->lsb < 0);
        int32_t             msb = off ? b->declaredMsb : b->msb; // notes §102
        int32_t             lsb = off ? b->declaredLsb : b->lsb;

        if (msb >= 0) {
            midi_send_cc(gDevice.id, 0, (uint8_t)msb);
        }

        if (lsb >= 0) {
            midi_send_cc(gDevice.id, 32, (uint8_t)lsb);
        }
    } else {
        midi_send_cc(gDevice.id, 0, 0);
        midi_send_cc(gDevice.id, 32, bank);
    }
    gCurrentBank   = bank;
    gBankSelectMsb = (bank < cfg->bankCount) ? cfg->banks[bank].msb : 0;    // what went out, read back by
    gBankSelectLsb = (bank < cfg->bankCount) ? cfg->banks[bank].lsb : bank; // synth_note_program_change()
    synth_change_program((uint8_t)(progNumber - 1));
}

// notes §100
void synth_request_bank_map(void) {
    const tPanelConfig * cfg = synth_panel_config();

    if (!gDevice.connected || (cfg->bankMapRequestLen == 0) || (cfg->bankMapRequestLen > 12)) {
        return;
    }
    uint8_t              msg[32];
    uint32_t             pos = build_header(msg, cfg->bankMapRequest[0]);

    for (uint32_t b = 1; b < cfg->bankMapRequestLen; b++) {
        msg[pos++] = cfg->bankMapRequest[b];
    }

    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    LOG_DEBUG("Sent bank map request\n");
}

// notes §106
#define DUMP_BLOCK_QUIET_MS      100.0
#define DUMP_BLOCK_TIMEOUT_MS    1000.0

static _Atomic int32_t gBlockRequestNext     = -1;    // the next block to ask for, -1 = none queued
static _Atomic bool    gBlockRequestAwaiting = false; // the last one asked for has not answered yet
static _Atomic double  gBlockRequestSentMs   = 0.0;
static _Atomic double  gLastSysexInMs        = 0.0;

static void send_dump_block_request(const tDumpBlock * block) {
    uint8_t  msg[32];
    uint32_t pos = build_header(msg, block->request[0]);

    for (uint32_t i = 1; i < block->requestLen; i++) {
        msg[pos++] = block->request[i];
    }

    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
}

// notes §103
void synth_request_dump_blocks(void) {
    atomic_store(&gBlockRequestAwaiting, false);
    atomic_store(&gBlockRequestNext, 0);
}

// notes §114

void synth_want_shown_blocks(void) {
    tPanelSection *      sections[PANEL_MAX_SECTIONS];
    uint32_t             count = synth_current_page_sections(sections, PANEL_MAX_SECTIONS);
    const tPanelConfig * cfg   = synth_panel_config();

    for (uint32_t s = 0; s < count; s++) {
        int32_t block = active_block(sections[s]);

        if ((block < 0) || !cfg->dumpBlocks[block].onShow) {
            continue;
        }

        for (uint32_t d = 0; d < sections[s]->dialCount; d++) {
            if (sections[s]->dials[d].sampleBank) {
                sample_names_want();
            }
        }

        if (!gBlockShown[block]) {
            gBlockShown[block] = true;
            atomic_fetch_or(&gBlocksWanted, 1u << block);
        }
    }
}

int32_t synth_block_object(const tPanelDial * dial) {
    const tPanelConfig * cfg = synth_panel_config();

    for (uint32_t b = 0; b < cfg->dumpBlockCount; b++) {
        if (  (cfg->dumpBlocks[b].selectFunc != 0)
           && ((strcmp(dial->id, cfg->dumpBlocks[b].selectBank) == 0) || (strcmp(dial->id, cfg->dumpBlocks[b].selectNumber) == 0))) {
            return atomic_load(&gBlockObject[b]) - 1;
        }
    }

    return 0;
}

static void select_block_object(int32_t b, tPanelDial * bankDial, tPanelDial * numberDial) {
    const tDumpBlock * block  = &synth_panel_config()->dumpBlocks[b];
    uint32_t           bank   = get_panel_dial_value(bankDial);
    uint32_t           object = 0;
    uint8_t            msg[SHORT_MSG_MAX];

    if (bank >= block->selectBankCount) {
        return;
    }

    for (uint32_t i = 0; i < bank; i++) {
        object += block->selectSizes[i];
    }

    numberDial->max   = block->selectSizes[bank];
    numberDial->value = (numberDial->value < numberDial->max) ? numberDial->value : numberDial->max - 1;
    object           += numberDial->value;

    if (atomic_exchange(&gBlockObject[b], (int32_t)object + 1) == (int32_t)object + 1) {
        return;
    }
    uint32_t           pos    = build_header(msg, (uint8_t)block->selectFunc);

    msg[pos++]        = (uint8_t)block->selectSub;
    msg[pos++]        = (uint8_t)((object >> 7) & 0x7F);
    msg[pos++]        = (uint8_t)(object & 0x7F);
    msg[pos++]        = MIDI_SYSEX_END;
    midi_send(msg, pos);
    atomic_store(&gBlockWantedMs, monotonic_ms());
    atomic_fetch_or(&gBlocksWanted, 1u << b);
}

// The instrument picked another object itself.
static bool handle_block_select(const uint8_t * data, uint32_t length, uint8_t funcId) {
    tPanelConfig * cfg  = synth_panel_config();
    uint32_t       base = 4 + cfg->manufacturerIdLen;

    if (length < base + 4) {
        return false;
    }

    for (uint32_t b = 0; b < cfg->dumpBlockCount; b++) {
        const tDumpBlock * block  = &cfg->dumpBlocks[b];
        tPanelDial *       bank   = find_panel_dial_anywhere(cfg, block->selectBank);
        tPanelDial *       number = find_panel_dial_anywhere(cfg, block->selectNumber);
        uint32_t           object = ((uint32_t)(data[base + 1] & 0x7F) << 7) | (data[base + 2] & 0x7F);

        if ((block->selectFunc != funcId) || (block->selectSub != data[base]) || !bank || !number) {
            continue;
        }
        atomic_store(&gBlockObject[b], (int32_t)object + 1);

        for (uint32_t i = 0; i < block->selectBankCount; i++) {
            if (object < block->selectSizes[i]) {
                bank->value   = i;
                number->value = object;
                number->max   = block->selectSizes[i];
                break;
            }
            object -= block->selectSizes[i];
        }

        if (gBlockShown[b]) {
            atomic_store(&gBlockWantedMs, monotonic_ms());
            atomic_fetch_or(&gBlocksWanted, 1u << b);
        }
        return true;
    }

    return false;
}

// notes §115
static bool flush_sample_name_request(double now) {
    static double sentMs = 0.0;
    uint8_t       id[SAMPLE_BANK_ID];
    uint32_t      kind;
    uint8_t       msg[64];

    if (((now - sentMs) < DUMP_BLOCK_QUIET_MS) || !sample_names_next_request(&kind, id)) {
        return false;
    }
    uint32_t      pos    = build_header(msg, 0x30);

    msg[pos++] = (uint8_t)kind;
    pos       += encode_8to7(id, sizeof(id), msg + pos);
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    sentMs     = now;
    return true;
}

static void handle_sample_names(const uint8_t * data, uint32_t length) {
    static uint8_t decoded[448 * 1024];
    uint8_t        id[SAMPLE_BANK_ID + 8];
    uint32_t       base = 4 + synth_panel_config()->manufacturerIdLen; // kind, 19 bytes of bank id, 4 of size, data

    if (length < base + 25) {
        return;
    }
    (void)decode_7to8(data + base + 1, 19, id, sizeof(id));
    uint32_t       len  = decode_7to8(data + base + 24, length - base - 25, decoded, sizeof(decoded));

    if (sample_names_reply(decoded, len, data[base], id)) {
        pthread_mutex_lock(&gProgCacheLock);

        for (uint32_t b = 0; b < synth_panel_config()->dumpBlockCount; b++) {
            read_block_dials((int32_t)b);
        }

        pthread_mutex_unlock(&gProgCacheLock);
    }
}

const char * synth_sample_name(const tPanelDial * dial) {
    const tPanelSection * section = panel_section_of_dial(synth_panel_config(), dial);
    uint8_t               id[SAMPLE_BANK_ID];

    if (!section) {
        return NULL;
    }
    int32_t               at      = dial->sampleBankOffset + section_dump_delta(section, section_active_variant(section));

    for (uint32_t i = 0; i < sizeof(id); i++) {
        int32_t byte = synth_dump_byte(active_block(section), at + (int32_t)i);

        if (byte < 0) {
            return NULL;
        }
        id[i] = (uint8_t)byte;
    }

    return sample_name(dial->sampleKind, id, get_panel_dial_value(dial));
}

// notes §106
void synth_flush_pending_block_requests(void) {
    const tPanelConfig * cfg  = synth_panel_config();
    int32_t              next = atomic_load(&gBlockRequestNext);
    double               now  = monotonic_ms();

    if (!gDevice.connected) {
        return;
    }

    if (next < 0) {
        uint32_t wanted = atomic_load(&gBlocksWanted);

        if (gStartupProbePending || ((now - atomic_load(&gLastSysexInMs)) < DUMP_BLOCK_QUIET_MS) || ((now - atomic_load(&gBlockWantedMs)) < DUMP_BLOCK_QUIET_MS)) {
            return;
        }

        if (atomic_exchange(&gProgramWanted, false)) {
            atomic_store(&gBlockWantedMs, now);
            synth_request_kronos_current_object_dump(0x00);
            return;
        }

        for (uint32_t b = 0; b < cfg->dumpBlockCount; b++) {
            if (wanted & (1u << b)) {
                atomic_fetch_and(&gBlocksWanted, ~(1u << b));
                atomic_store(&gBlockWantedMs, now);
                send_dump_block_request(&cfg->dumpBlocks[b]);
                return;
            }
        }

        (void)flush_sample_name_request(now);
        return;
    }

    if (atomic_load(&gBlockRequestAwaiting)) {
        if ((now - atomic_load(&gBlockRequestSentMs)) < DUMP_BLOCK_TIMEOUT_MS) {
            return;
        }
        LOG_DEBUG("Dump block %s: no reply\n", cfg->dumpBlocks[next - 1].name);
        atomic_store(&gBlockRequestAwaiting, false);
    }

    if (gStartupProbePending || ((now - atomic_load(&gLastSysexInMs)) < DUMP_BLOCK_QUIET_MS)) {
        return;
    }

    while (  ((uint32_t)next < cfg->dumpBlockCount)
          && (  (cfg->dumpBlocks[next].requestLen == 0) || (cfg->dumpBlocks[next].requestLen > 12)
             || (cfg->dumpBlocks[next].onShow && !gBlockShown[next]))) {
        next++;
    }

    if ((uint32_t)next >= cfg->dumpBlockCount) {
        atomic_store(&gBlockRequestNext, -1);
        return;
    }
    send_dump_block_request(&cfg->dumpBlocks[next]);
    atomic_store(&gBlockRequestSentMs, now);
    atomic_store(&gBlockRequestAwaiting, true);
    atomic_store(&gBlockRequestNext, next + 1);
}

static void read_sample_bank_dial(tPanelDial * dial, const uint8_t * cache, uint32_t len, int32_t at) {
    int32_t choice = ((at >= 0) && ((uint32_t)at + SAMPLE_BANK_ID <= len)) ? sample_bank_choice(cache + at) : -1;

    dial->nameCount  = sample_bank_names(&dial->names);
    dial->max        = dial->nameCount;
    dial->value      = (choice >= 0) ? (uint32_t)choice : UINT32_MAX;
    dial->valueKnown = (choice >= 0);
}

static void store_block_bytes(int32_t block, int32_t at, const uint8_t * bytes, uint32_t count) {
    uint32_t  len;

    pthread_mutex_lock(&gProgCacheLock);
    uint8_t * cache = dump_cache(block, &len);

    if ((at >= 0) && ((uint32_t)at + count <= len)) {
        memcpy(cache + at, bytes, count);
    }
    pthread_mutex_unlock(&gProgCacheLock);
}

// panelConfig.h notes §73
static void read_section_name(tPanelSection * section, const uint8_t * cache, uint32_t len, int32_t delta) {
    char     name[PANEL_LABEL_LEN] = {0};
    uint32_t n                     = 0;

    if ((section->titleNameOffset < 0) || ((uint32_t)(section->titleNameOffset + delta) + section->titleNameLen > len)) {
        return;
    }

    if (section->titleBase[0] == '\0') {
        memcpy(section->titleBase, section->title, sizeof(section->titleBase));
    }

    for ( ; (n < section->titleNameLen) && (n < sizeof(name) - 1); n++) {
        uint8_t c = cache[(uint32_t)(section->titleNameOffset + delta) + n];

        if (c == 0) {
            break;
        }
        name[n] = (char)(((c >= 0x20) && (c < 0x7F)) ? c : '?');
    }

    while ((n > 0) && (name[n - 1] == ' ')) {
        name[--n] = '\0';
    }
    snprintf(section->title, sizeof(section->title), "%.31s%s%.30s", section->titleBase, (section->titleBase[0] != '\0') ? ": " : "", name);
}

// Sets the dials of every section reading dump block `block` from its cache, at the showing variant's
// offsets. Call with gProgCacheLock held.
static uint32_t read_block_dials(int32_t block) {
    tPanelConfig * cfg     = synth_panel_config();
    uint32_t       updated = 0;
    uint32_t       len;
    uint8_t *      cache   = dump_cache(block, &len);

    for (uint32_t s = 0; (len > 0) && (s < cfg->sectionCount); s++) {
        tPanelSection * section = &cfg->sections[s];

        if (active_block(section) != block) {
            continue;
        }
        int32_t         delta   = section_dump_delta(section, section_active_variant(section));

        read_section_name(section, cache, len, delta);

        for (uint32_t d = 0; d < section->dialCount; d++) {
            tPanelDial * dial = &section->dials[d];

            if (dial->sampleBank) {
                read_sample_bank_dial(dial, cache, len, dial->sampleBankOffset + delta);
                continue;
            }
            updated += read_dial_from_dump(dial, (dial->dumpOffset >= 0) ? dial->dumpOffset + delta : -1, cache, len) ? 1 : 0;
        }
    }

    panel_dials_follow_ranges(cfg);
    return updated;
}

// The reply to a dump block's request: its sections' dials. True if it was one.
static bool handle_dump_block_reply(const uint8_t * data, uint32_t length, uint8_t funcId) {
    tPanelConfig * cfg     = synth_panel_config();
    uint32_t       skip    = 5 + cfg->manufacturerIdLen; // header + func + sub
    uint32_t       more;
    bool           matched = false;

    for (uint32_t b = 0; (b < cfg->dumpBlockCount) && (length > skip + 1); b++) {
        if ((cfg->dumpBlocks[b].replyFunc != funcId) || ((int32_t)data[skip - 1] != cfg->dumpBlocks[b].replySub)) {
            continue;
        }
        static uint8_t decoded[sizeof(gBlockCache[0])];

        more              = (cfg->dumpBlocks[b].replySkip < length - skip - 1) ? cfg->dumpBlocks[b].replySkip : 0;
        uint32_t       decodedLen = decode_7to8(data + skip + more, length - skip - more - 1, decoded, sizeof(decoded));

        if (decodedLen > sizeof(gBlockCache[b])) {
            decodedLen = sizeof(gBlockCache[b]);
        }
        pthread_mutex_lock(&gProgCacheLock);
        memcpy(gBlockCache[b], decoded, decodedLen);
        gBlockCacheLen[b] = decodedLen;
        uint32_t       updated    = read_block_dials((int32_t)b);

        pthread_mutex_unlock(&gProgCacheLock);

        if (atomic_load(&gBlockRequestNext) == (int32_t)b + 1) {
            atomic_store(&gBlockRequestAwaiting, false);
        }
        LOG_DEBUG("Dump block %s: %u dial(s) updated\n", cfg->dumpBlocks[b].name, (unsigned)updated);
        matched           = true;
    }

    return matched;
}

static void handle_bank_map_reply(const uint8_t * data, uint32_t length) {
    tPanelConfig * cfg        = synth_panel_config();
    uint32_t       skip       = 5 + cfg->manufacturerIdLen; // header + func + sub

    if ((length < skip + 2) || ((int32_t)data[skip - 1] != cfg->bankMapReplySub)) {
        return;
    }
    static uint8_t decoded[1024];
    uint32_t       decodedLen = decode_7to8(data + skip, length - skip - 1, decoded, sizeof(decoded));

    for (uint32_t b = 0; b < cfg->bankCount; b++) {
        tBankSelect * bank = &cfg->banks[b];

        if ((bank->msbDumpOffset >= 0) && ((uint32_t)bank->msbDumpOffset < decodedLen)) {
            bank->msb = (int8_t)decoded[bank->msbDumpOffset]; // -1 = Off: not sent
        }

        if ((bank->lsbDumpOffset >= 0) && ((uint32_t)bank->lsbDumpOffset < decodedLen)) {
            bank->lsb = (int8_t)decoded[bank->lsbDumpOffset];
        }
        LOG_DEBUG("Bank %s: Bank Select %d / %d\n", bank->name, (int)bank->msb, (int)bank->lsb);
    }

    if ((cfg->pcTransmitOffset >= 0) && ((uint32_t)cfg->pcTransmitOffset < decodedLen)) {
        gDevice.programChangeTransmitOff = (((decoded[cfg->pcTransmitOffset] >> cfg->pcTransmitShift) & cfg->pcTransmitMask) == 0);
        LOG_DEBUG("Program Change Transmit %s on the device\n", gDevice.programChangeTransmitOff ? "OFF" : "on");
    }
}

void synth_request_korg_program_dump(uint8_t bank, uint32_t progNumber) {
    if (!gDevice.connected) {
        LOG_ERROR("Request Program Dump: no device connected\n");
        return;
    }

    if (synth_panel_config()->moogStyleDump) {
        LOG_ERROR("Request Program Dump: connected device isn't Korg-style\n");
        return;
    }

    if (!synth_panel_config()->supportsKorgProgramDump) {
        LOG_ERROR("Request Program Dump: connected device doesn't speak this specific (Z1-shaped) dump protocol\n");
        return;
    }

    if ((progNumber < 1) || (progNumber > 128)) {
        LOG_ERROR("Request Program Dump: program number %u out of range (1-128)\n", (unsigned)progNumber);
        return;
    }
    // F0 <mfrId> 3g 46 1C ub pp 00 F7 — ub: Unit(00:Prog)/Bank(0:A,1:B) in
    // the low bit, pp: 0-based program number, per the Z1 MIDI
    // Implementation doc's own PROGRAM DATA DUMP REQUEST table.
    uint8_t  msg[16];
    uint32_t pos = build_header(msg, SYNTH_FUNC_PROG_DUMP_REQ);

    msg[pos++] = (uint8_t)(bank & 0x01); // Unit=00 (Prog) in bits 4-5, Bank in bit 0 — Unit=00 is already all-zero bits, so this reduces to just the bank bit
    msg[pos++] = (uint8_t)(progNumber - 1);
    msg[pos++] = 0x00;
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    LOG_DEBUG("Sent Program Data Dump Request (bank=%c, program=%u)\n", bank ? 'B' : 'A', (unsigned)progNumber);
}

void synth_send_korg_program_write_request(uint8_t bank, uint32_t progNumber) {
    if (!gDevice.connected) {
        LOG_ERROR("Program Write Request: no device connected\n");
        return;
    }

    if (synth_panel_config()->moogStyleDump) {
        LOG_ERROR("Program Write Request: connected device isn't Korg-style\n");
        return;
    }

    if (!synth_panel_config()->supportsKorgProgramDump) {
        LOG_ERROR("Program Write Request: connected device doesn't speak this specific (Z1-shaped) dump protocol\n");
        return;
    }

    if ((progNumber < 1) || (progNumber > 128)) {
        LOG_ERROR("Program Write Request: program number %u out of range (1-128)\n", (unsigned)progNumber);
        return;
    }
    // notes §65
    uint8_t  msg[16];
    uint32_t pos = build_header(msg, SYNTH_FUNC_PROG_WRITE_REQ);

    msg[pos++] = (uint8_t)(bank & 0x01);
    msg[pos++] = (uint8_t)(progNumber - 1);
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    LOG_DEBUG("Sent Program Write Request (bank=%c, program=%u)\n", bank ? 'B' : 'A', (unsigned)progNumber);
}

void synth_send_parameter_change(uint8_t group, uint16_t paramId, uint16_t value) {
    // F0 42 3g 46 41 0mm pp pp vv vv F7
    uint8_t  msg[SHORT_MSG_MAX];

    LOG_DEBUG("Parameter Change out: group=%u param=%u value=%u\n", (unsigned)group, (unsigned)paramId, (unsigned)value);
    uint32_t pos = build_header(msg, SYNTH_FUNC_PARAMETER_CHANGE);

    msg[pos++] = (uint8_t)(group & 0x0F);
    msg[pos++] = (uint8_t)(paramId & 0x7F);
    msg[pos++] = (uint8_t)((paramId >> 7) & 0x7F);
    msg[pos++] = (uint8_t)(value & 0x7F);
    msg[pos++] = (uint8_t)((value >> 7) & 0x7F);
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
}

// notes §66
void synth_send_korg_current_program_dump(const uint8_t * rawPayload, uint32_t rawPayloadLen) {
    static uint8_t msg[2048];
    uint32_t       pos = build_header(msg, SYNTH_FUNC_CURR_PROG_DUMP);

    msg[pos++] = 0x01; // fixed sub-byte func 0x40's own wire format always carries — see handle_curr_prog_dump()'s own comment above

    if (rawPayloadLen > sizeof(msg) - pos - 1) {
        LOG_ERROR("Current Program Data Dump payload too large (%u bytes) — not sending\n", (unsigned)rawPayloadLen);
        return;
    }
    memcpy(msg + pos, rawPayload, rawPayloadLen);
    pos       += rawPayloadLen;
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    LOG_DEBUG("Sent Current Program Data Dump (func 0x40), %u byte payload — loads live edit buffer only\n", (unsigned)rawPayloadLen);
}

// notes §67
void synth_send_korg_program_data_dump(uint8_t bank, uint32_t progNumber, const uint8_t * rawPayload, uint32_t rawPayloadLen) {
    static uint8_t msg[2048];
    uint32_t       pos = build_header(msg, SYNTH_FUNC_PROG_DUMP);

    msg[pos++] = (uint8_t)(bank ? 0x01 : 0x00);      // Unit=00 (Prog) | Bank(0:A/1:B)
    msg[pos++] = (uint8_t)((progNumber - 1) & 0x7F); // 0-based on the wire, same convention synth_request_korg_program_dump() already uses
    msg[pos++] = 0x00;                               // fixed sub-byte func 0x4C's own wire format always carries

    if (rawPayloadLen > sizeof(msg) - pos - 1) {
        LOG_ERROR("Program Data Dump payload too large (%u bytes) — not sending\n", (unsigned)rawPayloadLen);
        return;
    }
    memcpy(msg + pos, rawPayload, rawPayloadLen);
    pos       += rawPayloadLen;
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);
    LOG_DEBUG("Sent Program Data Dump (func 0x4C), bank=%c program=%u, %u byte payload — writes a stored slot directly\n",
              bank ? 'B' : 'A', (unsigned)progNumber, (unsigned)rawPayloadLen);
}

// notes §68
#define CC_DEBOUNCE_MS    150.0

static double monotonic_ms(void) {
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return ((double)now.tv_sec * 1000.0) + ((double)now.tv_nsec / 1e6);
}

bool synth_handle_cc(uint8_t cc, uint8_t value) {
    if (synth_panel_config()->libraryDump && handle_nrpn_cc(cc, value)) {
        return true;
    }
    tPanelDial * dial = find_panel_dial_by_cc(synth_panel_config(), cc);

    if (!dial) {
        return synth_panel_config()->partsDump && handle_part_cc(cc, value);
    }
    dial->valueKnown = dial->valueKnown || (dial->ccLsbNumber == 0) || (cc != dial->ccNumber);

    if (dial->ccShare && (dial->ccLsbNumber == 0) && (dial->max > 0)) {
        dial->value = (((uint32_t)value * dial->max) / 128) + (uint32_t)dial->storageOffset; // notes §108
    } else if (dial->ccLsbNumber == 0) {
        // notes §69
        if ((dial->nativeMax != 0) && (dial->display == dialDisplayNames)) {
            dial->hasPendingCc    = true;
            dial->pendingRawValue = value;
            dial->pendingSinceMs  = monotonic_ms();
        } else {
            apply_dial_wire_value(dial, value, dial->nativeMax);
        }
    } else if (cc == dial->ccNumber) {
        // notes §70
        dial->ccMsbLatched = value;
    } else {
        dial->ccLsbLatched = value;
        dial->value        = ((uint32_t)dial->ccMsbLatched << 7) | dial->ccLsbLatched;
    }

    if (synth_panel_config()->partsDump && write_dial_to_parts(dial, dial->value)) {
        return true;   // notes §111: the copy is right, no need to ask
    }

    // notes §71
    if ((monotonic_ms() - gStateRequestSentMs) >= STATE_REPLY_CC_WINDOW_MS) {
        midi_arm_state_dump_debounce();
    }
    return true;
}

// notes §72
void synth_flush_pending_cc(void) {
    tPanelConfig * cfg = synth_panel_config();
    double         now = monotonic_ms();

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        tPanelSection * section = &cfg->sections[s];

        for (uint32_t d = 0; d < section->dialCount; d++) {
            tPanelDial * dial = &section->dials[d];

            if (dial->hasPendingCc && ((now - dial->pendingSinceMs) >= CC_DEBOUNCE_MS)) {
                dial->hasPendingCc = false;
                apply_dial_wire_value(dial, dial->pendingRawValue, dial->nativeMax);
                synthlib_request_redraw();
            }
        }
    }
}

// notes §73
void synth_flush_pending_dump_sends(void) {
    tPanelConfig * cfg = synth_panel_config();
    double         now = monotonic_ms();

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        tPanelSection * section = &cfg->sections[s];

        for (uint32_t d = 0; d < section->dialCount; d++) {
            tPanelDial * dial = &section->dials[d];

            if (dial->hasPendingDumpSend && ((now - dial->pendingDumpSinceMs) >= CC_DEBOUNCE_MS)) {
                dial->hasPendingDumpSend        = false;
                dial->dumpSendAwaitingFreshData = true;

                if (!gAwaitingFreshDumpForPatch) {
                    gAwaitingFreshDumpForPatch = true;
                    synth_request_state_dump();
                }
            }
        }
    }
}

// notes §74
// Which step of the dial its section follows makes `dial` the one at `at`; -1 = none
static int32_t dial_step_at(const tPanelDial * dial, const tPanelSection * section, uint32_t typ, tKronosAddress at) {
    int32_t moved[4] = {(int32_t)(typ - dial->kronosTyp), (int32_t)(at.soc - dial->kronosSoc), (int32_t)(at.sub - dial->kronosSub), (int32_t)(at.idx - dial->kronosIdx)};
    int32_t step     = 0;

    if (!dial->hasKronosParam || (dial->kronosPid != at.pid)) {
        return -1;
    }

    for (uint32_t i = 0; i < 4; i++) {
        if (section->followed && (section->followPart == "tcsi"[i])) {
            step = moved[i];
        } else if ((moved[i] != 0) && ((i != 2) || (dial->subFrom == 0))) {
            return -1;
        }
    }

    return (step < (section->followed ? (int32_t)section->followed->max : 1)) ? step : -1;
}

// notes §91, §116
static void kronos_parameter_heard(tKronosAddress at, int32_t value) {
    tPanelConfig * cfg   = synth_panel_config();
    uint32_t       found = 0;

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        tPanelSection * section = &cfg->sections[s];

        if (section_message(section) != at.func) {
            continue;
        }

        for (int32_t v = -1; v < (int32_t)cfg->pageVariantCount; v++) {
            const tPageVariant * page  = section_variant(section, v);
            uint32_t             typ   = at.typ - (uint32_t)(page ? page->typDelta : 0);
            int32_t              block = synth_section_block(section, v);

            if (((v >= 0) && !page) || ((block >= 0) && (cfg->dumpBlocks[block].editFunc != 0))) {
                continue;
            }

            for (uint32_t d = 0; d < section->dialCount; d++) {
                tPanelDial * dial  = &section->dials[d];
                int32_t      step  = dial_step_at(dial, section, typ, at);

                if ((step < 0) || !section_selected_at(section, v, step)) {
                    continue;
                }
                found++;

                if ((dial->packCount > 0) || (dial->wireCount > 0)) {
                    atomic_store(&gBlockWantedMs, monotonic_ms());
                    atomic_fetch_or(&gBlocksWanted, (block >= 0) ? 1u << block : 0u);
                    continue;
                }
                int32_t      whole = value + ((dial->subFrom > 0) ? (int32_t)(at.sub << dial->subFrom) : 0);

                cache_store_dial_value_at(dial, section, v, step, whole);

                if ((v == section_active_variant(section)) && (step == section_follow_value(section))) {
                    apply_dial_wire_value(dial, (uint32_t)whole, dial->nativeMax);
                }

                if (dial->reread) {    // the instrument set others with it
                    want_dump_again(block);
                }
            }
        }
    }

    if (found > 0) {
        panel_dials_follow_ranges(cfg);
        synthlib_request_redraw();
    }
    LOG_DEBUG("Kronos Parameter Change: TYP=%u SOC=%u SUB=%u PID=%u IDX=%u value=%d, %u dial(s)\n",
              (unsigned)at.typ, (unsigned)at.soc, (unsigned)at.sub, (unsigned)at.pid, (unsigned)at.idx, (int)value, (unsigned)found);
}

static void handle_kronos_parameter_change(const uint8_t * data, uint32_t length, uint8_t funcId) {
    uint32_t base = 4 + synth_panel_config()->manufacturerIdLen;

    if (length < base + 8 + 1) { // 5 addressing bytes + 3 value bytes + trailing F7
        LOG_DEBUG("Kronos Parameter Change too short (len=%u)\n", (unsigned)length);
        return;
    }
    uint32_t typ  = data[base] & 0x7F;
    uint32_t soc  = data[base + 1] & 0x7F;
    uint32_t sub  = data[base + 2] & 0x7F;
    uint32_t pid  = data[base + 3] & 0x7F;

    if (pid == KRONOS_LONG_PID) {
        if (length < base + 10 + 1) {
            return;
        }
        pid   = ((uint32_t)(data[base + 4] & 0x7F) << 7) | (data[base + 5] & 0x7F);
        base += 2;
    }
    uint32_t idx  = data[base + 4] & 0x7F;
    uint32_t v21  = ((uint32_t)(data[base + 5] & 0x7F) << 14)
                    | ((uint32_t)(data[base + 6] & 0x7F) << 7)
                    | (uint32_t)(data[base + 7] & 0x7F);

    if (v21 & 0x100000) {
        v21 |= 0xFFE00000; // sign-extend 21-bit two's complement
    }
    kronos_parameter_heard((tKronosAddress){typ, soc, sub, pid, idx, funcId}, (int32_t)v21);
}

// notes §113: an edit made at the instrument to an object other than the program
static bool handle_block_edit(const uint8_t * data, uint32_t length, uint8_t funcId) {
    tPanelConfig * cfg = synth_panel_config();
    uint32_t       at  = 4 + cfg->manufacturerIdLen;

    for (uint32_t b = 0; b < cfg->dumpBlockCount; b++) {
        const tDumpBlock * block  = &cfg->dumpBlocks[b];
        uint32_t           typ    = 0;
        uint32_t           sub    = 0;
        uint32_t           pid    = 0;
        uint32_t           fields = (uint32_t)strlen(block->editOrder);
        bool               binary = (funcId == block->editFunc + 1);

        if ((block->editFunc == 0) || (!binary && (funcId != block->editFunc)) || (length < at + fields + 4)) {
            continue;
        }

        for (uint32_t i = 0; i < fields; i++) {
            uint32_t v = data[at + i] & 0x7F;

            if (block->editOrder[i] == 't') {
                typ = v;
            } else if (block->editOrder[i] == 's') {
                sub = v;
            } else {
                pid = v;
            }
        }

        const uint8_t *    value  = data + at + fields;
        uint32_t           v21    = ((uint32_t)(value[0] & 0x7F) << 14) | ((uint32_t)(value[1] & 0x7F) << 7) | (value[2] & 0x7F);

        v21 = (v21 & 0x100000) ? (v21 | 0xFFE00000) : v21;

        for (uint32_t s = 0; s < cfg->sectionCount; s++) {
            tPanelSection * section = &cfg->sections[s];

            for (uint32_t d = 0; (section->dumpBlock == (int32_t)b) && (d < section->dialCount); d++) {
                tPanelDial * dial  = &section->dials[d];
                int32_t      moved = (section->followDial[0] != '\0') ? (int32_t)typ - (int32_t)dial->kronosTyp : 0;

                if (  !dial->hasKronosParam || (dial->kronosSub != sub) || (dial->kronosPid != pid) || (dial->sampleBank != binary)
                   || ((section->followDial[0] == '\0') && (dial->kronosTyp != typ))) {
                    continue;
                }

                if (binary) {
                    uint8_t id[SAMPLE_BANK_ID + 8];

                    if ((length >= at + fields + 21) && (decode_7to8(value + 1, 19, id, sizeof(id)) >= SAMPLE_BANK_ID)) {
                        store_block_bytes((int32_t)b, dial->sampleBankOffset + (moved * section->followStride), id, SAMPLE_BANK_ID);
                    }
                } else {
                    tPanelDial moveable = *dial;

                    moveable.dumpOffset += (moved - section_follow_value(section)) * section->followStride;
                    cache_store_dial_value(&moveable, section, -1, (int32_t)v21);
                }
            }
        }

        pthread_mutex_lock(&gProgCacheLock);
        read_block_dials((int32_t)b);
        pthread_mutex_unlock(&gProgCacheLock);
        return true;
    }

    return false;
}

static void handle_kronos_message(const uint8_t * data, uint32_t length, uint8_t funcId) {
    if (object_store_hear(data, length, funcId)) {
        return;
    }

    if (funcId == 0x31) {
        handle_sample_names(data, length);
        return;
    }

    if (handle_block_select(data, length, funcId) || handle_block_edit(data, length, funcId) || handle_dump_block_reply(data, length, funcId)) {
        return;
    }

    if ((funcId == KRONOS_PARAMETER) || (funcId == KRONOS_KARMA_PARAMETER) || (funcId == KRONOS_DRUM_TRACK_PARAMETER)) {
        handle_kronos_parameter_change(data, length, funcId);
        return;
    }

    if ((funcId == 0x42) || (funcId == 0x4E)) { // Mode Data (our request) / Mode Change (front panel)
        uint32_t modeAt = 4 + synth_panel_config()->manufacturerIdLen;

        if (length > modeAt + 1) {
            atomic_store(&gReportedMode, (int32_t)(data[modeAt] & 0x0F));
            LOG_DEBUG("Kronos mode %u\n", (unsigned)(data[modeAt] & 0x0F));

            if (funcId == 0x4E) {
                midi_arm_state_dump_debounce(); // the edit object changed with the mode
            }
        }
        return;
    }

    if (funcId != 0x75) {
        LOG_DEBUG("Kronos SysEx unhandled func 0x%02X (len=%u)\n", (unsigned)funcId, (unsigned)length);
        return;
    }
    // notes §75
    uint32_t        headerLen  = 4 + synth_panel_config()->manufacturerIdLen;

    if (length < headerLen + 2 + 1) { // +2 (obj, version) +1 (trailing F7)
        LOG_DEBUG("Kronos Current Object Dump too short (len=%u)\n", (unsigned)length);
        return;
    }
    uint8_t         obj        = data[headerLen];
    uint8_t         version    = data[headerLen + 1];

    if (obj != 0x00) {
        LOG_DEBUG("Kronos Current Object Dump: obj=0x%02X (not Program), ignoring for now\n", (unsigned)obj);
        return;
    }
    const uint8_t * payload    = data + headerLen + 2;
    uint32_t        payloadLen = length - (headerLen + 2) - 1; // exclude trailing F7
    static uint8_t  decoded[8192];
    uint32_t        decodedLen = decode_7to8(payload, payloadLen, decoded, sizeof(decoded));

    if (decodedLen < 24) {
        LOG_DEBUG("Kronos Program dump too short after decode (decodedLen=%u)\n", (unsigned)decodedLen);
        return;
    }
    // notes §76
    pthread_mutex_lock(&gProgCacheLock);
    memcpy(gProgCache, decoded, decodedLen);
    gProgCacheLen = decodedLen;
    panel_lists_follow_dump(synth_panel_config(), gProgCache, gProgCacheLen);
    extract_prog_info(gProgCache, gProgCacheLen);
    panel_dials_follow_ranges(synth_panel_config());
    pthread_mutex_unlock(&gProgCacheLock);
    LOG_DEBUG("Kronos Current Object Dump decoded: version=%u decodedLen=%u\n", (unsigned)version, (unsigned)decodedLen);
}

void synth_handle_message(const uint8_t * data, uint32_t length) {
    atomic_store(&gLastSysexInMs, monotonic_ms()); // notes §106

    if (library_page_hear(data, length)) {
        synthlib_request_redraw();
        return;
    }

    if (synth_panel_config()->libraryDump) {
        if (sound_reader_hear(&gSoundRead, data, length)) {
            synthlib_request_redraw();
        }
        return;
    }

    if (synth_panel_config()->partsDump) {
        if (!handle_part_edit(data, length)) {
            handle_parts_dump(data, length);
        }
        synthlib_request_redraw();
        return;
    }

    if (synth_panel_config()->bitstreamDump) {
        handle_bitstream_dump(data, length);
        synthlib_request_redraw();
        return;
    }

    if (synth_panel_config()->moogStyleDump) {
        // notes §77
        if (!is_moog_sysex(data, length)) {
            LOG_DEBUG("Ignoring non-target SysEx (len=%u)\n", (unsigned)length);
            return;
        }
        moog_learn_device_id(data);
        uint8_t mode = data[4];

        if (mode == 0x02) {
            handle_moog_panel_dump(data, length);
        } else if (mode == 0x03) {
            handle_moog_single_preset_dump(data, length);
        } else if (mode == 0x01) {
            handle_moog_all_presets_dump(data, length);
        } else {
            LOG_DEBUG("Moog SysEx unhandled mode 0x%02X\n", (unsigned)mode);
        }
        synthlib_request_redraw();
        return;
    }

    if (!is_synth_sysex(data, length)) {
        LOG_DEBUG("Ignoring non-target SysEx (len=%u)\n", (unsigned)length);
        return;
    }
    uint8_t funcId = data[3 + synth_panel_config()->manufacturerIdLen];

    if (!synth_panel_config()->supportsKorgProgramDump) {
        handle_kronos_message(data, length, funcId);
        synthlib_request_redraw();
        return;
    }
    LOG_DEBUG("Synth SysEx func=0x%02X len=%u\n", (unsigned)funcId, (unsigned)length);

    switch (funcId) {
        case SYNTH_FUNC_CURR_PROG_DUMP:
            handle_curr_prog_dump(data, length);
            break;
        case SYNTH_FUNC_PROG_DUMP:
            handle_prog_dump(data, length);
            break;
        case SYNTH_FUNC_PARAMETER_CHANGE:
            handle_parameter_change(data, length);
            break;
        case SYNTH_FUNC_DATA_LOAD_COMPLETED:
            LOG_DEBUG("Data load completed\n");
            break;
        case SYNTH_FUNC_DATA_LOAD_ERROR:
            LOG_ERROR("Data load error\n");
            break;
        case SYNTH_FUNC_WRITE_COMPLETED:
            LOG_DEBUG("Write completed\n");
            synth_backup_korg_write_reply(true);
            break;
        case SYNTH_FUNC_WRITE_ERROR:
            LOG_ERROR("Write error\n");
            synth_backup_korg_write_reply(false);
            break;
        case SYNTH_FUNC_DATA_FORMAT_ERROR:
            LOG_ERROR("Data format error\n");
            break;
        default:
        {
            bool handled = handle_dump_block_reply(data, length, funcId);

            if ((synth_panel_config()->bankMapReplyFunc >= 0) && (funcId == (uint8_t)synth_panel_config()->bankMapReplyFunc)) {
                handle_bank_map_reply(data, length);
                handled = true;
            }

            if (!handled) {
                LOG_DEBUG("Synth unhandled func 0x%02X\n", (unsigned)funcId);
            }
            break;
        }
    }
    synthlib_request_redraw();
}

// notes §78
static tPanelDial * gPendingCcDial     = NULL;
static uint8_t      gPendingCcValue    = 0;

static tPanelDial * gPendingCcPairDial = NULL;
static uint8_t      gPendingCcPairMsb  = 0;
static uint8_t      gPendingCcPairLsb  = 0;

static bool         gPendingParam      = false;
static uint8_t      gPendingParamGroup = 0;
static uint16_t     gPendingParamId    = 0;
static uint16_t     gPendingParamWire  = 0;

void synth_forget_pending_edits(void) {
    gPendingCcDial     = NULL;
    gPendingCcPairDial = NULL;
    gPendingParam      = false;
}

void synth_flush_pending_param_send(void) {
    if (synth_backup_sweep_request_in_flight()) {
        return;
    }

    if (gPendingCcDial) {
        midi_send_cc(gDevice.id, (uint8_t)gPendingCcDial->ccNumber, gPendingCcValue);
        gPendingCcDial = NULL;
    }

    if (gPendingCcPairDial) {
        midi_send_cc(gDevice.id, (uint8_t)gPendingCcPairDial->ccNumber, gPendingCcPairMsb);
        midi_send_cc(gDevice.id, (uint8_t)gPendingCcPairDial->ccLsbNumber, gPendingCcPairLsb);
        gPendingCcPairDial = NULL;
    }

    if (gPendingParam) {
        synth_send_parameter_change(gPendingParamGroup, gPendingParamId, gPendingParamWire);
        gPendingParam = false;
    }
}

// ---- The whole sound in one message - notes §112 ----------------------------------------------------------------

#define SOUND_RESEND_MS    100.0
#define SOUND_ASK_MS       1000.0

static bool   gSoundDirty;
static double gSoundSentMs;
static double gSoundAskedMs;

// False while a value it carries has not been heard
static bool sound_words(tPanelConfig * cfg, uint16_t * words) {
    uint32_t sum = 0;

    memcpy(words, cfg->soundFixed, sizeof(cfg->soundFixed));

    for (uint32_t s = 0; s < cfg->sectionCount; s++) {
        for (uint32_t d = 0; d < cfg->sections[s].dialCount; d++) {
            const tPanelDial * dial = &cfg->sections[s].dials[d];

            if ((dial->soundWord == 0) || (dial->soundWord >= cfg->soundWords)) {
                continue;
            }

            if (!dial->valueKnown) {
                return false;
            }
            words[dial->soundWord] = (uint16_t)(dial->value * ((dial->soundScale > 0) ? dial->soundScale : 1));
        }
    }

    if ((cfg->soundChecksumAt > 0) && (cfg->soundChecksumAt < cfg->soundWords)) {
        for (uint32_t w = 0; w < cfg->soundChecksumAt; w++) {
            sum += words[w];
        }

        words[cfg->soundChecksumAt] = (uint16_t)(0u - sum);
    }
    return true;
}

void synth_flush_pending_sound_send(void) {
    tPanelConfig * cfg = synth_panel_config();
    double         now = monotonic_ms();
    uint16_t       words[PANEL_MAX_SOUND_WORDS];
    uint8_t        msg[PANEL_MAX_SOUND_HEAD + (3 * PANEL_MAX_SOUND_WORDS) + 1];
    uint32_t       n   = 0;

    if (!gSoundDirty || ((now - gSoundSentMs) < SOUND_RESEND_MS)) {
        return;
    }

    if ((cfg->soundHeadLen == 0) || (cfg->soundWords == 0)) {
        gSoundDirty = false;   // another instrument's by now
        return;
    }

    if (!sound_words(cfg, words)) {
        if ((now - gSoundAskedMs) >= SOUND_ASK_MS) {
            gSoundAskedMs = now;
            synth_request_state_dump();
        }
        return;
    }
    memcpy(msg, cfg->soundHead, cfg->soundHeadLen);
    n            = cfg->soundHeadLen;

    for (uint32_t w = 0; w < cfg->soundWords; w++) {
        msg[n++] = (uint8_t)(0x40 | (words[w] >> 12));
        msg[n++] = (uint8_t)((words[w] >> 6) & 0x3F);
        msg[n++] = (uint8_t)(words[w] & 0x3F);
    }

    msg[n++]     = MIDI_SYSEX_END;
    gSoundDirty  = false;
    gSoundSentMs = now;
    midi_send(msg, n);
    LOG_DEBUG("Sent the whole sound (%u bytes)\n", (unsigned)n);
}

// notes §113
static void edit_block_dial(const tPanelDial * dial, const tPanelSection * section, const tDumpBlock * block, int32_t variant, int32_t value) {
    uint8_t        msg[64];
    uint8_t        id[SAMPLE_BANK_ID];
    uint32_t       pos = build_header(msg, (uint8_t)(block->editFunc + (dial->sampleBank ? 1 : 0)));
    tKronosAddress at  = dial_address(dial, section, variant);

    if (dial->sampleBank && !sample_bank_id((uint32_t)value, id)) {
        return;
    }

    for (const char * order = block->editOrder; *order != '\0'; order++) {
        msg[pos++] = (uint8_t)(((*order == 't') ? at.typ : (*order == 's') ? at.sub : at.pid) & 0x7F);
    }

    if (dial->sampleBank) {
        msg[pos++] = 0x02;   // a bank id
        pos       += encode_8to7(id, sizeof(id), msg + pos);
    } else {
        uint32_t v21 = (uint32_t)value & 0x1FFFFF;

        msg[pos++] = (uint8_t)((v21 >> 14) & 0x7F);
        msg[pos++] = (uint8_t)((v21 >> 7) & 0x7F);
        msg[pos++] = (uint8_t)(v21 & 0x7F);
    }
    msg[pos++] = MIDI_SYSEX_END;
    midi_send(msg, pos);

    if (dial->sampleBank) {
        store_block_bytes(section->dumpBlock, dial->sampleBankOffset + section_dump_delta(section, variant), id, sizeof(id));
        atomic_store(&gBlockWantedMs, monotonic_ms());
        atomic_fetch_or(&gBlocksWanted, 1u << section->dumpBlock);   // the instrument picks a sample of that bank itself
    } else {
        cache_store_dial_value(dial, section, variant, value);
    }
    pthread_mutex_lock(&gProgCacheLock);
    read_block_dials(section->dumpBlock);   // another page may show the same value
    pthread_mutex_unlock(&gProgCacheLock);
}

// notes §114
static void local_dial_changed(const tPanelDial * dial) {
    tPanelConfig * cfg = synth_panel_config();

    pthread_mutex_lock(&gProgCacheLock);

    if (gProgCacheLen > 0) {
        extract_prog_info(gProgCache, gProgCacheLen);
    }
    pthread_mutex_unlock(&gProgCacheLock);

    for (uint32_t b = 0; b < cfg->dumpBlockCount; b++) {
        const tDumpBlock * block  = &cfg->dumpBlocks[b];
        tPanelDial *       bank   = find_panel_dial_anywhere(cfg, block->selectBank);
        tPanelDial *       number = find_panel_dial_anywhere(cfg, block->selectNumber);

        if ((block->selectFunc != 0) && bank && number && ((dial == bank) || (dial == number))) {
            select_block_object((int32_t)b, bank, number);
        }
        pthread_mutex_lock(&gProgCacheLock);
        read_block_dials((int32_t)b);
        pthread_mutex_unlock(&gProgCacheLock);
    }
}

// panelConfig.h notes §79
static int32_t packed_value(const tPanelDial * dial, int32_t value) {
    if ((value >= 0) && (value < (int32_t)dial->wireCount)) {    // panelConfig.h notes §80
        const tPanelDial * other = ((value == (int32_t)dial->wireCount - 1) && (dial->wireDial[0] != '\0'))
                                   ? find_panel_dial_anywhere(synth_panel_config(), dial->wireDial) : NULL;

        return other ? (int32_t)get_panel_dial_value(other) + other->storageOffset : (int32_t)dial->wire[value];
    }
    uint32_t packed = 0;

    for (uint32_t i = 0; i < dial->packCount; i++) {
        const tPanelDial * part = find_panel_dial_anywhere(synth_panel_config(), dial->packDial[i]);

        packed |= part ? (get_panel_dial_value(part) + (uint32_t)part->storageOffset) << dial->packShift[i] : 0;
    }

    return (dial->packCount > 0) ? (int32_t)packed : (dial->subFrom > 0) ? value & ((1 << dial->subFrom) - 1) : value;
}

static void set_panel_dial_held(tPanelDial * dial, uint32_t displayValue) {
    if (!dial) {
        return;
    }
    uint32_t max = synth_dial_max(dial);

    if ((max > 0) && (displayValue >= max)) {
        displayValue = max - 1;
    }

    // notes §79
    if (dial->linkedMaxDialId[0] != '\0') {
        tPanelDial * other = find_panel_dial_anywhere(synth_panel_config(), dial->linkedMaxDialId);

        if (other) {
            uint32_t otherVal = get_panel_dial_value(other);

            if (displayValue > otherVal) {
                displayValue = otherVal;
            }
        }
    }

    if (dial->linkedMinDialId[0] != '\0') {
        tPanelDial * other = find_panel_dial_anywhere(synth_panel_config(), dial->linkedMinDialId);

        if (other) {
            uint32_t otherVal = get_panel_dial_value(other);

            if (displayValue < otherVal) {
                displayValue = otherVal;
            }
        }
    }
    uint32_t storageValue = (uint32_t)((int32_t)displayValue + dial->storageOffset);

    if (storageValue == dial->value) {
        return;
    }
    dial->value      = storageValue;
    dial->valueKnown = true;

    if (dial->local) {
        local_dial_changed(dial);
        synthlib_request_redraw();
        return;
    }

    // notes §80
    if ((dial->nativeMax != 0) && (dial->max > 1)) {
        dial->nativeValue = (uint8_t)(displayValue * dial->nativeMax / (dial->max - 1));
    }

    if (dial->hasNrpn) {
        dial->nrpnPending = true;
        dial->nrpnSetMs   = monotonic_ms();
        synthlib_request_redraw();
        return;
    }

    if (synth_panel_config()->libraryDump) {
        return;                           // shown only: there is no other message for it
    }

    if (synth_panel_config()->partsDump) {
        bool stored = write_dial_to_parts(dial, storageValue);

        if (dial->ccNumber == 0) {
            if (!queue_part_byte(dial, storageValue) && stored) {
                gPartsDirty = true;   // notes §109: the whole program goes back, from the render loop
            }
            synthlib_request_redraw();
            return;                   // nothing else reaches such a device
        }
    }

    if (dial->bySound) {
        gSoundDirty = true;   // notes §112: the whole sound goes, from the render loop
        synthlib_request_redraw();
        return;
    }

    if (dial->ccNumber != 0) {
        bool sweepInFlight = synth_backup_sweep_request_in_flight();

        if (dial->ccLsbNumber != 0) {
            // 14-bit CC pair — see the ccLsbNumber comment in panelConfig.h.
            // Keep the latches in sync so a later single-half incoming update
            // recombines against the half we just sent, not a stale one.
            dial->ccMsbLatched = (uint8_t)((storageValue >> 7) & 0x7F);
            dial->ccLsbLatched = (uint8_t)(storageValue & 0x7F);

            if (sweepInFlight) {
                // Defer — see gPendingCcPairDial's own comment above.
                gPendingCcPairDial = dial;
                gPendingCcPairMsb  = dial->ccMsbLatched;
                gPendingCcPairLsb  = dial->ccLsbLatched;
            } else {
                midi_send_cc(gDevice.id, (uint8_t)dial->ccNumber, dial->ccMsbLatched);
                midi_send_cc(gDevice.id, (uint8_t)dial->ccLsbNumber, dial->ccLsbLatched);
            }
        } else {
            // notes §81
            uint8_t wireValue = (dial->nativeMax != 0) ? dial->nativeValue : (uint8_t)storageValue;

            if (dial->ccShare && (max > 0)) {
                uint32_t first = ((displayValue * 128) + max - 1) / max;               // notes §108
                uint32_t last  = ((((displayValue + 1) * 128) + max - 1) / max) - 1;

                wireValue = (uint8_t)(((first + last) / 2 > 127) ? 127 : (first + last) / 2);
            }

            if (sweepInFlight) {
                // Defer — see gPendingCcDial's own comment above.
                gPendingCcDial  = dial;
                gPendingCcValue = wireValue;
            } else {
                midi_send_cc(gDevice.id, (uint8_t)dial->ccNumber, wireValue);
            }
        }

        // notes §82
        if (synth_panel_config()->moogStyleDump && (dial->dumpBitWidth > 0)) {
            synth_patch_moog_dump_cache(dial, synth_encode_dump_raw_value(dial, displayValue));
        }
    } else if (synth_panel_config()->moogStyleDump && (dial->dumpBitWidth > 0)) {
        // notes §83
        uint32_t rawValue = synth_encode_dump_raw_value(dial, displayValue);

        dial->hasPendingDumpSend  = true;
        dial->pendingDumpRawValue = rawValue;
        dial->pendingDumpSinceMs  = monotonic_ms();
    } else if (dial->hasKronosParam) {
        // notes §84
        tPanelSection *    section = panel_section_of_dial(synth_panel_config(), dial);
        int32_t            variant = section_active_variant(section);
        int32_t            which   = synth_section_block(section, variant);
        const tDumpBlock * block   = (which >= 0) ? &synth_panel_config()->dumpBlocks[which] : NULL;

        if (block && (block->editFunc != 0)) {
            edit_block_dial(dial, section, block, variant, (int32_t)storageValue);
        } else {
            tKronosAddress at = dial_address(dial, section, variant);

            synth_send_kronos_parameter_change(at, packed_value(dial, (int32_t)storageValue));
            cache_store_dial_value(dial, section, variant, (int32_t)storageValue);

            panel_dials_follow_ranges(synth_panel_config());

            if (dial->reread) {    // panelConfig.h notes §81
                want_dump_again(which);
            }
        }
    } else {
        uint16_t        wireValue = dial->wireSigned ? encode_signed_param_wire_value(dial, storageValue) : (uint16_t)storageValue;
        tPanelSection * section   = panel_section_of_dial(synth_panel_config(), dial);

        if (synth_backup_sweep_request_in_flight()) {
            gPendingParam      = true;    // notes §78: with the id it has now, for the variant may have changed by then
            gPendingParamGroup = (uint8_t)dial->paramGroup;
            gPendingParamId    = (uint16_t)dial_param_id(dial);
            gPendingParamWire  = wireValue;
        } else {
            synth_send_parameter_change((uint8_t)dial->paramGroup, (uint16_t)dial_param_id(dial), wireValue);
        }
        cache_store_dial_value(dial, section, section_active_variant(section), (int32_t)storageValue);
    }
    synthlib_request_redraw();
}

void synth_set_panel_dial_value(tPanelDial * dial, uint32_t displayValue) {
    midi_hold_layout(true);    // midiComms.c notes §38
    set_panel_dial_held(dial, displayValue);
    midi_hold_layout(false);
}

uint32_t synth_effective_name_maxlen(void) {
    tPanelConfig * cfg    = synth_panel_config();
    uint32_t       maxLen = cfg->moogStyleDump ? cfg->panelNameLen : cfg->progNameLen;

    return (maxLen < (SYNTH_PROG_NAME_MAXLEN - 1)) ? maxLen : (SYNTH_PROG_NAME_MAXLEN - 1);
}

// notes §85
static void set_prog_name_display(const char * flat, uint32_t lineWidth) {
    uint32_t outLen    = 0;
    uint32_t lineChars = 0;

    for (const char * p = flat; (*p != '\0') && (outLen < sizeof(gDevice.progName) - 1); p++) {
        gDevice.progName[outLen++] = *p;
        lineChars++;

        if ((lineWidth > 0) && (lineChars == lineWidth) && (*(p + 1) != '\0') && (outLen < sizeof(gDevice.progName) - 1)) {
            gDevice.progName[outLen++] = '\n';
            lineChars                  = 0;
        }
    }

    gDevice.progName[outLen] = '\0';
}

void synth_set_program_name(const char * newName) {
    if (!newName) {
        return;
    }
    tPanelConfig * cfg    = synth_panel_config();
    uint32_t       maxLen = synth_effective_name_maxlen();

    if (maxLen == 0) {
        return; // connected device's config declares no name field to send
    }
    char           padded[SYNTH_PROG_NAME_MAXLEN];
    uint32_t       i;

    for (i = 0; (i < maxLen) && (newName[i] != '\0'); i++) {
        padded[i] = newName[i];
    }

    for ( ; i < maxLen; i++) {
        padded[i] = ' '; // pad to the field's fixed wire width
    }

    padded[maxLen] = '\0';

    if (cfg->storeObjectCount == 0) {
        set_prog_name_display(padded, cfg->nameLineWidth); // optimistic local update — see this function's own header comment (synthComms.h)
    }

    if (cfg->storeObjectCount > 0) {
        synth_name_shown_object(newName);    // notes §118
        return;
    }

    if (cfg->moogStyleDump) {
        if ((cfg->panelNameOffset < 0) || (gLastMoogDumpLen == 0)) {
            // notes §86
            return;
        }
        gPendingProgNameLen        = maxLen;
        memcpy(gPendingProgNameRaw, padded, maxLen);
        gProgNameAwaitingFreshData = true;

        if (!gAwaitingFreshDumpForPatch) {
            gAwaitingFreshDumpForPatch = true;
            synth_request_state_dump();
        }
    } else {
        for (uint32_t c = 0; c < maxLen; c++) {
            synth_send_parameter_change(SYNTH_PARAM_GROUP_PROG, (uint16_t)(c + 1), (uint16_t)(uint8_t)padded[c]);
        }
    }
}
