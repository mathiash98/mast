// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// iOS lets no app draw while another one is in front: Metal gives work that comes then back as failed, and a program
// takes that for a graphics card that was lost. So whoever hands work to Metal waits here until the app is back, and the
// app goes only when what was handed over before has reached the graphics card (Apple's "Preparing your Metal app to run in
// the background").
#include <pthread.h>
#include <sys/time.h>
#include <time.h>

static struct {
    pthread_mutex_t lock;
    pthread_cond_t back, gone;
    int away;                  // another app is in front
    int handing, waiting;      // work that is on its way to the graphics card, and threads that wait to hand some over
    int waited;                // how often somebody had to, since the app went
} front = {.lock = PTHREAD_MUTEX_INITIALIZER, .back = PTHREAD_COND_INITIALIZER, .gone = PTHREAD_COND_INITIALIZER};

// Before work is handed over. The app's own first thread never waits: iOS ends an app whose first thread stands still.
static void front_begin(int may_wait) {
    pthread_mutex_lock(&front.lock);
    if (front.away && may_wait) {
        front.waiting++;
        front.waited++;
        while (front.away) pthread_cond_wait(&front.back, &front.lock);
        front.waiting--;
    }
    front.handing++;
    pthread_mutex_unlock(&front.lock);
}
// Once it has reached the graphics card.
static void front_end(void) {
    pthread_mutex_lock(&front.lock);
    if (!--front.handing) pthread_cond_broadcast(&front.gone);
    pthread_mutex_unlock(&front.lock);
}
// The app goes: the work still on its way, after at most so many thousandths of a second.
static int front_leave(int most) {
    struct timeval now;
    gettimeofday(&now, 0);
    long long until = now.tv_sec * 1000000LL + now.tv_usec + most * 1000LL;
    struct timespec at = {(time_t)(until / 1000000), (long)(until % 1000000) * 1000};
    pthread_mutex_lock(&front.lock);
    front.away = 1;
    front.waited = 0;
    while (front.handing && !pthread_cond_timedwait(&front.gone, &front.lock, &at)) {}
    int left = front.handing;
    pthread_mutex_unlock(&front.lock);
    return left;
}
// It is back: how often somebody waited for that.
static int front_return(void) {
    pthread_mutex_lock(&front.lock);
    front.away = 0;
    int waited = front.waited;
    pthread_cond_broadcast(&front.back);
    pthread_mutex_unlock(&front.lock);
    return waited;
}
