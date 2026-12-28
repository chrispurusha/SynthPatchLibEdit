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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "loginStore.h"

#if defined (__APPLE__)
#include <Security/Security.h>

static CFStringRef create_text(const char * s) {
    CFStringRef made = CFStringCreateWithCString(NULL, s, kCFStringEncodingUTF8);

    return (made != NULL) ? made : CFStringCreateCopy(NULL, CFSTR(""));
}

static CFMutableDictionaryRef create_item(const char * address, const char * user) {
    CFMutableDictionaryRef d      = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef            server = create_text(address);
    CFStringRef            name   = create_text(user);

    CFDictionarySetValue(d, kSecClass, kSecClassInternetPassword);
    CFDictionarySetValue(d, kSecAttrProtocol, kSecAttrProtocolFTP);
    CFDictionarySetValue(d, kSecAttrServer, server);
    CFDictionarySetValue(d, kSecAttrAccount, name);
    CFRelease(server);
    CFRelease(name);
    return d;
}

bool login_store_keeps(void) {
    return true;
}

bool login_store_has(const char * address, const char * user) {
    CFMutableDictionaryRef d      = create_item(address, user);
    OSStatus               status = SecItemCopyMatching(d, NULL);

    CFRelease(d);
    return status == errSecSuccess;
}

bool login_store_get(const char * address, const char * user, char * password, uint32_t size) {
    CFMutableDictionaryRef d    = create_item(address, user);
    CFTypeRef              data = NULL;
    bool                   got  = false;

    CFDictionarySetValue(d, kSecReturnData, kCFBooleanTrue);

    if ((SecItemCopyMatching(d, &data) == errSecSuccess) && (data != NULL)) {
        CFIndex length = CFDataGetLength(data);

        if (length < (CFIndex)size) {
            memcpy(password, CFDataGetBytePtr(data), (size_t)length);
            password[length] = '\0';
            got              = true;
        }
        CFRelease(data);
    }
    CFRelease(d);
    return got;
}

bool login_store_set(const char * address, const char * user, const char * password) {
    CFMutableDictionaryRef d      = create_item(address, user);
    CFMutableDictionaryRef change = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDataRef              data   = CFDataCreate(NULL, (const UInt8 *)password, (CFIndex)strlen(password));
    OSStatus               status;

    CFDictionarySetValue(change, kSecValueData, data);
    status = SecItemUpdate(d, change);

    if (status == errSecItemNotFound) {
        CFDictionarySetValue(d, kSecValueData, data);
        status = SecItemAdd(d, NULL);
    }
    CFRelease(data);
    CFRelease(change);
    CFRelease(d);
    return status == errSecSuccess;
}

void login_store_forget(const char * address, const char * user) {
    CFMutableDictionaryRef d = create_item(address, user);

    (void)SecItemDelete(d);
    CFRelease(d);
}

#else

bool login_store_keeps(void) {
    return false;
}

bool login_store_has(const char * address, const char * user) {
    (void)address;
    (void)user;
    return false;
}

bool login_store_get(const char * address, const char * user, char * password, uint32_t size) {
    (void)address;
    (void)user;
    (void)password;
    (void)size;
    return false;
}

bool login_store_set(const char * address, const char * user, const char * password) {
    (void)address;
    (void)user;
    (void)password;
    return false;
}

void login_store_forget(const char * address, const char * user) {
    (void)address;
    (void)user;
}

#endif

bool login_netrc(const char * address, char * user, uint32_t userSize, char * password, uint32_t passwordSize) {
    char         path[1024];
    char         word[256];
    char         login[256]  = "";
    char         secret[256] = "";
    const char * home        = getenv("HOME");
    FILE *       f           = NULL;
    bool         ours        = false;
    bool         done        = false;

    enum {
        eWordAny,
        eWordMachine,
        eWordLogin,
        eWordPassword
    }            next        = eWordAny;

#if defined (_WIN32)
    home = (home != NULL) ? home : getenv("USERPROFILE");
#endif

    if ((home == NULL) || (address[0] == '\0')) {
        return false;
    }
    snprintf(path, sizeof(path), "%s/.netrc", home);
    f    = fopen(path, "r");

    if (f == NULL) {
        return false;
    }

    // Each word says where the next one goes; the machine after ours ends ours
    while (!done && (fscanf(f, "%255s", word) == 1)) {
        if (next == eWordMachine) {
            ours = (strcmp(word, address) == 0);
            next = eWordAny;
        } else if (next != eWordAny) {
            if (ours) {
                snprintf((next == eWordLogin) ? login : secret, sizeof(login), "%s", word);
            }
            next = eWordAny;
        } else if ((strcmp(word, "machine") == 0) || (strcmp(word, "default") == 0)) {
            done = ours;
            next = (word[0] == 'm') ? eWordMachine : eWordAny;
        } else if (strcmp(word, "login") == 0) {
            next = eWordLogin;
        } else if (strcmp(word, "password") == 0) {
            next = eWordPassword;
        }
    }
    memset(word, 0, sizeof(word));
    fclose(f);

    if (!ours || (login[0] == '\0') || (secret[0] == '\0') || ((user[0] != '\0') && (strcmp(user, login) != 0))) {
        memset(secret, 0, sizeof(secret));
        return false;
    }
    snprintf(user, userSize, "%s", login);
    snprintf(password, passwordSize, "%s", secret);
    memset(secret, 0, sizeof(secret));
    return true;
}
