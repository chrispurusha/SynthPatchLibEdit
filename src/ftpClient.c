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

#if defined (_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ftpClient.h"

#if defined (_WIN32)
typedef SOCKET   tSocket;
typedef int      tLength;
#define NO_SOCKET    INVALID_SOCKET
#define poll         WSAPoll
#define close_socket(s)    closesocket(s)
#else
typedef int      tSocket;
typedef size_t   tLength;
#define NO_SOCKET    (-1)
#define close_socket(s)    close(s)
#endif

#if !defined (MSG_NOSIGNAL)
#define MSG_NOSIGNAL     0
#endif

#define FTP_PORT         "21"
#define CONNECT_MS       6000
#define REPLY_SECONDS    20
#define REPLY_LINE       1100
#define BLOCK            65536
#define ENTRIES_MAX      100000

struct tFtp {
    tSocket                 control;
    struct sockaddr_storage peer;
    socklen_t               peerLen;
    char                    in[2048];
    uint32_t                inAt, inLen;
    char                    reply[REPLY_LINE];
    char                    error[256];
    bool                    dead;
};

static bool fail(tFtp * ftp, const char * format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(ftp->error, sizeof(ftp->error), format, args);
    va_end(args);
    return false;
}

const char * ftp_error(const tFtp * ftp) {
    return ftp->error;
}

// ── Sockets ───────────────────────────────────────────────────────────────────

static bool set_blocking(tSocket s, bool blocking) {
#if defined (_WIN32)
    u_long mode  = blocking ? 0 : 1;

    return ioctlsocket(s, (long)FIONBIO, &mode) == 0;
#else
    int    flags = fcntl(s, F_GETFL, 0);

    return (flags >= 0) && (fcntl(s, F_SETFL, blocking ? (flags & ~O_NONBLOCK) : (flags | O_NONBLOCK)) == 0);
#endif
}

static void set_waits(tSocket s) {
#if defined (_WIN32)
    DWORD          wait = REPLY_SECONDS * 1000;
#else
    struct timeval wait = {.tv_sec = REPLY_SECONDS, .tv_usec = 0};
#endif

    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&wait, sizeof(wait));
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&wait, sizeof(wait));
#if defined (SO_NOSIGPIPE)
    int            on   = 1;

    (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
}

static tSocket connect_to(const struct sockaddr * address, socklen_t length) {
    tSocket s = socket(address->sa_family, SOCK_STREAM, 0);

    if (s == NO_SOCKET) {
        return NO_SOCKET;
    }
    (void)set_blocking(s, false);

    if (connect(s, address, length) != 0) {
        struct pollfd wait   = {.fd = s, .events = POLLOUT};
        int           failed = 1;
        socklen_t     size   = sizeof(failed);

#if defined (_WIN32)
        bool          going  = (WSAGetLastError() == WSAEWOULDBLOCK);
#else
        bool          going  = (errno == EINPROGRESS);
#endif

        if (  !going || (poll(&wait, 1, CONNECT_MS) <= 0)
           || (getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&failed, &size) != 0) || (failed != 0)) {
            close_socket(s);
            return NO_SOCKET;
        }
    }
    (void)set_blocking(s, true);
    set_waits(s);
    return s;
}

static bool send_all(tSocket s, const char * data, size_t length) {
    while (length > 0) {
        long n = (long)send(s, data, (tLength)((length > BLOCK) ? BLOCK : length), MSG_NOSIGNAL);

        if (n <= 0) {
            return false;
        }
        data   += n;
        length -= (size_t)n;
    }
    return true;
}

// ── Commands ──────────────────────────────────────────────────────────────────

static bool read_line(tFtp * ftp, char * line, uint32_t size) {
    uint32_t length = 0;

    for ( ; ;) {
        if (ftp->inAt >= ftp->inLen) {
            long n = (long)recv(ftp->control, ftp->in, sizeof(ftp->in), 0);

            if (n <= 0) {
                ftp->dead = true;
                return fail(ftp, "The instrument stopped answering");
            }
            ftp->inAt  = 0;
            ftp->inLen = (uint32_t)n;
        }
        char c = ftp->in[ftp->inAt++];

        if (c == '\n') {
            line[length] = '\0';
            return true;
        }

        if ((c != '\r') && ((length + 1) < size)) {
            line[length++] = c;
        }
    }
}

// The code of the next reply, 0 when there is none. A reply of several lines ends with its code and a space
static int read_reply(tFtp * ftp) {
    char line[REPLY_LINE];
    int  code = 0;

    if (!read_line(ftp, line, sizeof(line))) {
        return 0;
    }

    if (!isdigit((unsigned char)line[0]) || !isdigit((unsigned char)line[1]) || !isdigit((unsigned char)line[2])) {
        ftp->dead = true;
        (void)fail(ftp, "That is not an FTP server");
        return 0;
    }
    code = atoi(line);

    if (line[3] == '-') {
        char last[5];

        snprintf(last, sizeof(last), "%.3s ", line);

        do {
            if (!read_line(ftp, line, sizeof(line))) {
                return 0;
            }
        } while (strncmp(line, last, 4) != 0);
    }
    snprintf(ftp->reply, sizeof(ftp->reply), "%s", line);
    return code;
}

static int command(tFtp * ftp, const char * verb, const char * argument) {
    char line[FTP_PATH_LEN + 16];
    int  length = 0;

    if (ftp->dead) {
        (void)fail(ftp, "Not connected");
        return 0;
    }

    if ((argument != NULL) && (strpbrk(argument, "\r\n") != NULL)) {   // it would be a second command
        (void)fail(ftp, "A name cannot hold a line break");
        return 0;
    }
    length = snprintf(line, sizeof(line), (argument != NULL) ? "%s %s\r\n" : "%s\r\n", verb, argument);

    if ((length < 0) || ((size_t)length >= sizeof(line))) {
        (void)fail(ftp, "That name is too long");
        return 0;
    }

    if (!send_all(ftp->control, line, (size_t)length)) {
        ftp->dead = true;
        (void)fail(ftp, "The connection was lost");
        return 0;
    }
    return read_reply(ftp);
}

// What was tried, and the server's own words for why not
static bool refused(tFtp * ftp, const char * what) {
    if (!ftp->dead && (ftp->reply[0] != '\0')) {
        const char * why = (strlen(ftp->reply) > 4) ? (ftp->reply + 4) : ftp->reply;

        return fail(ftp, "%s: %.180s", what, why);
    }
    return false;
}

static bool expect(tFtp * ftp, const char * verb, const char * argument, int hundreds, const char * what) {
    int code = command(ftp, verb, argument);

    return (code == 0) ? false : (((code / 100) == hundreds) ? true : refused(ftp, what));
}

// ── Opening ───────────────────────────────────────────────────────────────────

static tSocket find_server(const char * address, tFtp * ftp) {
    struct addrinfo   hints = {0};
    struct addrinfo * found = NULL;
    tSocket           s     = NO_SOCKET;
    char              host[256];
    char *            colon = NULL;
    const char *      port  = FTP_PORT;

    snprintf(host, sizeof(host), "%s", address);
    colon             = strchr(host, ':');

    if ((colon != NULL) && (strchr(colon + 1, ':') == NULL)) {   // "name:port"; two colons are an IPv6 address
        *colon = '\0';
        port   = colon + 1;
    }
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(host, port, &hints, &found) != 0) {
        return NO_SOCKET;
    }

    for (struct addrinfo * a = found; (a != NULL) && (s == NO_SOCKET); a = a->ai_next) {
        s = connect_to(a->ai_addr, (socklen_t)a->ai_addrlen);

        if (s != NO_SOCKET) {
            memcpy(&ftp->peer, a->ai_addr, a->ai_addrlen);
            ftp->peerLen = (socklen_t)a->ai_addrlen;
        }
    }

    freeaddrinfo(found);
    return s;
}

static bool log_in(tFtp * ftp, const char * user, const char * password) {
    int code = read_reply(ftp);

    if ((code / 100) != 2) {
        return (code == 0) ? false : refused(ftp, "Turned away");
    }
    code = command(ftp, "USER", user);

    if ((code / 100) == 3) {
        code = command(ftp, "PASS", password);
    }

    if ((code / 100) != 2) {
        return (code == 0) ? false : fail(ftp, "The name or the password is not right");
    }
    return expect(ftp, "TYPE", "I", 2, "Cannot send files as they are");
}

tFtp * ftp_open(const char * address, const char * user, const char * password, char * error, uint32_t errorLen) {
    tFtp *      ftp     = calloc(1, sizeof(tFtp));

#if defined (_WIN32)
    static bool started = false;
    WSADATA     data;

    if (!started) {
        started = (WSAStartup(MAKEWORD(2, 2), &data) == 0);
    }
#endif

    if (ftp == NULL) {
        snprintf(error, errorLen, "Out of memory");
        return NULL;
    }
    ftp->control = find_server(address, ftp);

    if (ftp->control == NO_SOCKET) {
        snprintf(error, errorLen, "Nothing answers at %.80s", address);
        free(ftp);
        return NULL;
    }

    if (!log_in(ftp, user, password)) {
        snprintf(error, errorLen, "%s", ftp->error);
        ftp_close(ftp);
        return NULL;
    }
    return ftp;
}

void ftp_close(tFtp * ftp) {
    if (ftp == NULL) {
        return;
    }

    if (!ftp->dead) {
        (void)send_all(ftp->control, "QUIT\r\n", 6);
    }
    close_socket(ftp->control);
    free(ftp);
}

bool ftp_alive(tFtp * ftp) {
    return !ftp->dead && ((command(ftp, "NOOP", NULL) / 100) == 2);
}

// ── Transfers ─────────────────────────────────────────────────────────────────

// notes §2: the data goes to the address the commands go to, whatever the reply names
static tSocket open_data(tFtp * ftp) {
    struct sockaddr_storage to   = ftp->peer;
    int                     port = 0;
    int                     code = command(ftp, "EPSV", NULL);

    if (code == 229) {
        const char * at = strstr(ftp->reply, "|||");

        port = (at != NULL) ? atoi(at + 3) : 0;
    } else if ((code != 0) && (command(ftp, "PASV", NULL) == 227)) {
        const char * at = strchr(ftp->reply, '(');
        int          n[6];

        if ((at != NULL) && (sscanf(at, "(%d,%d,%d,%d,%d,%d", &n[0], &n[1], &n[2], &n[3], &n[4], &n[5]) == 6)) {
            port = (n[4] * 256) + n[5];
        }
    }

    if ((port <= 0) || (port > 65535)) {
        (void)fail(ftp, "%s", ftp->dead ? "The connection was lost" : "The instrument opened no way to send files");
        return NO_SOCKET;
    }

    if (to.ss_family == AF_INET6) {
        ((struct sockaddr_in6 *)&to)->sin6_port = htons((uint16_t)port);
    } else {
        ((struct sockaddr_in *)&to)->sin_port = htons((uint16_t)port);
    }
    tSocket s = connect_to((struct sockaddr *)&to, ftp->peerLen);

    if (s == NO_SOCKET) {
        (void)fail(ftp, "The connection for the file did not open");
    }
    return s;
}

static tSocket start_transfer(tFtp * ftp, const char * verb, const char * argument, const char * what) {
    tSocket s = open_data(ftp);

    if ((s != NO_SOCKET) && !expect(ftp, verb, argument, 1, what)) {
        close_socket(s);
        return NO_SOCKET;
    }
    return s;
}

static bool end_transfer(tFtp * ftp, tSocket s, bool moved, const char * what) {
    char why[sizeof(ftp->error)];

    snprintf(why, sizeof(why), "%s", ftp->error);
    close_socket(s);
    int  code = read_reply(ftp);

    if (!moved) {
        return fail(ftp, "%s", why);
    }
    return ((code / 100) == 2) ? true : ((code == 0) ? false : refused(ftp, what));
}

bool ftp_send(tFtp * ftp, const char * localPath, const char * path, tFtpProgress progress, void * context) {
    FILE * file   = fopen(localPath, "rb");
    char * block  = malloc(BLOCK);
    bool   moved  = true;
    bool   result = false;

    if ((file == NULL) || (block == NULL)) {
        (void)fail(ftp, "Cannot read %.180s", localPath);
    } else {
        tSocket s = start_transfer(ftp, "STOR", path, "Not stored");

        if (s != NO_SOCKET) {
            size_t n = BLOCK;

            while (moved && (n == BLOCK)) {      // a short read is the last
                n = fread(block, 1, BLOCK, file);

                if (!send_all(s, block, n)) {
                    moved = fail(ftp, "The connection was lost, or the drive is full");
                } else if ((progress != NULL) && !progress(context, n)) {
                    moved = fail(ftp, "Stopped");
                }
            }

            if (moved && (ferror(file) != 0)) {
                moved = fail(ftp, "Cannot read %.180s", localPath);
            }
            result = end_transfer(ftp, s, moved, "Not stored");
        }
    }

    if (file != NULL) {
        fclose(file);
    }
    free(block);
    return result;
}

bool ftp_fetch(tFtp * ftp, const char * path, const char * localPath, tFtpProgress progress, void * context) {
    char *  block = malloc(BLOCK);
    bool    moved = true;
    tSocket s     = (block != NULL) ? start_transfer(ftp, "RETR", path, "Not read") : NO_SOCKET;
    FILE *  file  = (s != NO_SOCKET) ? fopen(localPath, "wb") : NULL;

    if (s == NO_SOCKET) {
        free(block);
        return false;
    }

    if (file == NULL) {
        moved = fail(ftp, "Cannot write %.180s", localPath);
    }

    while (moved && (file != NULL)) {
        long n = (long)recv(s, block, BLOCK, 0);

        if (n == 0) {
            break;
        }

        if (n < 0) {
            moved = fail(ftp, "The connection was lost");
        } else if (fwrite(block, 1, (size_t)n, file) != (size_t)n) {
            moved = fail(ftp, "Cannot write %.180s", localPath);
        } else if ((progress != NULL) && !progress(context, (uint64_t)n)) {
            moved = fail(ftp, "Stopped");
        }
    }

    if ((file != NULL) && (fclose(file) != 0) && moved) {
        moved = fail(ftp, "Cannot write %.180s", localPath);
    }
    free(block);
    return end_transfer(ftp, s, moved, "Not read");
}

// ── Lists ─────────────────────────────────────────────────────────────────────

// notes §4: "drwxr-xr-x 2 500 500 4096 Dec 28 10:03 A name"
static bool read_entry(char * line, tFtpEntry * entry) {
    char * field[8];
    char * p = line;

    for (int i = 0; i < 8; i++) {
        while (*p == ' ') {
            p++;
        }

        if (*p == '\0') {
            return false;
        }
        field[i] = p;

        while ((*p != ' ') && (*p != '\0')) {
            p++;
        }

        if (*p == '\0') {
            return false;
        }
        *p++     = '\0';                 // the one space after the date: any more belong to the name
    }

    memset(entry, 0, sizeof(*entry));
    entry->folder = (field[0][0] == 'd');
    entry->link   = (field[0][0] == 'l');
    entry->size   = strtoull(field[4], NULL, 10);
    snprintf(entry->date, sizeof(entry->date), "%.3s %.2s %.5s", field[5], field[6], field[7]);

    if (entry->link) {
        char * arrow = strstr(p, " -> ");

        if (arrow != NULL) {
            *arrow = '\0';
        }
    }

    // A name is one step down and nothing else: it becomes part of a path on this computer too
    if ((*p == '\0') || (strlen(p) >= sizeof(entry->name)) || (strcmp(p, ".") == 0) || (strcmp(p, "..") == 0) || (strpbrk(p, "/\\") != NULL)) {
        return false;
    }
    snprintf(entry->name, sizeof(entry->name), "%s", p);
    return true;
}

bool ftp_list(tFtp * ftp, const char * folder, tFtpEntry ** entries, uint32_t * count) {
    tFtpEntry * list   = NULL;
    uint32_t    used = 0, room = 0;
    char        line[REPLY_LINE];
    uint32_t    length = 0;
    bool        moved  = true;
    char *      block  = NULL;

    *entries = NULL;
    *count   = 0;

    if (!expect(ftp, "CWD", folder, 2, "Cannot open the folder")) {
        return false;
    }
    tSocket     s      = start_transfer(ftp, "LIST", "-a", "Cannot list the folder");

    if (s == NO_SOCKET) {
        return false;
    }
    block    = malloc(BLOCK);

    while (moved) {
        long n = (block != NULL) ? (long)recv(s, block, BLOCK, 0) : -1;

        if (n == 0) {
            break;
        }

        if (n < 0) {
            moved = fail(ftp, "The connection was lost");
            break;
        }

        for (long i = 0; i < n; i++) {
            if (block[i] != '\n') {
                if ((block[i] != '\r') && ((length + 1) < sizeof(line))) {
                    line[length++] = block[i];
                }
                continue;
            }
            line[length] = '\0';
            length       = 0;

            if ((used >= room) && (room < ENTRIES_MAX)) {
                tFtpEntry * more = realloc(list, (room + 256) * sizeof(tFtpEntry));

                if (more != NULL) {
                    list  = more;
                    room += 256;
                }
            }

            if (used < room) {
                used += read_entry(line, &list[used]) ? 1 : 0;
            }
        }
    }
    free(block);

    if (!end_transfer(ftp, s, moved, "Cannot list the folder")) {
        free(list);
        return false;
    }
    *entries = list;
    *count   = used;
    return true;
}

// ── The rest ──────────────────────────────────────────────────────────────────

bool ftp_size(tFtp * ftp, const char * path, uint64_t * size) {
    int code = command(ftp, "SIZE", path);

    if (code != 213) {
        return (code == 0) ? false : refused(ftp, "Not found");
    }
    *size = strtoull(ftp->reply + 4, NULL, 10);
    return true;
}

bool ftp_is_folder(tFtp * ftp, const char * path) {
    return (command(ftp, "CWD", path) / 100) == 2;
}

bool ftp_make_folder(tFtp * ftp, const char * path) {
    return expect(ftp, "MKD", path, 2, "Folder not made");
}

bool ftp_delete_file(tFtp * ftp, const char * path) {
    return expect(ftp, "DELE", path, 2, "Not deleted");
}

bool ftp_delete_folder(tFtp * ftp, const char * path) {
    return expect(ftp, "RMD", path, 2, "Folder not deleted");
}

bool ftp_rename(tFtp * ftp, const char * from, const char * to) {
    return expect(ftp, "RNFR", from, 3, "Not renamed") && expect(ftp, "RNTO", to, 2, "Not renamed");
}
