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

#include <dirent.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "fileServer.h"
#include "loginStore.h"
#include "misc.h"

#define DEPTH_MAX       32
#define PART            ".part"        // a file on its way, until it is whole
#define TELL_SECONDS    0.1

typedef enum {
    eJobNone = 0,
    eJobConnect,
    eJobDisconnect,
    eJobOpen,
    eJobSend,
    eJobMultisample,
    eJobFetch,
    eJobMakeFolder,
    eJobRename,
    eJobDelete
} eJob;

typedef struct {
    eJob             kind;
    char             a[FTP_PATH_LEN], b[FTP_PATH_LEN], secret[256];
    bool             keep, replace;
    tKorgSamplesWant want;
    char (*names)[FTP_NAME_LEN];
    uint32_t         count;
} tJob;

static pthread_mutex_t gLock       = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  gWork       = PTHREAD_COND_INITIALIZER;
static bool            gRunning    = false;
static tServerState    gState;                       // gLock
static tFtpEntry *     gEntries    = NULL;           // gLock
static uint32_t        gEntryCount = 0;              // gLock
static tJob            gJob;                         // gLock
static char            gProtect[FTP_PATH_LEN];       // set before the first job
static void            (*gChanged)(void) = NULL;
static atomic_bool     gStop;

// The worker's own
static tFtp *          gFtp        = NULL;
static char            gAddress[256], gUser[128], gSecret[256];
static double          gTold       = 0.0;

// ── State ─────────────────────────────────────────────────────────────────────

static void tell_window(void) {
    if (gChanged != NULL) {
        gChanged();
    }
}

static void say(bool failed, const char * format, ...) {
    va_list args;

    va_start(args, format);
    pthread_mutex_lock(&gLock);
    vsnprintf(gState.status, sizeof(gState.status), format, args);
    gState.failed = failed;
    pthread_mutex_unlock(&gLock);
    va_end(args);
    tell_window();
}

void file_server_state(tServerState * state) {
    pthread_mutex_lock(&gLock);
    *state = gState;
    pthread_mutex_unlock(&gLock);
}

tFtpEntry * file_server_entries(uint32_t * count) {
    tFtpEntry * copy = NULL;

    pthread_mutex_lock(&gLock);
    copy   = malloc((gEntryCount + 1) * sizeof(tFtpEntry));
    *count = (copy != NULL) ? gEntryCount : 0;

    if (*count > 0) {
        memcpy(copy, gEntries, gEntryCount * sizeof(tFtpEntry));
    }
    pthread_mutex_unlock(&gLock);
    return copy;
}

void file_server_protect(const char * path) {
    snprintf(gProtect, sizeof(gProtect), "%s", path);
}

static bool within(const char * path, const char * folder) {
    size_t n = strlen(folder);

    return (n > 0) && (strncasecmp(path, folder, n) == 0) && ((path[n] == '\0') || (path[n] == '/'));
}

bool file_server_protected(const char * path) {
    return within(path, gProtect);
}

// notes §8: also what would take the protected folder with it
static bool may_change(const char * path) {
    if (within(path, gProtect) || within(gProtect, path)) {
        say(true, "%s belongs to the instrument and is left alone", gProtect);
        return false;
    }
    return true;
}

void file_server_on_change(void ( *changed )(void)) {
    gChanged = changed;
}

void file_server_stop(void) {
    atomic_store(&gStop, true);
}

static bool stopped(void) {
    return atomic_load(&gStop);
}

static double now(void) {
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + ((double)t.tv_nsec / 1.0e9);
}

static bool on_bytes(void * context, uint64_t bytes) {
    (void)context;
    pthread_mutex_lock(&gLock);
    gState.done += bytes;
    pthread_mutex_unlock(&gLock);

    if ((now() - gTold) > TELL_SECONDS) {
        gTold = now();
        tell_window();
    }
    return !stopped();
}

static void set_total(uint64_t total) {
    pthread_mutex_lock(&gLock);
    gState.done  = 0;
    gState.total = total;
    pthread_mutex_unlock(&gLock);
}

// ── Paths ─────────────────────────────────────────────────────────────────────

static bool join(char out[FTP_PATH_LEN], const char * folder, const char * name) {
    int n = snprintf(out, FTP_PATH_LEN, "%s%s%s", folder, (folder[strlen(folder) - 1] == '/') ? "" : "/", name);

    if ((n < 0) || (n >= FTP_PATH_LEN)) {
        say(true, "That name is too long");
        return false;
    }
    return true;
}

static const char * leaf_of(const char * path) {
    const char * leaf = path;

    for (const char * c = path; *c != '\0'; c++) {
        if (((*c == '/') || (*c == '\\')) && (c[1] != '\0')) {
            leaf = c + 1;
        }
    }

    return leaf;
}

static bool good_name(const char * name) {
    if ((name[0] == '\0') || (strcmp(name, ".") == 0) || (strcmp(name, "..") == 0) || (strpbrk(name, "/\\\r\n") != NULL)) {
        say(true, "That name cannot be used");
        return false;
    }
    return true;
}

static bool no_luck(void) {
    if (stopped()) {
        say(false, "Stopped");
    } else {
        say(true, "%s", ftp_error(gFtp));
    }
    return false;
}

static bool on_instrument(const char * path) {
    uint64_t size = 0;

    return ftp_size(gFtp, path, &size) || ftp_is_folder(gFtp, path);
}

// What a Mac leaves in folders is no use to the instrument
static bool passed_over(const char * name) {
    return (strcmp(name, ".") == 0) || (strcmp(name, "..") == 0) || (strcmp(name, ".DS_Store") == 0) || (strncmp(name, "._", 2) == 0);
}

// ── Sending ───────────────────────────────────────────────────────────────────

static bool look_at(const char * path, struct stat * st) {
#if defined (_WIN32)
    return stat(path, st) == 0;
#else
    return lstat(path, st) == 0;         // a link is not followed: it could lead back up
#endif
}

static uint64_t bytes_in(const char * path, int depth) {
    struct stat     st;
    uint64_t        total = 0;
    DIR *           d     = NULL;
    struct dirent * e     = NULL;

    if (!look_at(path, &st) || (depth > DEPTH_MAX)) {
        return 0;
    }

    if (!S_ISDIR(st.st_mode)) {
        return S_ISREG(st.st_mode) ? (uint64_t)st.st_size : 0;
    }
    d = opendir(path);

    while ((d != NULL) && ((e = readdir(d)) != NULL)) {
        char inner[FTP_PATH_LEN * 2];

        if (!passed_over(e->d_name)) {
            snprintf(inner, sizeof(inner), "%.1500s/%s", path, e->d_name);
            total += bytes_in(inner, depth + 1);
        }
    }

    if (d != NULL) {
        closedir(d);
    }
    return total;
}

// notes §9: under another name until all of it is there
static bool send_file(const char * localPath, const char * path, uint64_t bytes) {
    char     part[FTP_PATH_LEN];
    uint64_t arrived = 0;
    int      n       = snprintf(part, sizeof(part), "%s%s", path, PART);

    if ((n < 0) || ((size_t)n >= sizeof(part))) {
        say(true, "That name is too long");
        return false;
    }

    if (!ftp_send(gFtp, localPath, part, on_bytes, NULL)) {
        (void)no_luck();
        (void)ftp_delete_file(gFtp, part);
        return false;
    }

    if (!ftp_size(gFtp, part, &arrived) || (arrived != bytes)) {
        (void)ftp_delete_file(gFtp, part);
        say(true, "%s did not arrive whole", leaf_of(localPath));
        return false;
    }

    if (ftp_size(gFtp, path, &arrived) && !ftp_delete_file(gFtp, path)) {
        (void)no_luck();
        (void)ftp_delete_file(gFtp, part);
        return false;
    }
    return ftp_rename(gFtp, part, path) || no_luck();
}

static bool send_tree(const char * localPath, const char * folder, uint32_t * files, int depth) {
    struct stat     st;
    char            path[FTP_PATH_LEN];
    bool            sent = true;
    DIR *           d    = NULL;
    struct dirent * e    = NULL;

    if (stopped()) {
        return no_luck();
    }

    if (!look_at(localPath, &st) || (depth > DEPTH_MAX)) {
        say(true, "Cannot read %s", leaf_of(localPath));
        return false;
    }

    if (!join(path, folder, leaf_of(localPath)) || !may_change(path)) {
        return false;
    }

    if (S_ISREG(st.st_mode)) {
        say(false, "Sending %s", leaf_of(localPath));
        (*files)++;
        return send_file(localPath, path, (uint64_t)st.st_size);
    }

    if (!S_ISDIR(st.st_mode)) {
        return true;                     // a link or a device: nothing to send
    }

    if (!ftp_is_folder(gFtp, path) && !ftp_make_folder(gFtp, path)) {
        return no_luck();
    }
    d = opendir(localPath);

    if (d == NULL) {
        say(true, "Cannot read %s", leaf_of(localPath));
        return false;
    }

    while (sent && ((e = readdir(d)) != NULL)) {
        char inner[FTP_PATH_LEN * 2];

        if (!passed_over(e->d_name)) {
            snprintf(inner, sizeof(inner), "%.1500s/%s", localPath, e->d_name);
            sent = send_tree(inner, path, files, depth + 1);
        }
    }
    closedir(d);
    return sent;
}

static bool job_send(const tJob * job, const char * folder) {
    uint32_t files = 0;
    char     path[FTP_PATH_LEN];

    if (!join(path, folder, leaf_of(job->a))) {
        return false;
    }

    if (!job->replace && on_instrument(path)) {
        say(true, "There is a %s here already", leaf_of(job->a));
        return false;
    }
    set_total(bytes_in(job->a, 0));

    if (!send_tree(job->a, folder, &files, 0)) {
        return false;
    }
    say(false, "Sent %s (%u file%s)", leaf_of(job->a), (unsigned)files, (files == 1) ? "" : "s");
    return true;
}

// ── Multisamples ──────────────────────────────────────────────────────────────

static void remove_local(const char * path, int depth) {
    struct stat     st;
    DIR *           d = NULL;
    struct dirent * e = NULL;

    if (!look_at(path, &st) || (depth > DEPTH_MAX)) {
        return;
    }

    if (!S_ISDIR(st.st_mode)) {
        (void)remove(path);
        return;
    }
    d = opendir(path);

    while ((d != NULL) && ((e = readdir(d)) != NULL)) {
        char inner[FTP_PATH_LEN * 2];

        if ((strcmp(e->d_name, ".") != 0) && (strcmp(e->d_name, "..") != 0)) {
            snprintf(inner, sizeof(inner), "%.1500s/%s", path, e->d_name);
            remove_local(inner, depth + 1);
        }
    }

    if (d != NULL) {
        closedir(d);
    }
    (void)rmdir(path);
}

static bool job_multisample(const tJob * job, const char * folder) {
    char             work[FTP_PATH_LEN], one[FTP_PATH_LEN + 64], two[FTP_PATH_LEN + 64], path[FTP_PATH_LEN], other[FTP_PATH_LEN];
    char             file[64];
    tKorgSamplesMade made;
    uint32_t         files = 0;
    bool             done  = false;

    snprintf(file, sizeof(file), "%s.KSC", job->want.name);

    if (!join(path, folder, job->want.name) || !join(other, folder, file) || !may_change(path)) {
        return false;
    }

    if (on_instrument(path) || on_instrument(other)) {
        say(true, "There is a %s here already: give this one another name", job->want.name);
        return false;
    }
    say(false, "Converting %s", leaf_of(job->a));
    snprintf(work, sizeof(work), "%.900sSynthPatchLibEdit-samples-%ld-%ld", synth_temp_dir(), (long)getpid(), (long)time(NULL));

    if (mkdir(work, 0700) != 0) {
        say(true, "The converted files could not be written on this computer");
        return false;
    }

    if (!korg_samples_make(job->a, &job->want, work, &made)) {
        say(true, "%s", made.text);
    } else {
        snprintf(one, sizeof(one), "%s/%s", work, job->want.name);
        snprintf(two, sizeof(two), "%s/%s", work, file);
        set_total(bytes_in(one, 0) + bytes_in(two, 0));
        done = send_tree(one, folder, &files, 0) && send_tree(two, folder, &files, 0);

        if (done) {
            say(false, "Sent %s: %s. Load %s on the instrument", job->want.name, made.text, file);
        }
    }
    remove_local(work, 0);
    return done;
}

// ── Fetching ──────────────────────────────────────────────────────────────────

// notes §10: nothing on this computer is ever written over
static void free_name(char * path, size_t size) {
    struct stat  st;
    char         base[FTP_PATH_LEN * 2];
    const char * leaf = leaf_of(path);
    const char * dot  = strrchr(leaf, '.');
    size_t       stem = (dot != NULL) && (dot != leaf) ? (size_t)(dot - path) : strlen(path);

    snprintf(base, sizeof(base), "%s", path);

    for (int n = 2; (n < 1000) && (stat(path, &st) == 0); n++) {
        snprintf(path, size, "%.*s %d%s", (int)stem, base, n, base + stem);
    }
}

static bool fetch_file(const char * path, const char * localPath) {
    char part[(FTP_PATH_LEN * 2) + 8];

    snprintf(part, sizeof(part), "%s%s", localPath, PART);

    if (!ftp_fetch(gFtp, path, part, on_bytes, NULL)) {
        (void)no_luck();
        (void)remove(part);
        return false;
    }

    if (rename(part, localPath) != 0) {
        say(true, "Cannot write %s", leaf_of(localPath));
        (void)remove(part);
        return false;
    }
    return true;
}

static bool fetch_tree(const char * folder, const tFtpEntry * entry, const char * localFolder, uint32_t * files, int depth) {
    char        path[FTP_PATH_LEN];
    char        localPath[FTP_PATH_LEN * 2];
    tFtpEntry * inner   = NULL;
    uint32_t    count   = 0;
    bool        fetched = true;

    if (stopped()) {
        return no_luck();
    }

    if (entry->link || (depth > DEPTH_MAX)) {
        return true;
    }

    if (!join(path, folder, entry->name)) {
        return false;
    }

    if ((strlen(localFolder) + strlen(entry->name) + 16) >= sizeof(localPath)) {
        say(true, "That name is too long");
        return false;
    }
    snprintf(localPath, sizeof(localPath), "%s/%s", localFolder, entry->name);
    free_name(localPath, sizeof(localPath));

    if (!entry->folder) {
        say(false, "Fetching %s", entry->name);
        (*files)++;
        return fetch_file(path, localPath);
    }

    if (mkdir(localPath, 0755) != 0) {
        say(true, "Cannot write %s", leaf_of(localPath));
        return false;
    }

    if (!ftp_list(gFtp, path, &inner, &count)) {
        return no_luck();
    }

    for (uint32_t i = 0; fetched && (i < count); i++) {
        if (inner[i].folder == false) {
            pthread_mutex_lock(&gLock);
            gState.total += inner[i].size;
            pthread_mutex_unlock(&gLock);
        }
    }

    for (uint32_t i = 0; fetched && (i < count); i++) {
        fetched = fetch_tree(path, &inner[i], localPath, files, depth + 1);
    }

    free(inner);
    return fetched;
}

// The listed entry of that name, from a fresh list: what is on the screen may be old
static bool find_entry(const tFtpEntry * list, uint32_t count, const char * name, tFtpEntry * found) {
    for (uint32_t i = 0; i < count; i++) {
        if (strcmp(list[i].name, name) == 0) {
            *found = list[i];
            return true;
        }
    }

    say(true, "%s is no longer there", name);
    return false;
}

static bool job_fetch(const tJob * job, const char * folder) {
    tFtpEntry * list    = NULL;
    uint32_t    count = 0, files = 0;
    bool        fetched = ftp_list(gFtp, folder, &list, &count) || no_luck();

    set_total(0);

    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t i = 0; fetched && (i < job->count); i++) {
            tFtpEntry e;

            fetched = find_entry(list, count, job->names[i], &e);

            if (fetched && (pass == 0) && !e.folder) {
                pthread_mutex_lock(&gLock);
                gState.total += e.size;
                pthread_mutex_unlock(&gLock);
            } else if (fetched && (pass == 1)) {
                fetched = fetch_tree(folder, &e, job->a, &files, 0);
            }
        }
    }

    free(list);

    if (fetched) {
        say(false, "Fetched %u file%s into %s", (unsigned)files, (files == 1) ? "" : "s", leaf_of(job->a));
    }
    return fetched;
}

// ── Deleting ──────────────────────────────────────────────────────────────────

static bool delete_tree(const char * folder, const tFtpEntry * entry, uint32_t * files, int depth) {
    char        path[FTP_PATH_LEN];
    tFtpEntry * inner   = NULL;
    uint32_t    count   = 0;
    bool        deleted = true;

    if (stopped()) {
        return no_luck();
    }

    if (!join(path, folder, entry->name) || !may_change(path)) {
        return false;
    }

    if (!entry->folder) {                // a link goes, what it leads to stays
        say(false, "Deleting %s", entry->name);
        (*files)++;
        return ftp_delete_file(gFtp, path) || no_luck();
    }

    if (depth > DEPTH_MAX) {
        say(true, "The folders go too deep");
        return false;
    }

    if (!ftp_list(gFtp, path, &inner, &count)) {
        return no_luck();
    }

    for (uint32_t i = 0; deleted && (i < count); i++) {
        deleted = delete_tree(path, &inner[i], files, depth + 1);
    }

    free(inner);
    return deleted && ((ftp_is_folder(gFtp, "/") && ftp_delete_folder(gFtp, path)) || no_luck());
}

static bool job_delete(const tJob * job, const char * folder) {
    tFtpEntry * list    = NULL;
    uint32_t    count = 0, files = 0;
    bool        deleted = ftp_list(gFtp, folder, &list, &count) || no_luck();

    for (uint32_t i = 0; deleted && (i < job->count); i++) {
        tFtpEntry e;

        deleted = find_entry(list, count, job->names[i], &e) && delete_tree(folder, &e, &files, 0);
    }

    free(list);

    if (deleted) {
        say(false, "Deleted %u item%s", (unsigned)job->count, (job->count == 1) ? "" : "s");
    }
    return deleted;
}

// ── Folders ───────────────────────────────────────────────────────────────────

static int folders_first(const void * a, const void * b) {
    const tFtpEntry * x = a;
    const tFtpEntry * y = b;

    return (x->folder != y->folder) ? (x->folder ? -1 : 1) : strcasecmp(x->name, y->name);
}

static void show_list(const char * folder, tFtpEntry * list, uint32_t count) {
    if (count > 0) {
        qsort(list, count, sizeof(tFtpEntry), folders_first);
    }
    pthread_mutex_lock(&gLock);
    free(gEntries);
    gEntries    = list;
    gEntryCount = count;
    snprintf(gState.folder, sizeof(gState.folder), "%s", folder);
    gState.serial++;
    pthread_mutex_unlock(&gLock);
}

static bool open_folder(const char * folder) {
    tFtpEntry * list  = NULL;
    uint32_t    count = 0;

    if (!ftp_list(gFtp, folder, &list, &count)) {
        return no_luck();
    }
    show_list(folder, list, count);
    return true;
}

static bool job_make_folder(const tJob * job, const char * folder) {
    char path[FTP_PATH_LEN];

    if (!good_name(job->a) || !join(path, folder, job->a) || !may_change(path)) {
        return false;
    }

    if (on_instrument(path)) {
        say(true, "There is a %s here already", job->a);
        return false;
    }

    if (!ftp_make_folder(gFtp, path)) {
        return no_luck();
    }
    say(false, "Made the folder %s", job->a);
    return true;
}

static bool job_rename(const tJob * job, const char * folder) {
    char from[FTP_PATH_LEN], to[FTP_PATH_LEN];

    if (!good_name(job->b) || !join(from, folder, job->a) || !join(to, folder, job->b) || !may_change(from) || !may_change(to)) {
        return false;
    }

    if (on_instrument(to)) {             // the server would write over it without a word
        say(true, "There is a %s here already", job->b);
        return false;
    }

    if (!ftp_rename(gFtp, from, to)) {
        return no_luck();
    }
    say(false, "Renamed to %s", job->b);
    return true;
}

// ── Connecting ────────────────────────────────────────────────────────────────

static void drop(void) {
    ftp_close(gFtp);
    gFtp             = NULL;
    show_list("/", NULL, 0);
    pthread_mutex_lock(&gLock);
    gState.connected = false;
    pthread_mutex_unlock(&gLock);
}

static bool job_connect(tJob * job) {
    char error[320] = "";
    bool typed      = (job->secret[0] != '\0');

    drop();
    say(false, "Connecting to %s", job->a);
    snprintf(gAddress, sizeof(gAddress), "%.255s", job->a);
    snprintf(gUser, sizeof(gUser), "%.127s", job->b);
    snprintf(gSecret, sizeof(gSecret), "%s", job->secret);

    // notes §5, §6: what was typed, else the kept one, else ~/.netrc
    if (  !typed && ((gUser[0] == '\0') || !login_store_get(gAddress, gUser, gSecret, sizeof(gSecret)))
       && !login_netrc(gAddress, gUser, sizeof(gUser), gSecret, sizeof(gSecret))) {
        say(true, "Type the name and password set on the instrument");
        return false;
    }
    gFtp             = ftp_open(gAddress, gUser, gSecret, error, sizeof(error));

    if (gFtp == NULL) {
        say(true, "%s", error);
        return false;
    }
    pthread_mutex_lock(&gLock);
    gState.connected = true;
    snprintf(gState.user, sizeof(gState.user), "%s", gUser);
    pthread_mutex_unlock(&gLock);

    if (!open_folder("/")) {
        return false;
    }

    if ((gEntryCount == 1) && gEntries[0].folder) {   // one drive: straight into it
        char only[FTP_PATH_LEN];

        if (join(only, "/", gEntries[0].name) && !open_folder(only)) {
            return false;
        }
    }
    say(false, "Connected");

    if (typed && job->keep) {
        say(false, "Connected%s", login_store_set(gAddress, gUser, gSecret) ? ", and the password is kept in the Keychain" : ". The Keychain did not take the password");
    }
    return true;
}

// The instrument hangs up when nothing is asked for a while
static bool still_there(void) {
    char error[320] = "";

    if ((gFtp != NULL) && ftp_alive(gFtp)) {
        return true;
    }

    if (gFtp != NULL) {
        ftp_close(gFtp);
        gFtp = ftp_open(gAddress, gUser, gSecret, error, sizeof(error));
    }

    if (gFtp == NULL) {
        drop();
        say(true, "%s", (error[0] != '\0') ? error : "Not connected");
        return false;
    }
    return true;
}

// ── The worker ────────────────────────────────────────────────────────────────

static void do_job(tJob * job) {
    char         folder[FTP_PATH_LEN];
    tServerState after;
    bool         done    = false;
    bool         changes = true;

    if (job->kind == eJobConnect) {
        (void)job_connect(job);
        return;
    }

    if (job->kind == eJobDisconnect) {
        drop();
        memset(gSecret, 0, sizeof(gSecret));
        say(false, "Not connected");
        return;
    }

    if (!still_there()) {
        return;
    }
    pthread_mutex_lock(&gLock);
    snprintf(folder, sizeof(folder), "%s", gState.folder);
    pthread_mutex_unlock(&gLock);

    switch (job->kind) {
        case eJobOpen:
            changes = false;
            done    = open_folder(job->a);

            if (done) {
                say(false, "%s", "");
            }
            break;

        case eJobSend:
            done    = job_send(job, folder);
            break;

        case eJobMultisample:
            done    = job_multisample(job, folder);
            break;

        case eJobFetch:
            changes = false;
            done    = job_fetch(job, folder);
            break;

        case eJobMakeFolder:
            done    = job_make_folder(job, folder);
            break;

        case eJobRename:
            done    = job_rename(job, folder);
            break;

        case eJobDelete:
            done    = job_delete(job, folder);
            break;

        case eJobNone:
        case eJobConnect:
        case eJobDisconnect:
        default:
            break;
    }
    (void)done;

    if (changes) {                       // even after a failure: part of it may have happened
        file_server_state(&after);

        if (still_there() && open_folder(folder)) {
            say(after.failed, "%s", after.status);
        }
    }
}

static void * worker(void * unused) {
    (void)unused;

    for ( ; ;) {
        tJob job;

        pthread_mutex_lock(&gLock);

        while (gJob.kind == eJobNone) {
            pthread_cond_wait(&gWork, &gLock);
        }
        job          = gJob;
        memset(&gJob, 0, sizeof(gJob));
        pthread_mutex_unlock(&gLock);

        do_job(&job);
        free(job.names);
        memset(&job, 0, sizeof(job));

        pthread_mutex_lock(&gLock);
        gState.busy  = false;
        gState.done  = 0;
        gState.total = 0;
        pthread_mutex_unlock(&gLock);
        tell_window();
    }

    return NULL;
}

static bool give(tJob * job) {
    bool taken = false;

    pthread_mutex_lock(&gLock);

    if (!gRunning) {
        pthread_t thread;

        gRunning = (pthread_create(&thread, NULL, worker, NULL) == 0);

        if (gRunning) {
            pthread_detach(thread);
        }
    }

    if (gRunning && !gState.busy) {
        atomic_store(&gStop, false);
        gJob        = *job;
        gState.busy = true;
        taken       = true;
        pthread_cond_signal(&gWork);
    }
    pthread_mutex_unlock(&gLock);

    if (!taken) {
        free(job->names);
    }
    memset(job->secret, 0, sizeof(job->secret));
    return taken;
}

static bool give_paths(eJob kind, const char * a, const char * b) {
    tJob job = {.kind = kind};

    if ((strlen(a) >= sizeof(job.a)) || (strlen(b) >= sizeof(job.b))) {
        return false;
    }
    snprintf(job.a, sizeof(job.a), "%s", a);
    snprintf(job.b, sizeof(job.b), "%s", b);
    return give(&job);
}

static bool give_names(eJob kind, const char(*names)[FTP_NAME_LEN], uint32_t count, const char * a) {
    tJob job = {.kind = kind, .count = count};

    if ((count == 0) || (strlen(a) >= sizeof(job.a)) || ((job.names = malloc(count * sizeof(*names))) == NULL)) {
        return false;
    }
    memcpy(job.names, names, count * sizeof(*names));
    snprintf(job.a, sizeof(job.a), "%s", a);
    return give(&job);
}

bool file_server_connect(const char * address, const char * user, const char * password, bool keep) {
    tJob job = {.kind = eJobConnect, .keep = keep};

    snprintf(job.a, sizeof(job.a), "%s", address);
    snprintf(job.b, sizeof(job.b), "%s", user);
    snprintf(job.secret, sizeof(job.secret), "%s", password);
    return give(&job);
}

void file_server_disconnect(void) {
    (void)give_paths(eJobDisconnect, "", "");
}

bool file_server_open(const char * folder) {
    return give_paths(eJobOpen, folder, "");
}

bool file_server_open_named(const char * name) {
    tServerState now_open;
    char         path[FTP_PATH_LEN];

    file_server_state(&now_open);
    return join(path, now_open.folder, name) && file_server_open(path);
}

bool file_server_up(void) {
    tServerState now_open;
    char *       slash = NULL;

    file_server_state(&now_open);
    slash                                     = strrchr(now_open.folder, '/');

    if ((slash == NULL) || (strcmp(now_open.folder, "/") == 0)) {
        return false;
    }
    slash[(slash == now_open.folder) ? 1 : 0] = '\0';
    return file_server_open(now_open.folder);
}

bool file_server_send(const char * localPath, bool replace) {
    tJob job = {.kind = eJobSend, .replace = replace};

    if (strlen(localPath) >= sizeof(job.a)) {
        return false;
    }
    snprintf(job.a, sizeof(job.a), "%s", localPath);
    return give(&job);
}

bool file_server_send_multisample(const char * localPath, const tKorgSamplesWant * want) {
    tJob job = {.kind = eJobMultisample, .want = *want};

    if (strlen(localPath) >= sizeof(job.a)) {
        return false;
    }
    snprintf(job.a, sizeof(job.a), "%s", localPath);
    return give(&job);
}

bool file_server_fetch(const char(*names)[FTP_NAME_LEN], uint32_t count, const char * localFolder) {
    return give_names(eJobFetch, names, count, localFolder);
}

bool file_server_make_folder(const char * name) {
    return give_paths(eJobMakeFolder, name, "");
}

bool file_server_rename(const char * from, const char * to) {
    return give_paths(eJobRename, from, to);
}

bool file_server_delete(const char(*names)[FTP_NAME_LEN], uint32_t count) {
    return give_names(eJobDelete, names, count, "");
}
