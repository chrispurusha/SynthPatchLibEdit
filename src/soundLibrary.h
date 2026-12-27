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

#ifndef __SOUND_LIBRARY_H__
#define __SOUND_LIBRARY_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SOUND_LIBRARY_HEAD       16
#define SOUND_LIBRARY_LENGTH     1024      // one sound's bytes at most
#define SOUND_LIBRARY_MESSAGE    (SOUND_LIBRARY_HEAD + SOUND_LIBRARY_LENGTH + 2)
#define SOUND_LIBRARY_NAME       32

// a head's byte: 0 to 255, or'ed with ANY when it is sent as it stands and anything matches
#define SOUND_LIBRARY_ANY        (0x100)

// notes §1: the messages one instrument uses, filled in from its layout
typedef struct {
    int32_t request[SOUND_LIBRARY_HEAD];
    int32_t requestLength;
    int32_t requestBankAt;
    int32_t requestPlaceAt;
    int32_t reply[SOUND_LIBRARY_HEAD];     // the sound follows it, then its sum and F7
    int32_t replyLength;
    int32_t replyBankAt;
    int32_t replyPlaceAt;
    int32_t length;
    int32_t sumFrom;                       // the first byte in the sum
    int32_t sumAny;                        // a sum that is always right, -1: none
    int32_t banks;
    int32_t perBank;
    int32_t nameAt;
    int32_t nameLength;
    int32_t categoryAt;                    // -1: none
    int32_t gapMs;                         // from a sound's arrival to the next request
} tSoundLibraryFormat;

typedef struct {
    tSoundLibraryFormat format;
    uint32_t            places;
    uint32_t            held;              // places with a sound
    bool *              have;
    uint8_t *           sounds;            // places x format.length
} tSoundLibrary;

bool sound_library_format_fits(const tSoundLibraryFormat * format);
bool sound_library_make(tSoundLibrary * library, const tSoundLibraryFormat * format);   // empty; frees what was there
void sound_library_free(tSoundLibrary * library);

const uint8_t * sound_library_sound(const tSoundLibrary * library, uint32_t place);     // NULL: none there
void sound_library_put(tSoundLibrary * library, uint32_t place, const uint8_t * sound);
bool sound_library_copy(tSoundLibrary * to, const tSoundLibrary * from);                // frees what was in to
void sound_library_swap(tSoundLibrary * library, uint32_t a, uint32_t b);               // either may be empty
void sound_library_rename(tSoundLibrary * library, uint32_t place, const char * name);
void sound_library_name(const tSoundLibrary * library, uint32_t place, char * out);     // SOUND_LIBRARY_NAME + 1; "" when there is none
int32_t sound_library_category(const tSoundLibrary * library, uint32_t place);          // -1: none

uint32_t sound_library_request(const tSoundLibraryFormat * format, uint32_t place, uint8_t * out);
uint32_t sound_library_message(const tSoundLibraryFormat * format, uint32_t place, const uint8_t * sound, uint8_t * out);
// the place a message is for and where its sound starts; -1 when it is not one, or its sum is wrong
int32_t sound_library_take(const tSoundLibraryFormat * format, const uint8_t * message, uint32_t length, const uint8_t ** sound);

// notes §2: how many sounds were in the file. wanted: one for each place, NULL for all of them
uint32_t sound_library_read_file(const char * path, tSoundLibrary * library, uint32_t * refused);
bool sound_library_write_file(const char * path, const tSoundLibrary * library, const bool * wanted);

// notes §3: reading the instrument. It only ever sends the request.
typedef enum {
    eSoundReadIdle = 0,
    eSoundReadRunning,
    eSoundReadDone,
    eSoundReadStopped,                     // cancelled
    eSoundReadSilent,                      // no answer, place says where
    eSoundReadUnsent                       // a request could not be sent
} eSoundRead;

typedef struct {
    eSoundRead          state;
    tSoundLibraryFormat format;
    uint32_t            place;
    uint32_t            end;               // the last place wanted, and one
    uint32_t            first;
    uint32_t            tries;
    bool                asked;
    double              due;
    bool                arrived;
    bool                again;             // the next request waits its gap
    bool                once;              // sound came with a sum that proves nothing: kept when a second copy is the same
    uint8_t             sound[SOUND_LIBRARY_LENGTH];
} tSoundReader;

void sound_reader_start(tSoundReader * reader, const tSoundLibraryFormat * format, uint32_t first, uint32_t count);
void sound_reader_stop(tSoundReader * reader);
bool sound_reader_hear(tSoundReader * reader, const uint8_t * message, uint32_t length);   // true: it was the one asked for
// true when a sound was put into library
bool sound_reader_tick(tSoundReader * reader, tSoundLibrary * library, double now, bool (*send)(const uint8_t * data, uint32_t length));

#ifdef __cplusplus
}
#endif

#endif // __SOUND_LIBRARY_H__
