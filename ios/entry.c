// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What host/entry.s is on the Mac: runs one Windows program. iOS gives an app one process, so the program runs on threads of
// the app's, and its end isn't the process's: whoever started it gets its exit code. Its memory and the runtime's state stay
// as they are, and a thread that it left goes on until it next wants the runtime's lock. So an app runs one program until
// it is opened again.

#include "ios.h"
#include "jit.h"

#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

extern uint64_t mast_start(uint64_t count, uint64_t arguments, uint64_t environment), mast_own_places(void), mast_runtime_lock(void);
extern void mast_tape_start(uint64_t *arguments);
extern char **environ;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int began, ended, code;
static const char *given[64];
static uint64_t count;

// The runtime ends the program: ios/build.sh gives it this for _exit. The thread has the runtime's lock and keeps it, so no
// other one of the program's gets into the runtime again.
void mast_ios_exit(int status) {
    pthread_mutex_lock(&lock);
    if (!ended) { ended = 1; code = status; }
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
    pthread_exit(0);
}

// iOS doesn't give a thread the memory ordering of x86, as host/entry.s asks for it: see ios/jit.c.
static void *guest(void *unused) {
    uint64_t arguments[] = {count, (uint64_t)given, (uint64_t)environ};
    mast_tape_start(arguments);
    mast_runtime_lock();
    mast_start(arguments[0], arguments[1], arguments[2]);
    mast_ios_exit(126);
    return unused;
}

// The empty folders of the system's, which don't come along when an app is signed: in the container, over the others.
static void make_folders(const char *container, const char *resources) {
    char path[2048], line[1024];
    snprintf(path, sizeof path, "%s/folders", resources);
    FILE *f = fopen(path, "r");
    if (!f) return;
    mkdir(container, 0700);
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!*line) continue;
        size_t start = strlen(container) + 1;
        if (start + strlen(line) >= sizeof path) continue;
        snprintf(path, sizeof path, "%s/%s", container, line);
        for (char *p = path + start; *p; p++) if (*p == '/') { *p = 0; mkdir(path, 0700); *p = '/'; }
        mkdir(path, 0700);
    }
    fclose(f);
}

static int translating = 1;
void mast_ios_translate(int on) { translating = on; }

int mast_ios_run(const char *container, const char *resources, const char *program, int more, const char *const *arguments, int *status) {
    if (more < 0 || more > 57) return EINVAL;
    pthread_mutex_lock(&lock);
    int no = began;
    began = 1;
    pthread_mutex_unlock(&lock);
    if (no) return EBUSY;
    // Without places the runtime would take the Mac's.
    if (!mast_own_places()) return ENOMEM;
    if (translating && !mast_ios_get_jit()) {
        char budget[24];
        snprintf(budget, sizeof budget, "%u", mast_ios_code_budget());
        unsetenv("MAST_INTERPRET");
        setenv("MAST_CODE_CACHE", budget, 1);
        // Code isn't kept for a program's next start: `crossing` in ios/jit.c changes it, to jumps that hold for this one alone.
        setenv("MAST_TRANSLATIONS", "/dev/null", 1);
    } else setenv("MAST_INTERPRET", "1", 1);
    make_folders(container, resources);
    given[count++] = "mast-host";
    given[count++] = container;
    given[count++] = resources;
    given[count++] = program;
    given[count++] = "";  // the folder that it starts in: the program's own
    given[count++] = "-"; // no pipe for the exit code
    for (int i = 0; i < more; i++) given[count++] = arguments[i];
    pthread_attr_t a;
    pthread_t thread;
    pthread_attr_init(&a);
    // The runtime's frames are large, see host/entry.s.
    pthread_attr_setstacksize(&a, 0x4000000);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    int error = pthread_create(&thread, &a, guest, 0);
    pthread_attr_destroy(&a);
    if (error) return error;
    pthread_mutex_lock(&lock);
    while (!ended) pthread_cond_wait(&changed, &lock);
    *status = code;
    pthread_mutex_unlock(&lock);
    return 0;
}
