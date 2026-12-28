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

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "defs.h"
#include "synthlibDefs.h"
#include "types.h"
#include "synthlibHost.h"
#include "synthlibGlobals.h"
#include "alertDialog.h"
#include "globalVars.h"
#include "panelConfig.h"
#include "synthGraphics.h"
#include "synthComms.h"
#include "objectStore.h"

// notes §1
#define MSG_MODE_REQUEST       0x12
#define MSG_REPLY              0x24
#define MSG_HERE_REQUEST       0x32
#define MSG_HERE               0x33
#define MSG_MODE               0x42
#define MSG_OBJECT_REQUEST     0x72
#define MSG_OBJECT             0x73
#define MSG_CURRENT_REQUEST    0x74
#define MSG_CURRENT            0x75
#define MSG_STORE_BANK         0x76

#define DUMP_WAIT_MS           5000.0
#define REPLY_WAIT_MS          10000.0
#define NAME_WAIT_MS           600.0
#define MAX_OBJECT             (72 * 1024)
#define MAX_RAW                ((MAX_OBJECT / 7 + 1) * 8)
#define MAX_SLOTS              256
#define NAME_LEN               32

typedef enum {
    eStepIdle = 0,
    eStepModeAsked,     // notes §8
    eStepDumpAsked,     // for the edit copy
    eStepSent,          // it, or the object, went; its reply is to come
    eStepCommit,        // so did the store request
    eStepNames
} eStep;

typedef struct {
    const tStoreObject * object;
    bool                 write;                     // words into the edit copy; else the copy into a slot
    uint32_t             bank;
    uint32_t             slot;
    int32_t              mode;                      // the one its page belongs to, -1 = none
    uint32_t             offset;
    uint32_t             length;
    char                 text[PANEL_MAX_TEXT + 1];
} tJob;

static pthread_mutex_t      gLock = PTHREAD_MUTEX_INITIALIZER;
static eStep                gStep = eStepIdle;
static tJob                 gJob;
static double               gSentMs;
static int32_t              gReply;                 // -1 = none yet
static int32_t              gMode;                  // the same
static uint8_t              gRaw[MAX_RAW];          // the dump as it came: its version, then the data in sevens
static uint32_t             gRawLen;
static tStoreState          gState;
static char                 gNames[MAX_SLOTS][NAME_LEN];
static bool                 gNameKnown[MAX_SLOTS];
static const tStoreObject * gListed;
static uint32_t             gListedBank;
static uint32_t             gNextName;
static const tStoreObject * gHereFor;
static bool                 gHereKnown;
static uint32_t             gHereBank;
static uint32_t             gHereSlot;

static void say(bool failed, const char * format, ...) __attribute__((format(printf, 2, 3)));

static void say(bool failed, const char * format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(gState.text, sizeof(gState.text), format, args);
    va_end(args);
    gState.failed = failed;
}

const tStoreObject * object_store_of_block(int32_t block) {
    const tPanelConfig * cfg = synth_panel_config();

    for (uint32_t i = 0; i < cfg->storeObjectCount; i++) {
        if (cfg->storeObjects[i].dumpBlock == block) {
            return &cfg->storeObjects[i];
        }
    }

    return NULL;
}

uint32_t object_store_slots(const tStoreObject * object, uint32_t bank) {
    uint32_t slots = (bank == 0) ? object->firstSize : object->size;

    return (slots < MAX_SLOTS) ? slots : MAX_SLOTS;
}

void object_store_place(const tStoreObject * object, uint32_t bank, uint32_t slot, char * out, size_t size) {
    snprintf(out, size, "%s %03u", object->banks[bank].name, (unsigned)slot);
}

// ── Asking ────────────────────────────────────────────────────────────────────

static void ask_current(uint8_t object) {
    synth_send_object_message(MSG_CURRENT_REQUEST, &object, 1, NULL, 0);
}

static void ask_name(void) {
    uint8_t head[4] = {gListed->nameObject, gListed->banks[gListedBank].number, (uint8_t)(gNextName >> 7), (uint8_t)(gNextName & 0x7F)};

    synth_send_object_message(MSG_OBJECT_REQUEST, head, sizeof(head), NULL, 0);
}

static void begin(eStep step, double now) {
    gStep       = step;
    gReply      = -1;
    gMode       = -1;
    gSentMs     = now;
    gState.busy = (step != eStepIdle) && (step != eStepNames);
}

static bool start_job(const tJob * job) {
    bool started = false;
    bool asks    = (job->mode >= 0);

    pthread_mutex_lock(&gLock);

    if ((gStep == eStepIdle) || (gStep == eStepNames)) {
        gJob    = *job;
        gRawLen = 0;
        say(false, "Reading the %s from the instrument", job->object->name);
        begin(asks ? eStepModeAsked : eStepDumpAsked, synth_monotonic_ms());
        started = true;
    }
    pthread_mutex_unlock(&gLock);

    if (started && asks) {
        synth_send_object_message(MSG_MODE_REQUEST, (const uint8_t *)"", 0, NULL, 0);
    } else if (started) {
        ask_current(job->object->object);
    }
    synthlib_request_redraw();
    return started;
}

bool object_store_write(const tStoreObject * object, uint32_t offset, uint32_t length, const char * text) {
    tJob job = {.object = object, .write = true, .mode = synth_page_mode(), .offset = offset, .length = length};

    snprintf(job.text, sizeof(job.text), "%s", text);
    return start_job(&job);
}

void object_store_put(const tStoreObject * object, uint32_t bank, uint32_t slot, int32_t mode) {
    (void)start_job(&(tJob){.object = object, .bank = bank, .slot = slot, .mode = mode});
}

void object_store_list(const tStoreObject * object, uint32_t bank) {
    pthread_mutex_lock(&gLock);
    memset(gNameKnown, 0, sizeof(gNameKnown));
    gListed     = object;
    gListedBank = bank;
    gNextName   = 0;

    if ((gStep == eStepIdle) || (gStep == eStepNames)) {
        gStep = eStepIdle;    // the next flush asks for the first
    }
    pthread_mutex_unlock(&gLock);
    synthlib_request_redraw();
}

bool object_store_name(uint32_t slot, char * out, size_t size) {
    bool known = false;

    pthread_mutex_lock(&gLock);

    if ((slot < MAX_SLOTS) && gNameKnown[slot]) {
        snprintf(out, size, "%s", gNames[slot]);
        known = true;
    }
    pthread_mutex_unlock(&gLock);
    return known;
}

void object_store_find_here(const tStoreObject * object) {
    uint8_t type = (uint8_t)object->performance;

    pthread_mutex_lock(&gLock);
    gHereFor   = object;
    gHereKnown = false;
    pthread_mutex_unlock(&gLock);

    if (object->performance >= 0) {
        synth_send_object_message(MSG_HERE_REQUEST, &type, 1, NULL, 0);
    }
}

bool object_store_here(uint32_t * bank, uint32_t * slot) {
    pthread_mutex_lock(&gLock);
    bool known = gHereKnown;

    *bank      = gHereBank;
    *slot      = gHereSlot;
    gHereKnown = false;
    pthread_mutex_unlock(&gLock);
    return known;
}

void object_store_state(tStoreState * out) {
    pthread_mutex_lock(&gLock);
    *out = gState;
    pthread_mutex_unlock(&gLock);
}

void object_store_forget(void) {
    pthread_mutex_lock(&gLock);
    gStep      = eStepIdle;
    gListed    = NULL;
    gHereFor   = NULL;
    gHereKnown = false;
    memset(&gState, 0, sizeof(gState));
    pthread_mutex_unlock(&gLock);
}

// ── Each frame ────────────────────────────────────────────────────────────────

static const char * refusal(int32_t code) {
    switch (code) {
        case 1:
            return "the instrument is in a mode that does not take it";

        case 4:
            return "there is no such place";

        case 5:
        case 66:
            return "the instrument's memory is full";

        case 64:
            return "that bank takes the other kind of program (HD-1 or EXi)";

        case 65:
            return "the memory is protected (Global > Basic on the instrument)";

        default:
            return "the instrument refused it";
    }
}

static void take_name(uint32_t slot, const uint8_t * name, uint32_t length) {
    uint32_t n = 0;

    for ( ; (n < length) && (n < NAME_LEN - 1) && (name[n] != 0); n++) {
        gNames[slot][n] = (char)(((name[n] >= 0x20) && (name[n] < 0x7F)) ? name[n] : '?');
    }

    while ((n > 0) && (gNames[slot][n - 1] == ' ')) {
        n--;
    }
    gNames[slot][n]  = '\0';
    gNameKnown[slot] = true;
}

// notes §8. Call with gLock held.
static void mode_came(double now) {
    const char * is     = panel_mode_tab_name(synth_panel_config(), (uint32_t)gMode);
    const char * wanted = panel_mode_tab_name(synth_panel_config(), (uint32_t)gJob.mode);

    if (gMode == gJob.mode) {
        begin(eStepDumpAsked, now);
        ask_current(gJob.object->object);
        return;
    }
    say(true, "%s: the instrument is in %s mode. %s the %s tab", gJob.write ? "Not changed" : "Not stored", is ? is : "another",
        gJob.write ? "Click" : "Close this and click", wanted ? wanted : "page's");
    begin(eStepIdle, now);
}

// Sends what the dump asked for has made possible. Call with gLock held.
static void dump_came(double now) {
    static uint8_t decoded[MAX_OBJECT];
    uint32_t       length = synth_decode_7to8(gRaw + 1, gRawLen - 1, decoded, sizeof(decoded));

    if (gJob.write) {
        uint8_t head[2] = {gJob.object->object, gRaw[0]};

        if ((gJob.offset + gJob.length) > length) {
            say(true, "The %s is shorter than expected; nothing was changed", gJob.object->name);
            begin(eStepIdle, now);
            return;
        }
        memset(decoded + gJob.offset, 0, gJob.length);
        memcpy(decoded + gJob.offset, gJob.text, strnlen(gJob.text, gJob.length));
        synth_send_object_message(MSG_CURRENT, head, sizeof(head), decoded, length);
        say(false, "Sending the %s back", gJob.object->name);
    } else {
        uint8_t head[5] = {gJob.object->object, gJob.object->banks[gJob.bank].number, (uint8_t)(gJob.slot >> 7), (uint8_t)(gJob.slot & 0x7F), gRaw[0]};

        synth_send_object_message(MSG_OBJECT, head, sizeof(head), decoded, length);
        say(false, "Storing the %s", gJob.object->name);
    }
    begin(eStepSent, now);
}

static void job_done(double now) {
    if (!gJob.write && (gListed == gJob.object) && (gListedBank == gJob.bank)) {
        gNameKnown[gJob.slot] = false;    // asked for again
    }
    char place[48];

    if (gJob.write) {
        say(false, "Changed in the edit copy: store it to keep it");
        synth_want_dump(gJob.object->dumpBlock);
    } else {
        static uint8_t name[64];

        object_store_place(gJob.object, gJob.bank, gJob.slot, place, sizeof(place));
        say(false, "Stored in %s", place);

        if ((gListed == gJob.object) && (gListedBank == gJob.bank)) {
            uint32_t n = synth_decode_7to8(gRaw + 1, 40, name, sizeof(name));

            take_name(gJob.slot, name, (n < gJob.object->nameLen) ? n : gJob.object->nameLen);
        }
    }
    begin(eStepIdle, now);
}

static void next_name(double now) {
    while ((gListed != NULL) && (gNextName < object_store_slots(gListed, gListedBank)) && gNameKnown[gNextName]) {
        gNextName++;
    }

    if ((gListed == NULL) || (gNextName >= object_store_slots(gListed, gListedBank))) {
        begin(eStepIdle, now);
        return;
    }
    begin(eStepNames, now);
    ask_name();
}

void object_store_flush(void) {
    char   problem[260] = {0};
    double now          = synth_monotonic_ms();

    if (synth_panel_config()->storeObjectCount == 0) {
        return;
    }
    pthread_mutex_lock(&gLock);
    double waited       = now - gSentMs;

    switch (gStep) {
        case eStepIdle:
            next_name(now);
            break;

        case eStepNames:

            if (gNameKnown[gNextName]) {
                next_name(now);
            } else if ((gReply > 0) || (waited > NAME_WAIT_MS)) {
                gNames[gNextName][0]  = '\0';
                gNameKnown[gNextName] = true;
                next_name(now);
            }
            break;

        case eStepModeAsked:

            if (gMode >= 0) {
                mode_came(now);
            } else if (waited > DUMP_WAIT_MS) {
                say(true, "%s: the instrument did not answer", gJob.write ? "Not changed" : "Not stored");
                begin(eStepIdle, now);
            }
            break;

        case eStepDumpAsked:

            if (gRawLen > 1) {
                dump_came(now);
            } else if ((gReply > 0) || (waited > DUMP_WAIT_MS)) {
                say(true, "The %s could not be read: %s", gJob.object->name, (gReply > 0) ? refusal(gReply) : "the instrument did not answer");
                begin(eStepIdle, now);
            }
            break;

        case eStepSent:
        case eStepCommit:

            if ((gReply == 0) && (gStep == eStepSent) && !gJob.write) {
                uint8_t head[2] = {gJob.object->object, gJob.object->banks[gJob.bank].number};

                synth_send_object_message(MSG_STORE_BANK, head, sizeof(head), NULL, 0);
                begin(eStepCommit, now);
            } else if (gReply == 0) {
                job_done(now);
            } else if ((gReply > 0) || (waited > REPLY_WAIT_MS)) {
                say(true, "%s: %s", gJob.write ? "The change was not taken" : (gStep == eStepCommit) ? "Not kept in the instrument's memory" : "Not stored",
                    (gReply > 0) ? refusal(gReply) : "the instrument did not answer");
                begin(eStepIdle, now);
            }
            break;
    }

    if (gState.failed && gJob.write && (gState.text[0] != '\0')) {
        snprintf(problem, sizeof(problem), "%s.", gState.text);    // no window shows a rename's state
        say(false, "%s", "");
    }
    pthread_mutex_unlock(&gLock);

    if (problem[0] != '\0') {
        show_alert("Rename", problem);
    }
}

// ── Hearing ───────────────────────────────────────────────────────────────────

static void hear_name(const uint8_t * at, uint32_t length) {
    uint8_t  name[64];
    uint32_t slot = ((uint32_t)at[2] << 7) | at[3];

    if ((gListed != NULL) && (at[0] == gListed->nameObject) && (at[1] == gListed->banks[gListedBank].number) && (slot < MAX_SLOTS)) {
        uint32_t n = synth_decode_7to8(at + 5, length - 5, name, sizeof(name));

        take_name(slot, name, (n < gListed->nameLen) ? n : gListed->nameLen);
    }
}

static void hear_here(const uint8_t * at) {
    if ((gHereFor == NULL) || (at[0] != gHereFor->performance)) {
        return;
    }

    for (uint32_t b = 0; b < gHereFor->bankCount; b++) {
        if (gHereFor->banks[b].performanceBank == at[1]) {
            gHereBank  = b;
            gHereSlot  = ((uint32_t)at[2] << 7) | at[3];
            gHereKnown = true;
        }
    }
}

bool object_store_hear(const uint8_t * data, uint32_t length, uint8_t funcId) {
    uint32_t        base = 4 + synth_panel_config()->manufacturerIdLen;
    const uint8_t * at   = data + base;
    bool            mine = false;

    if ((synth_panel_config()->storeObjectCount == 0) || (length < base + 2)) {
        return false;
    }
    length -= base + 1;    // what is between the function and F7
    pthread_mutex_lock(&gLock);

    if ((funcId == MSG_CURRENT) && (gStep == eStepDumpAsked) && (at[0] == gJob.object->object) && (length > 2) && (length <= sizeof(gRaw))) {
        memcpy(gRaw, at + 1, length - 1);    // and the pages read it too
        gRawLen = length - 1;
    } else if ((funcId == MSG_MODE) && (gStep == eStepModeAsked)) {
        gMode = at[0] & 0x0F;
        mine  = true;
    } else if (funcId == MSG_REPLY) {
        gReply = at[0];
        mine   = true;
    } else if ((funcId == MSG_OBJECT) && (length > 6)) {
        hear_name(at, length);
        mine = true;
    } else if ((funcId == MSG_HERE) && (length >= 4)) {
        hear_here(at);
        mine = true;
    }
    pthread_mutex_unlock(&gLock);

    if (mine || (funcId == MSG_CURRENT)) {
        synthlib_request_redraw();
    }
    return mine;
}
