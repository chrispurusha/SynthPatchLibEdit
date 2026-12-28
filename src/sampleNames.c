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

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sampleNames.h"

#define BANKS          (SAMPLE_BANK_CHOICES / 2)
#define BANK_ENTRY     177
#define NAME_ENTRY     27
#define NAME_LENGTH    24
#define KINDS          4
#define NUMBERS_MAX    16384

typedef char tName[NAME_LENGTH + 1];

typedef struct {
    uint8_t      id[SAMPLE_BANK_ID];
    bool         listed;                     // its samples can be asked for by name
    _Atomic(tName *) names[KINDS];           // notes §2
    uint32_t     count[KINDS];
    _Atomic bool wanted[KINDS];
    _Atomic bool asked[KINDS];
} tBank;

static tBank            gBanks[BANKS];
static _Atomic uint32_t gBankCount  = 0;
static char             gChoices[SAMPLE_BANK_CHOICES][32];
static _Atomic bool     gListWanted = false;
static _Atomic bool     gListAsked  = false;

void sample_names_want(void) {
    atomic_store(&gListWanted, true);
}

void sample_names_reset(void) {
    atomic_store(&gListAsked, false);

    for (uint32_t b = 0; b < BANKS; b++) {
        for (uint32_t k = 0; k < KINDS; k++) {
            atomic_store(&gBanks[b].asked[k], false);
        }
    }
}

// notes §1
static bool same_bank(const uint8_t * a, const uint8_t * b) {
    return (memcmp(a, b, SAMPLE_BANK_ID - 1) == 0) && ((a[SAMPLE_BANK_ID - 1] & 0xFE) == (b[SAMPLE_BANK_ID - 1] & 0xFE));
}

static tBank * find_bank(const uint8_t * bankId) {
    uint32_t count = atomic_load(&gBankCount);

    for (uint32_t b = 0; b < count; b++) {
        if (same_bank(gBanks[b].id, bankId)) {
            return &gBanks[b];
        }
    }

    return NULL;
}

static void read_bank_list(const uint8_t * decoded, uint32_t length) {
    uint32_t count = atomic_load(&gBankCount);

    for (uint32_t at = 0; (at + BANK_ENTRY <= length) && (count < BANKS); at += BANK_ENTRY) {
        const uint8_t * entry = decoded + at;

        if (find_bank(entry) != NULL) {
            continue;
        }
        tBank *         bank  = &gBanks[count];
        char            name[24];

        memcpy(bank->id, entry, SAMPLE_BANK_ID);
        bank->listed = (entry[16] != 1) && (entry[16] != 4) && (entry[16] != 5);
        snprintf(name, sizeof(name), "%.*s", (int)sizeof(name) - 1, (const char *)entry + ((strncmp((const char *)entry + 17, "Smp: ", 5) == 0) ? 22 : 17));
        snprintf(gChoices[count * 2], sizeof(gChoices[0]), "%s", name);
        snprintf(gChoices[(count * 2) + 1], sizeof(gChoices[0]), "%s St", name);
        atomic_store(&gBankCount, ++count);
    }
}

static void read_names(const uint8_t * decoded, uint32_t length, uint32_t kind, tBank * bank) {
    uint32_t most  = 0;

    if (atomic_load(&bank->names[kind]) != NULL) {
        return;
    }

    for (uint32_t at = 0; at + NAME_ENTRY <= length; at += NAME_ENTRY) {
        uint32_t number = ((uint32_t)decoded[at] << 8) | decoded[at + 1];

        most = ((number < NUMBERS_MAX) && (number + 1 > most)) ? number + 1 : most;
    }

    tName *  names = calloc(most + 1, sizeof(tName));

    if (names == NULL) {
        return;
    }

    for (uint32_t at = 0; at + NAME_ENTRY <= length; at += NAME_ENTRY) {
        uint32_t number = ((uint32_t)decoded[at] << 8) | decoded[at + 1];

        for (uint32_t c = 0; (number < NUMBERS_MAX) && (c < NAME_LENGTH); c++) {
            uint8_t ch = decoded[at + 2 + c];

            names[number][c] = (char)(((ch == 0) || ((ch >= 0x20) && (ch < 0x7F))) ? ch : '?');
        }
    }

    bank->count[kind] = most;
    atomic_store(&bank->names[kind], names);
}

bool sample_names_reply(const uint8_t * decoded, uint32_t length, uint32_t kind, const uint8_t * bankId) {
    if (kind == 0) {
        read_bank_list(decoded, length);
        return true;
    }
    tBank * bank = find_bank(bankId);

    if ((bank != NULL) && (kind <= KINDS)) {
        read_names(decoded, length, kind - 1, bank);
    }
    return false;
}

bool sample_names_next_request(uint32_t * kind, uint8_t * bankId) {
    if (atomic_load(&gListWanted) && !atomic_exchange(&gListAsked, true)) {
        *kind = 0;
        memset(bankId, 0, SAMPLE_BANK_ID);
        return true;
    }
    uint32_t count = atomic_load(&gBankCount);

    for (uint32_t b = 0; b < count; b++) {
        for (uint32_t k = 0; k < KINDS; k++) {
            if (gBanks[b].listed && atomic_load(&gBanks[b].wanted[k]) && !atomic_exchange(&gBanks[b].asked[k], true)) {
                *kind = k + 1;
                memcpy(bankId, gBanks[b].id, SAMPLE_BANK_ID);
                return true;
            }
        }
    }

    return false;
}

const char * sample_name(uint32_t kind, const uint8_t * bankId, uint32_t number) {
    tBank *  bank  = find_bank(bankId);
    uint32_t k     = kind - 1 + (bankId[SAMPLE_BANK_ID - 1] & 1);

    if ((bank == NULL) || (k >= KINDS)) {
        return NULL;
    }
    tName *  names = atomic_load(&bank->names[k]);

    if (names == NULL) {
        atomic_store(&bank->wanted[k], true);
        return NULL;
    }
    return ((number < bank->count[k]) && (names[number][0] != '\0')) ? names[number] : NULL;
}

int32_t sample_bank_choice(const uint8_t * bankId) {
    tBank * bank = find_bank(bankId);

    return (bank == NULL) ? -1 : (int32_t)(((bank - gBanks) * 2) + (bankId[SAMPLE_BANK_ID - 1] & 1));
}

bool sample_bank_id(uint32_t choice, uint8_t * bankId) {
    if (choice / 2 >= atomic_load(&gBankCount)) {
        return false;
    }
    memcpy(bankId, gBanks[choice / 2].id, SAMPLE_BANK_ID);
    bankId[SAMPLE_BANK_ID - 1] |= (uint8_t)(choice & 1);
    return true;
}

uint32_t sample_bank_names(char(**names)[32]) {
    *names = gChoices;
    return atomic_load(&gBankCount) * 2;
}
