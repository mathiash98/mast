// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The certificates that a chain lacks between a server's and its root: they are fetched from where the certificates say that their issuers
// are, RFC 5280, 4.2.2.1, as Windows does for servers that forget to send them. And what that needs, the reading of DER and of an http address.
// For host/secure.c, and for bridges/net/wire.mm, which has it in a namespace of its own and in C++.
#pragma once
#include <Security/Security.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

typedef struct { uint32_t tag; const uint8_t *at, *end, *start; } der;   // `end` is also where the next one begins
static int next(const uint8_t *p, const uint8_t *end, der *d) {
    if (end - p < 2) return 0;
    d->start = p;
    d->tag = *p++;
    size_t n = *p++;
    if (n & 0x80) {
        int k = n & 0x7F;
        if (k == 0 || k > 4 || end - p < k) return 0;
        for (n = 0; k; k--) n = n << 8 | *p++;
    }
    if ((size_t)(end - p) < n) return 0;
    d->at = p;
    d->end = p + n;
    return 1;
}
static int is(der d, const char *oid, size_t n) { return d.tag == 6 && (size_t)(d.end - d.at) == n && !memcmp(d.at, oid, n); }
// The parts of a certificate that this needs: its number, and its extensions.
static int parts(const uint8_t *p, const uint8_t *end, der *number, der *extensions) {
    der d, e;
    if (!next(p, end, &d) || !next(d.at, d.end, &d) || !next(d.at, d.end, number)) return 0;
    if (number->tag == 0xA0 && !next(number->end, d.end, number)) return 0;
    extensions->tag = 0;
    for (p = number->end; next(p, d.end, &e); p = e.end) if (e.tag == 0xA3) return next(e.at, e.end, extensions);
    return 1;
}
// The value of an extension of a list of them.
static int extension(der list, const char *oid, size_t n, der *value) {
    der e, name;
    if (!list.tag) return 0;
    for (const uint8_t *p = list.at; next(p, list.end, &e); p = e.end) {
        if (!next(e.at, e.end, &name) || !is(name, oid, n)) continue;
        if (!next(name.end, e.end, value)) return 0;
        if (value->tag == 1 && !next(value->end, e.end, value)) return 0;
        return next(value->at, value->end, value);
    }
    return 0;
}
static int64_t now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static int ready(int fd, short what, int64_t until) {
    struct pollfd p = { fd, what, 0 };
    int64_t left = until - now();
    int r;
    while ((r = left > 0 ? poll(&p, 1, (int)left) : 0) < 0 && errno == EINTR) left = until - now();
    return r > 0;
}
// The body that an address gives, at most 32 MB within 10 seconds, or NULL. No other address is followed.
static uint8_t *fetch(const char *address, size_t *size) {
    char host[256], ask[2048];
    // The address is a stranger's, and a line's end in it would begin a request of the stranger's own.
    for (const char *c = address; *c; c++) if (*c <= ' ' || *c > '~') return NULL;
    const char *path = strchr(address + 7, '/'), *port = "80";
    size_t n = path ? (size_t)(path - address - 7) : strlen(address + 7);
    if (!n || n >= sizeof host) return NULL;
    memcpy(host, address + 7, n);
    host[n] = 0;
    int m = snprintf(ask, sizeof ask, "GET %s HTTP/1.0\r\nHost: %s\r\nAccept: */*\r\nConnection: close\r\n\r\n", path ? path : "/", host);
    if (m <= 0 || m >= (int)sizeof ask) return NULL;
    char *colon = strchr(host, ':');
    if (colon) { *colon = 0; port = colon + 1; }
    struct addrinfo want, *list;
    memset(&want, 0, sizeof want);
    want.ai_socktype = SOCK_STREAM;
    want.ai_flags = AI_ADDRCONFIG;
    if (getaddrinfo(host, port, &want, &list)) return NULL;
    int64_t until = now() + 10000;
    int fd = -1;
    for (struct addrinfo *a = list; a && fd < 0; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
        int yes = 1, bad = 0;
        socklen_t k = sizeof bad;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
        fcntl(fd, F_SETFL, O_NONBLOCK);
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        if (connect(fd, a->ai_addr, a->ai_addrlen) && (errno != EINPROGRESS || !ready(fd, POLLOUT, a->ai_next ? now() + 3000 : until)
            || getsockopt(fd, SOL_SOCKET, SO_ERROR, &bad, &k) || bad)) { close(fd); fd = -1; }
    }
    freeaddrinfo(list);
    if (fd < 0) return NULL;
    uint8_t *b = NULL;
    size_t have = 0, room = 0;
    int good = ready(fd, POLLOUT, until) && write(fd, ask, (size_t)m) == m;
    while (good) {
        if (have == room) {
            uint8_t *more = room >= 32u << 20 ? NULL : (uint8_t *)realloc(b, room = room ? 2 * room : 65536);
            if (!more) { good = 0; break; }
            b = more;
        }
        ssize_t r = read(fd, b + have, room - have);
        if (r == 0) break;
        if (r > 0) have += (size_t)r;
        else if (errno != EINTR && (errno != EAGAIN || !ready(fd, POLLIN, until))) good = 0;
    }
    close(fd);
    uint8_t *body = good && have > 16 && !memcmp(b, "HTTP/1.", 7) && !memcmp(b + 8, " 200", 4) ? (uint8_t *)memmem(b, have, "\r\n\r\n", 4) : NULL;
    if (!body) { free(b); return NULL; }
    *size = have - (size_t)(body + 4 - b);
    memmove(b, body + 4, *size);
    return b;
}
// What was fetched, lists and certificates.
static struct fetched { char *address; uint8_t *body; size_t size; } kept[16];
static unsigned turn;
static pthread_mutex_t lists = PTHREAD_MUTEX_INITIALIZER;
static void keep(const char *address, uint8_t *body, size_t size) {
    pthread_mutex_lock(&lists);
    unsigned i = turn++ % 16;
    free(kept[i].address);
    free(kept[i].body);
    kept[i].address = strdup(address);
    kept[i].body = body;
    kept[i].size = size;
    pthread_mutex_unlock(&lists);
}
static int is_issuer(SecCertificateRef above, SecCertificateRef c) {
    CFDataRef a = SecCertificateCopyNormalizedSubjectSequence(above), b = SecCertificateCopyNormalizedIssuerSequence(c);
    int r = a && b && CFEqual(a, b);
    if (a) CFRelease(a);
    if (b) CFRelease(b);
    return r;
}
// What such a place gives: a certificate, or a "certs-only" message of RFC 5652, the .p7c files, with the issuer of `c` among them.
static SecCertificateRef certificate_in(CFDataRef d, SecCertificateRef c) {
    SecCertificateRef r = SecCertificateCreateWithData(NULL, d);
    if (r) return r;
    der all, kind, part, one;
    const uint8_t *p = CFDataGetBytePtr(d);
    if (!next(p, p + CFDataGetLength(d), &all) || !next(all.at, all.end, &kind) || !is(kind, "\x2A\x86\x48\x86\xF7\x0D\x01\x07\x02", 9)
        || !next(kind.end, all.end, &part) || part.tag != 0xA0 || !next(part.at, part.end, &all) || !next(all.at, all.end, &part)) return NULL;
    // Its version, the hashes and the content come before the certificates.
    for (int i = 0; i < 3; i++) if (!next(part.end, all.end, &part)) return NULL;
    if (part.tag != 0xA0) return NULL;
    for (p = part.at; !r && next(p, part.end, &one); p = one.end) {
        CFDataRef each = CFDataCreate(NULL, one.start, one.end - one.start);
        r = SecCertificateCreateWithData(NULL, each);
        CFRelease(each);
        if (r && !is_issuer(r, c)) { CFRelease(r); r = NULL; }
    }
    return r;
}
// The certificate of the one that issued another, from the place that authorityInfoAccess names, or NULL.
static SecCertificateRef issuer_of(SecCertificateRef c) {
    char address[1024];
    der number, extensions, places, one, name, uri;
    CFDataRef d = SecCertificateCopyData(c), found = NULL;
    const uint8_t *p = CFDataGetBytePtr(d);
    *address = 0;
    if (parts(p, p + CFDataGetLength(d), &number, &extensions) && extension(extensions, "\x2B\x06\x01\x05\x05\x07\x01\x01", 8, &places))
        for (p = places.at; !*address && next(p, places.end, &one); p = one.end) {
            if (!next(one.at, one.end, &name) || !is(name, "\x2B\x06\x01\x05\x05\x07\x30\x02", 8) || !next(name.end, one.end, &uri)) continue;
            size_t n = (size_t)(uri.end - uri.at);
            if (uri.tag == 0x86 && n > 7 && n < sizeof address && !memcmp(uri.at, "http://", 7)) { memcpy(address, uri.at, n); address[n] = 0; }
        }
    CFRelease(d);
    if (!*address) return NULL;
    pthread_mutex_lock(&lists);
    for (int i = 0; i < 16 && !found; i++) if (kept[i].address && !strcmp(kept[i].address, address)) found = CFDataCreate(NULL, kept[i].body, (CFIndex)kept[i].size);
    pthread_mutex_unlock(&lists);
    uint8_t *body = NULL;
    size_t size;
    if (!found && (body = fetch(address, &size))) found = CFDataCreate(NULL, body, (CFIndex)size);
    SecCertificateRef r = found ? certificate_in(found, c) : NULL;
    if (r && body) keep(address, body, size); else free(body);
    if (found) CFRelease(found);
    return r;
}
// Fetches the issuers that a chain lacks at its end, which the Mac doesn't, and gives it a new trust with them. What they
// are worth is judged as if they had come along. `policy` is one or an array of them.
static void complete(SecTrustRef *trust, CFMutableArrayRef list, CFTypeRef policy) {
    for (int i = 0; i < 4; i++) {
        CFErrorRef why = NULL;
        bool good = SecTrustEvaluateWithError(*trust, &why);
        if (why) CFRelease(why);
        CFArrayRef chain = good ? NULL : SecTrustCopyCertificateChain(*trust);
        if (!chain) return;
        SecCertificateRef last = (SecCertificateRef)CFArrayGetValueAtIndex(chain, CFArrayGetCount(chain) - 1), above = NULL;
        if (!is_issuer(last, last)) above = issuer_of(last);
        CFRelease(chain);
        if (!above) return;
        CFArrayAppendValue(list, above);
        CFRelease(above);
        SecTrustRef t = NULL;
        if (SecTrustCreateWithCertificates(list, policy, &t)) return;
        CFRelease(*trust);
        *trust = t;
    }
}
