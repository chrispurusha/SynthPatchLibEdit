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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "payloadWrap.h"
#include "soundLibrary.h"

#define REPLY_WAIT    1.5                  // seconds
#define TRIES_MOST    3
#define FILE_MOST     (64L * 1024L * 1024L)

// ---- The sounds held -------------------------------------------------------------------------------------------

static bool head_fits(const int32_t * head, int32_t length, int32_t bankAt, int32_t placeAt) {
    return (length > 1) && (length <= SOUND_LIBRARY_HEAD) && (head[0] == 0xF0) && (bankAt > 0) && (bankAt < length) && (placeAt > 0) && (placeAt < length);
}

static int32_t chunk_count(const tSoundLibraryFormat * f) {
    return (f->length + SOUND_LIBRARY_CHUNK - 1) / SOUND_LIBRARY_CHUNK;
}

static bool chunked_fits(const tSoundLibraryFormat * f) {
    const tChunkedFormat * c = &f->chunked;

    return (c->headLength > 1) && (c->head[0] == 0xF0) && ((c->open.length == 0) == (c->opened.length == 0))
           && (c->request.bankAt >= 0) && (c->request.placeAt >= 0) && (c->chunk.atAt >= 0) && (c->chunk.countAt >= 0) && (c->ack.atAt >= 0)
           && (c->bankIn >= 0) && (c->bankIn < f->length) && (c->placeIn >= 0) && (c->placeIn < f->length) && (c->slotIn + 1 < f->length);
}

bool sound_library_format_fits(const tSoundLibraryFormat * f) {
    bool messages = f->chunked.present ? chunked_fits(f)
                    : head_fits(f->request, f->requestLength, f->requestBankAt, f->requestPlaceAt)
                    && head_fits(f->reply, f->replyLength, f->replyBankAt, f->replyPlaceAt)
                    && (f->request[f->requestLength - 1] == 0xF7)
                    && (f->sumFrom > 0) && (f->sumFrom <= f->replyLength);

    return messages
           && (f->length > 0) && (f->length <= SOUND_LIBRARY_LENGTH)
           && (f->banks > 0) && (f->banks <= 26) && (f->perBank > 0) && (f->perBank <= 128)
           && (f->nameAt >= 0) && (f->nameLength > 0) && (f->nameLength <= SOUND_LIBRARY_NAME) && (f->nameAt + f->nameLength <= f->length)
           && (f->categoryAt < f->length);
}

void sound_library_free(tSoundLibrary * library) {
    free(library->have);
    free(library->sounds);
    memset(library, 0, sizeof(*library));
}

bool sound_library_make(tSoundLibrary * library, const tSoundLibraryFormat * format) {
    sound_library_free(library);

    if (!sound_library_format_fits(format)) {
        return false;
    }
    uint32_t places = (uint32_t)(format->banks * format->perBank);

    library->have   = (bool *)calloc(places, sizeof(bool));
    library->sounds = (uint8_t *)calloc(places, (size_t)format->length);

    if ((library->have == NULL) || (library->sounds == NULL)) {
        sound_library_free(library);
        return false;
    }
    library->format = *format;
    library->places = places;
    return true;
}

const uint8_t * sound_library_sound(const tSoundLibrary * library, uint32_t place) {
    return ((place < library->places) && library->have[place]) ? &library->sounds[place * (size_t)library->format.length] : NULL;
}

void sound_library_put(tSoundLibrary * library, uint32_t place, const uint8_t * sound) {
    if (place >= library->places) {
        return;
    }
    library->held       += library->have[place] ? 0 : 1;
    library->have[place] = true;
    memcpy(&library->sounds[place * (size_t)library->format.length], sound, (size_t)library->format.length);
}

bool sound_library_copy(tSoundLibrary * to, const tSoundLibrary * from) {
    if (!sound_library_make(to, &from->format)) {
        return false;
    }
    to->held = from->held;
    memcpy(to->have, from->have, from->places * sizeof(bool));
    memcpy(to->sounds, from->sounds, from->places * (size_t)from->format.length);
    return true;
}

void sound_library_swap(tSoundLibrary * library, uint32_t a, uint32_t b) {
    uint8_t   kept[SOUND_LIBRARY_LENGTH];
    size_t    length = (size_t)library->format.length;

    if ((a == b) || (a >= library->places) || (b >= library->places)) {
        return;
    }
    uint8_t * one    = &library->sounds[a * length];
    uint8_t * other  = &library->sounds[b * length];
    bool      had    = library->have[a];

    memcpy(kept, one, length);
    memcpy(one, other, length);
    memcpy(other, kept, length);
    library->have[a] = library->have[b];
    library->have[b] = had;
}

void sound_library_rename(tSoundLibrary * library, uint32_t place, const char * name) {
    if (sound_library_sound(library, place) == NULL) {
        return;
    }
    uint8_t * out    = &library->sounds[(place * (size_t)library->format.length) + (size_t)library->format.nameAt];
    size_t    length = strlen(name);

    for (size_t i = 0; i < (size_t)library->format.nameLength; i++) {
        out[i] = (i < length) ? (uint8_t)name[i] : library->format.chunked.present ? 0 : ' ';
    }
}

void sound_library_name(const tSoundLibrary * library, uint32_t place, char * out) {
    const uint8_t * sound = sound_library_sound(library, place);
    int32_t         n     = 0;

    for (int32_t i = 0; (sound != NULL) && (i < library->format.nameLength); i++) {
        uint8_t c = sound[library->format.nameAt + i];

        if ((c == 0) && library->format.chunked.present) {
            break;                                       // what an older, longer name left may follow it
        }
        out[n++] = ((c >= 0x20) && (c <= 0x7E)) ? (char)c : ' ';
    }

    while ((n > 0) && (out[n - 1] == ' ')) {
        n--;
    }
    out[n] = '\0';
}

int32_t sound_library_category(const tSoundLibrary * library, uint32_t place) {
    const uint8_t * sound = sound_library_sound(library, place);

    return ((sound != NULL) && (library->format.categoryAt >= 0)) ? sound[library->format.categoryAt] : -1;
}

// ---- Messages - notes §1 ---------------------------------------------------------------------------------------

static void write_head(const int32_t * head, int32_t length, int32_t bankAt, int32_t placeAt, const tSoundLibraryFormat * format, uint32_t place, uint8_t * out) {
    for (int32_t i = 0; i < length; i++) {
        out[i] = (uint8_t)(head[i] & 0xFF);
    }

    out[bankAt]  = (uint8_t)(place / (uint32_t)format->perBank);
    out[placeAt] = (uint8_t)(place % (uint32_t)format->perBank);
}

static uint8_t sum_of(const uint8_t * bytes, uint32_t length) {
    uint32_t sum = 0;

    for (uint32_t i = 0; i < length; i++) {
        sum += bytes[i];
    }

    return (uint8_t)(sum & 0x7F);
}

uint32_t sound_library_request(const tSoundLibraryFormat * format, uint32_t place, uint8_t * out) {
    write_head(format->request, format->requestLength, format->requestBankAt, format->requestPlaceAt, format, place, out);
    return (uint32_t)format->requestLength;
}

uint32_t sound_library_message(const tSoundLibraryFormat * format, uint32_t place, const uint8_t * sound, uint8_t * out) {
    uint32_t end = (uint32_t)(format->replyLength + format->length);

    write_head(format->reply, format->replyLength, format->replyBankAt, format->replyPlaceAt, format, place, out);
    memcpy(&out[format->replyLength], sound, (size_t)format->length);
    out[end]     = sum_of(&out[format->sumFrom], end - (uint32_t)format->sumFrom);
    out[end + 1] = 0xF7;
    return end + 2;
}

int32_t sound_library_take(const tSoundLibraryFormat * format, const uint8_t * message, uint32_t length, const uint8_t ** sound) {
    uint32_t end = (uint32_t)(format->replyLength + format->length);

    if ((length != end + 2) || (message[length - 1] != 0xF7)) {
        return -1;
    }

    for (int32_t i = 0; i < format->replyLength; i++) {
        if ((i != format->replyBankAt) && (i != format->replyPlaceAt) && ((format->reply[i] & SOUND_LIBRARY_ANY) == 0) && (message[i] != (uint8_t)format->reply[i])) {
            return -1;
        }
    }

    for (uint32_t i = 1; i < length - 1; i++) {
        if (message[i] > 0x7F) {
            return -1;
        }
    }

    if (  (message[format->replyBankAt] >= format->banks) || (message[format->replyPlaceAt] >= format->perBank)
       || ((message[end] != format->sumAny) && (message[end] != sum_of(&message[format->sumFrom], end - (uint32_t)format->sumFrom)))) {
        return -1;
    }
    *sound = &message[format->replyLength];
    return (message[format->replyBankAt] * format->perBank) + message[format->replyPlaceAt];
}

// ---- Chunks - notes §4 -----------------------------------------------------------------------------------------

static uint32_t chunked_message(const tSoundLibraryFormat * format, const tChunkMessage * message, uint32_t place, int32_t at, const uint8_t * data, uint32_t length, uint8_t * out, uint32_t outMost) {
    uint8_t  bytes[SOUND_LIBRARY_SHORT + SOUND_LIBRARY_CHUNK];
    uint32_t n = (uint32_t)message->length;

    memcpy(bytes, message->bytes, n);

    if (message->bankAt >= 0) {
        bytes[message->bankAt] = (uint8_t)(place / (uint32_t)format->perBank);
    }

    if (message->placeAt >= 0) {
        bytes[message->placeAt] = (uint8_t)(place % (uint32_t)format->perBank);
    }

    if (message->atAt >= 0) {
        bytes[message->atAt] = (uint8_t)at;
    }

    if (message->countAt >= 0) {
        bytes[message->countAt] = (uint8_t)chunk_count(format);
    }

    if (length > 0) {
        memcpy(&bytes[n], data, length);
    }
    return payload_wrap(format->chunked.head, (uint32_t)format->chunked.headLength, bytes, n + length, out, outMost);
}

static bool is_message(const tChunkMessage * message, const uint8_t * bytes, uint32_t length) {
    if ((message->length == 0) || (length < (uint32_t)message->length)) {
        return false;
    }

    for (int32_t i = 0; i < message->length; i++) {
        if ((i != message->bankAt) && (i != message->placeAt) && (i != message->atAt) && (i != message->countAt) && (bytes[i] != message->bytes[i])) {
            return false;
        }
    }

    return true;
}

bool sound_library_gather(const tSoundLibraryFormat * format, tChunkGather * gather, const uint8_t * message, uint32_t length, int32_t * place) {
    const tChunkedFormat * c     = &format->chunked;
    uint8_t                bytes[SOUND_LIBRARY_SHORT + SOUND_LIBRARY_CHUNK];
    uint32_t               count = (uint32_t)chunk_count(format);
    uint32_t               had   = payload_unwrap(c->head, (uint32_t)c->headLength, message, length, bytes, sizeof(bytes));

    *place           = -1;

    if (!is_message(&c->chunk, bytes, had)) {
        return false;
    }
    uint32_t               at    = bytes[c->chunk.atAt];
    uint32_t               size  = (at + 1 == count) ? (uint32_t)format->length - (at * SOUND_LIBRARY_CHUNK) : SOUND_LIBRARY_CHUNK;

    if ((bytes[c->chunk.countAt] != count) || (at >= count) || (had != (uint32_t)c->chunk.length + size)) {
        return false;
    }
    memcpy(&gather->sound[at * SOUND_LIBRARY_CHUNK], &bytes[c->chunk.length], size);
    gather->have[at] = true;
    gather->last     = (int32_t)at;

    for (uint32_t i = 0; i < count; i++) {
        if (!gather->have[i]) {
            return true;
        }
    }

    uint32_t               bank  = gather->sound[c->bankIn];
    uint32_t               in    = gather->sound[c->placeIn];

    memset(gather->have, 0, sizeof(gather->have));

    if ((bank < (uint32_t)format->banks) && (in < (uint32_t)format->perBank)) {
        *place                    = (int32_t)((bank * (uint32_t)format->perBank) + in);
        gather->sound[c->bankIn]  = 0;                   // the same sound in two places is the same bytes
        gather->sound[c->placeIn] = 0;

        if (c->slotIn >= 0) {
            gather->sound[c->slotIn]     = 0;
            gather->sound[c->slotIn + 1] = 0;
        }
    }
    return true;
}

static bool write_chunks(FILE * file, const tSoundLibraryFormat * format, uint32_t place, const uint8_t * held) {
    const tChunkedFormat * c     = &format->chunked;
    uint8_t                sound[SOUND_LIBRARY_LENGTH];
    uint8_t                message[SOUND_LIBRARY_MESSAGE];
    int32_t                count = chunk_count(format);
    bool                   ok    = true;

    memcpy(sound, held, (size_t)format->length);
    sound[c->bankIn]  = (uint8_t)(place / (uint32_t)format->perBank);
    sound[c->placeIn] = (uint8_t)(place % (uint32_t)format->perBank);

    if (c->slotIn >= 0) {
        sound[c->slotIn]     = (uint8_t)(place & 0xFF);
        sound[c->slotIn + 1] = (uint8_t)(place >> 8);
    }

    for (int32_t at = 0; ok && (at < count); at++) {
        int32_t  from   = at * SOUND_LIBRARY_CHUNK;
        int32_t  size   = (at + 1 == count) ? format->length - from : SOUND_LIBRARY_CHUNK;
        uint32_t length = chunked_message(format, &c->chunk, place, at, &sound[from], (uint32_t)size, message, sizeof(message));

        ok = (length > 0) && (fwrite(message, 1, length, file) == length);
    }

    return ok;
}

static uint32_t read_chunks(const uint8_t * bytes, uint32_t size, tSoundLibrary * library, uint32_t * refused) {
    const tChunkedFormat * c     = &library->format.chunked;
    static tChunkGather    gather;
    uint8_t                message[SOUND_LIBRARY_MESSAGE];
    uint32_t               found = 0;

    memset(&gather, 0, sizeof(gather));

    for (uint32_t at = 0; at < size; at++) {
        if (bytes[at] != 0xF0) {
            continue;
        }
        uint32_t from  = at + 1;                         // past a MIDI file's length, as below
        uint32_t end   = 0;
        int32_t  place = -1;

        while ((from < size) && (from < at + 5) && (bytes[from] != c->head[1])) {
            from++;
        }

        for (end = from; (end < size) && (bytes[end] != 0xF7) && (end - from + 2 < sizeof(message)); end++) {
        }

        if ((end >= size) || (bytes[end] != 0xF7)) {
            continue;
        }
        message[0] = 0xF0;
        memcpy(&message[1], &bytes[from], end - from + 1);

        if (sound_library_gather(&library->format, &gather, message, end - from + 2, &place)) {
            if (place >= 0) {
                sound_library_put(library, (uint32_t)place, gather.sound);
                found++;
            } else if (gather.last + 1 == chunk_count(&library->format)) {
                (*refused)++;                            // the last chunk, but not all of them, or for no place here
                memset(gather.have, 0, sizeof(gather.have));
            }
            at = end;
        }
    }

    return found;
}

// ---- Files - notes §2 ------------------------------------------------------------------------------------------

static uint8_t * whole_file(const char * path, uint32_t * size) {
    FILE *    file  = fopen(path, "rb");
    uint8_t * bytes = NULL;
    long      held  = 0;

    if (file == NULL) {
        return NULL;
    }

    if ((fseek(file, 0, SEEK_END) == 0) && ((held = ftell(file)) > 0) && (held <= FILE_MOST) && (fseek(file, 0, SEEK_SET) == 0)) {
        bytes = (uint8_t *)malloc((size_t)held);

        if ((bytes != NULL) && (fread(bytes, 1, (size_t)held, file) != (size_t)held)) {
            free(bytes);
            bytes = NULL;
        }
    }
    fclose(file);
    *size = (uint32_t)held;
    return bytes;
}

uint32_t sound_library_read_file(const char * path, tSoundLibrary * library, uint32_t * refused) {
    uint32_t  size  = 0;
    uint32_t  found = 0;
    uint8_t * bytes = whole_file(path, &size);
    uint32_t  whole = (uint32_t)(library->format.replyLength + library->format.length) + 2;
    uint8_t   message[SOUND_LIBRARY_MESSAGE];

    *refused = 0;

    if ((bytes != NULL) && library->format.chunked.present) {
        found = read_chunks(bytes, size, library, refused);
        free(bytes);
        return found;
    }

    for (uint32_t at = 0; (bytes != NULL) && (at + whole <= size); at++) {
        if (bytes[at] != 0xF0) {
            continue;
        }
        uint32_t        skip  = 1;                       // in a MIDI file the message's length stands between F0 and the rest

        if ((library->format.reply[1] & SOUND_LIBRARY_ANY) == 0) {
            while ((skip < 5) && (at + skip < size) && (bytes[at + skip] != (uint8_t)library->format.reply[1])) {
                skip++;
            }
        }

        if ((skip == 5) || (at + skip + whole - 1 > size)) {
            continue;
        }
        const uint8_t * sound = NULL;

        message[0] = 0xF0;
        memcpy(&message[1], &bytes[at + skip], whole - 1);
        int32_t         place = sound_library_take(&library->format, message, whole, &sound);

        if (place >= 0) {
            sound_library_put(library, (uint32_t)place, sound);
            found++;
            at += skip + whole - 2;
        } else if (message[whole - 1] == 0xF7) {
            (*refused)++;                                // the right length, but not whole or not for a place here
        }
    }

    free(bytes);
    return found;
}

// written beside the file and moved over it, so a full disk leaves the old one
bool sound_library_write_file(const char * path, const tSoundLibrary * library, const bool * wanted) {
    char    beside[1100];
    uint8_t message[SOUND_LIBRARY_MESSAGE];
    bool    ok   = true;

    snprintf(beside, sizeof(beside), "%s.part", path);
    FILE *  file = fopen(beside, "wb");

    if (file == NULL) {
        return false;
    }

    for (uint32_t place = 0; ok && (place < library->places); place++) {
        const uint8_t * sound = ((wanted == NULL) || wanted[place]) ? sound_library_sound(library, place) : NULL;

        if ((sound != NULL) && library->format.chunked.present) {
            ok = write_chunks(file, &library->format, place, sound);
        } else if (sound != NULL) {
            uint32_t length = sound_library_message(&library->format, place, sound, message);

            ok = (fwrite(message, 1, length, file) == length);
        }
    }

    ok = (fclose(file) == 0) && ok;
#ifdef _WIN32
    remove(path);                                        // rename does not replace a file there
#endif
    ok = ok && (rename(beside, path) == 0);

    if (!ok) {
        remove(beside);
    }
    return ok;
}

// ---- Reading the instrument - notes §3 -------------------------------------------------------------------------

void sound_reader_start(tSoundReader * reader, const tSoundLibraryFormat * format, uint32_t first, uint32_t count) {
    memset(reader, 0, sizeof(*reader));

    if (!sound_library_format_fits(format) || (count == 0) || (first + count > (uint32_t)(format->banks * format->perBank))) {
        return;
    }
    reader->format = *format;
    reader->first  = first;
    reader->place  = first;
    reader->end    = first + count;
    reader->state  = eSoundReadRunning;
}

static bool send_chunked(tSoundReader * reader, const tChunkMessage * message, int32_t at) {
    uint8_t  out[64];
    uint32_t length = chunked_message(&reader->format, message, reader->place, at, NULL, 0, out, sizeof(out));

    return (length > 0) && (reader->send != NULL) && reader->send(out, length);
}

// an instrument left open is slow to answer its own panel
static void close_link(tSoundReader * reader) {
    if (reader->format.chunked.present && (reader->send != NULL) && (reader->format.chunked.close.length > 0)) {
        send_chunked(reader, &reader->format.chunked.close, 0);
    }
    reader->opened = false;
}

void sound_reader_stop(tSoundReader * reader) {
    if (reader->state == eSoundReadRunning) {
        reader->state = eSoundReadStopped;
        close_link(reader);
    }
}

static bool hear_chunked(tSoundReader * reader, const uint8_t * message, uint32_t length) {
    const tChunkedFormat * c     = &reader->format.chunked;
    uint8_t                bytes[SOUND_LIBRARY_SHORT + SOUND_LIBRARY_CHUNK];
    int32_t                place = -1;

    if ((reader->state != eSoundReadRunning) || !reader->asked || reader->arrived) {
        return false;
    }

    if (!reader->opened && (c->opened.length > 0)) {
        if (!is_message(&c->opened, bytes, payload_unwrap(c->head, (uint32_t)c->headLength, message, length, bytes, sizeof(bytes)))) {
            return false;
        }
        reader->opened = true;
        reader->asked  = false;
        reader->tries  = 0;
        reader->again  = true;
        return true;
    }

    if (!sound_library_gather(&reader->format, &reader->gather, message, length, &place)) {
        return false;
    }
    send_chunked(reader, &c->ack, reader->gather.last);  // the next chunk waits for it
    reader->heard = true;

    if (place == (int32_t)reader->place) {
        memcpy(reader->sound, reader->gather.sound, (size_t)reader->format.length);
        reader->arrived = true;
    }
    return true;
}

bool sound_reader_hear(tSoundReader * reader, const uint8_t * message, uint32_t length) {
    if (reader->format.chunked.present) {
        return hear_chunked(reader, message, length);
    }
    const uint8_t * sound   = NULL;

    if (  (reader->state != eSoundReadRunning) || !reader->asked || reader->arrived
       || (sound_library_take(&reader->format, message, length, &sound) != (int32_t)reader->place)) {
        return false;
    }
    size_t          size    = (size_t)reader->format.length;
    bool            checked = (message[length - 2] == sum_of(&message[reader->format.sumFrom], length - 2 - (uint32_t)reader->format.sumFrom)) && (message[length - 2] != reader->format.sumAny);

    if (checked || (reader->once && (memcmp(reader->sound, sound, size) == 0))) {
        reader->arrived = true;
    } else {
        reader->once  = true;
        reader->asked = false;
        reader->tries = 0;
        reader->again = true;
    }
    memcpy(reader->sound, sound, size);
    return true;
}

bool sound_reader_tick(tSoundReader * reader, tSoundLibrary * library, double now, bool (*send)(const uint8_t * data, uint32_t length)) {
    if (reader->state != eSoundReadRunning) {
        return false;
    }
    reader->send = send;

    if (reader->arrived) {
        if (library != NULL) {
            sound_library_put(library, reader->place, reader->sound);
        }
        reader->heard   = false;
        reader->arrived = false;
        reader->once    = false;
        reader->asked   = false;
        reader->tries   = 0;
        reader->due     = now + (reader->format.gapMs / 1000.0);

        if (++reader->place == reader->end) {
            reader->state = eSoundReadDone;
            close_link(reader);
        }
        return true;
    }

    if (reader->again) {
        reader->again = false;
        reader->due   = now + (reader->format.gapMs / 1000.0);
    }

    if (reader->heard) {
        reader->heard = false;
        reader->due   = now + REPLY_WAIT;
    }

    if (now < reader->due) {
        return false;
    }

    if (reader->tries == TRIES_MOST) {
        reader->state = eSoundReadSilent;
        close_link(reader);
        return false;
    }
    uint8_t  message[SOUND_LIBRARY_HEAD];
    uint32_t length = reader->format.chunked.present ? 0 : sound_library_request(&reader->format, reader->place, message);

    reader->tries++;
    reader->asked = true;
    reader->due   = now + REPLY_WAIT;

    if (reader->format.chunked.present) {
        bool open = reader->opened || (reader->format.chunked.open.length == 0);

        memset(&reader->gather, 0, sizeof(reader->gather));

        if (!send_chunked(reader, open ? &reader->format.chunked.request : &reader->format.chunked.open, 0)) {
            reader->state = eSoundReadUnsent;
        }
    } else if (!send(message, length)) {
        reader->state = eSoundReadUnsent;
    }
    return false;
}

#ifdef __cplusplus
}
#endif
