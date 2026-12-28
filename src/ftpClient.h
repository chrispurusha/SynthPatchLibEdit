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
// Notes: Docs/code-notes/fileServer.md - "// notes §k" refers there.

#ifndef __FTP_CLIENT_H__
#define __FTP_CLIENT_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FTP_NAME_LEN    256
#define FTP_PATH_LEN    1024

typedef struct {
    char     name[FTP_NAME_LEN];
    uint64_t size;
    bool     folder;
    bool     link;          // never followed
    char     date[16];      // as the server words it
} tFtpEntry;

typedef struct tFtp tFtp;

// Told as bytes go by; false stops the transfer
typedef bool (*tFtpProgress)(void * context, uint64_t bytes);

// notes §1: every call waits for the server, so none belongs on the drawing thread. One thread at a time
tFtp * ftp_open(const char * address, const char * user, const char * password, char * error, uint32_t errorLen);
void ftp_close(tFtp * ftp);
bool ftp_alive(tFtp * ftp);
const char * ftp_error(const tFtp * ftp);

bool ftp_list(tFtp * ftp, const char * folder, tFtpEntry ** entries, uint32_t * count);   // *entries is the caller's to free
bool ftp_send(tFtp * ftp, const char * localPath, const char * path, tFtpProgress progress, void * context);
bool ftp_fetch(tFtp * ftp, const char * path, const char * localPath, tFtpProgress progress, void * context);
bool ftp_size(tFtp * ftp, const char * path, uint64_t * size);
bool ftp_is_folder(tFtp * ftp, const char * path);
bool ftp_make_folder(tFtp * ftp, const char * path);
bool ftp_delete_file(tFtp * ftp, const char * path);
bool ftp_delete_folder(tFtp * ftp, const char * path);                                    // an empty one
bool ftp_rename(tFtp * ftp, const char * from, const char * to);

#ifdef __cplusplus
}
#endif

#endif // __FTP_CLIENT_H__
