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

#ifndef __LOGIN_STORE_H__
#define __LOGIN_STORE_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// notes §5
bool login_store_keeps(void);                                                                     // false: this system has nowhere safe to keep one
bool login_store_has(const char * address, const char * user);                                    // asks nothing of the user
bool login_store_get(const char * address, const char * user, char * password, uint32_t size);    // may wait for the user's yes
bool login_store_set(const char * address, const char * user, const char * password);
void login_store_forget(const char * address, const char * user);

// notes §6: the login ~/.netrc holds for this address. An empty `user` is filled in; a different one is no match
bool login_netrc(const char * address, char * user, uint32_t userSize, char * password, uint32_t passwordSize);

#ifdef __cplusplus
}
#endif

#endif // __LOGIN_STORE_H__
