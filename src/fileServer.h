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

#ifndef __FILE_SERVER_H__
#define __FILE_SERVER_H__

#include <stdbool.h>
#include <stdint.h>

#include "ftpClient.h"
#include "korgSamples.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     connected;
    bool     busy;
    bool     failed;                  // the last job did not finish; status says why
    char     user[128];               // who is logged in
    char     folder[FTP_PATH_LEN];    // the open one, "/" the top
    char     status[320];
    uint64_t done, total;             // bytes of the job going on, total 0 when it moves none
    uint32_t serial;                  // another number whenever the list has changed
} tServerState;

// notes §7: one instrument's files, worked on by a thread of their own. Every call returns at once; false = still busy with
// the last job, or nothing to do
void file_server_state(tServerState * state);
tFtpEntry * file_server_entries(uint32_t * count);    // a copy, folders first; the caller frees it
void file_server_protect(const char * path);          // never written to, nor anything in it
bool file_server_protected(const char * path);
void file_server_on_change(void ( *changed )(void));  // called on the worker's thread

bool file_server_connect(const char * address, const char * user, const char * password, bool keep);
void file_server_disconnect(void);
void file_server_stop(void);                          // the job going on, at its next block
bool file_server_open(const char * folder);
bool file_server_open_named(const char * name);
bool file_server_up(void);

bool file_server_send(const char * localPath, bool replace);   // a file or a whole folder, into the open one
bool file_server_send_multisample(const char * localPath, const tKorgSamplesWant * want);
bool file_server_fetch(const char(*names)[FTP_NAME_LEN], uint32_t count, const char * localFolder);
bool file_server_make_folder(const char * name);
bool file_server_rename(const char * from, const char * to);
bool file_server_delete(const char(*names)[FTP_NAME_LEN], uint32_t count);

#ifdef __cplusplus
}
#endif

#endif // __FILE_SERVER_H__
