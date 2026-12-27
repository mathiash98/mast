// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The TCP and UDP sockets that a process of the user's has open, for GetExtendedTcpTable and its kin: what the Mac's libproc
// tells of its descriptors. The runtime asks for the processes of its own container only. And the Mac's network as the IP Helper
// describes it: its interfaces, and what is set for them.

#include <arpa/inet.h>
#include <errno.h>
#include <ifaddrs.h>
#include <libproc.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include <SystemConfiguration/SCDynamicStoreCopyDHCPInfo.h>
#include <sys/proc_info.h>
#include <sys/socket.h>
#include <unistd.h>

/// One socket. Ports are in the order of the network, in the low 16 bits, and the state is one of MIB_TCP_STATE.
typedef struct { uint32_t owner, family, state, local_port, remote_port, scope; uint8_t local[16], remote[16]; } Row;

/// The Mac's states of TCP as those of Windows' tables.
static const uint32_t states[] = {
    [TSI_S_CLOSED] = 1, [TSI_S_LISTEN] = 2, [TSI_S_SYN_SENT] = 3, [TSI_S_SYN_RECEIVED] = 4, [TSI_S_ESTABLISHED] = 5, [TSI_S__CLOSE_WAIT] = 8,
    [TSI_S_FIN_WAIT_1] = 6, [TSI_S_CLOSING] = 9, [TSI_S_LAST_ACK] = 10, [TSI_S_FIN_WAIT_2] = 7, [TSI_S_TIME_WAIT] = 11,
};

/// Writes up to `most` rows for the TCP sockets of a process, or its UDP ones, and says how many.
uint64_t mast_sockets(uint64_t process, uint64_t udp, Row *rows, uint64_t most) {
    int size = proc_pidinfo((int)process, PROC_PIDLISTFDS, 0, NULL, 0);
    if (size <= 0) return 0;
    // Room for a few that open meanwhile.
    size += 32 * PROC_PIDLISTFD_SIZE;
    struct proc_fdinfo *list = malloc(size);
    if (!list) return 0;
    size = proc_pidinfo((int)process, PROC_PIDLISTFDS, 0, list, size);
    uint64_t n = 0;
    for (int i = 0; i < size / (int)PROC_PIDLISTFD_SIZE && n < most; i++) {
        struct socket_fdinfo f;
        if (list[i].proc_fdtype != PROX_FDTYPE_SOCKET) continue;
        if (proc_pidfdinfo((int)process, list[i].proc_fd, PROC_PIDFDSOCKETINFO, &f, sizeof f) < (int)sizeof f) continue;
        const struct socket_info *k = &f.psi;
        if (udp ? k->soi_kind != SOCKINFO_IN || k->soi_protocol != IPPROTO_UDP : k->soi_kind != SOCKINFO_TCP) continue;
        const struct in_sockinfo *a = udp ? &k->soi_proto.pri_in : &k->soi_proto.pri_tcp.tcpsi_ini;
        // A socket without a port is in no table.
        if (!a->insi_lport) continue;
        Row *r = &rows[n++];
        memset(r, 0, sizeof *r);
        r->local_port = (uint16_t)a->insi_lport;
        r->remote_port = (uint16_t)a->insi_fport;
        if (!udp) { int s = k->soi_proto.pri_tcp.tcpsi_state; r->state = s >= 0 && s < (int)(sizeof states / sizeof *states) ? states[s] : 1; }
        if (a->insi_vflag & INI_IPV4) {
            r->family = 2;
            memcpy(r->local, &a->insi_laddr.ina_46.i46a_addr4, 4);
            memcpy(r->remote, &a->insi_faddr.ina_46.i46a_addr4, 4);
        } else {
            r->family = 23;
            memcpy(r->local, &a->insi_laddr.ina_6, 16);
            memcpy(r->remote, &a->insi_faddr.ina_6, 16);
        }
    }
    free(list);
    return n;
}

int64_t mast_offline(void);
// getifaddrs. Without a network all but the Mac's own loopback is there and down, without addresses.
int64_t mast_interfaces(struct ifaddrs **list) {
    int r = getifaddrs(list);
    if (r || !mast_offline()) return r;
    for (struct ifaddrs *i = *list, *before = NULL; i; i = i->ifa_next) {
        int own = (i->ifa_flags & IFF_LOOPBACK) != 0;
        if (!own) i->ifa_flags &= ~(unsigned)(IFF_UP | IFF_RUNNING);
        // They are one piece of memory, which freeifaddrs frees by the first.
        if (!own && before && i->ifa_addr && i->ifa_addr->sa_family != AF_LINK) before->ifa_next = i->ifa_next; else before = i;
    }
    return 0;
}

/// A fact of the network that getifaddrs doesn't tell, of the interface with an index: a server of names, the way out, the server of
/// DHCP, each an address of the host's form; or the lease of DHCP, the seconds since 1970 when it began and when it ends.
typedef struct { uint32_t index, kind; uint8_t value[32]; } Fact;
enum { NAMES = 1, WAY_OUT = 2, DHCP = 3, LEASE = 4 };
typedef struct { Fact *at; uint64_t count, most; } Facts;

static void add(Facts *f, uint32_t index, uint32_t kind, const void *value, size_t size) {
    Fact n = { index, kind, { 0 } };
    memcpy(n.value, value, size);
    if (!index || f->count == f->most) return;
    for (uint64_t i = 0; i < f->count; i++) if (!memcmp(&f->at[i], &n, sizeof n)) return;
    f->at[f->count++] = n;
}
static CFDictionaryRef value_of(SCDynamicStoreRef store, const char *of, CFStringRef service, const char *what) {
    CFStringRef key = service ? CFStringCreateWithFormat(NULL, NULL, CFSTR("%s/%@/%s"), of, service, what) : CFStringCreateWithFormat(NULL, NULL, CFSTR("%s/%s"), of, what);
    CFPropertyListRef v = SCDynamicStoreCopyValue(store, key);
    CFRelease(key);
    if (v && CFGetTypeID(v) != CFDictionaryGetTypeID()) { CFRelease(v); v = NULL; }
    return v;
}
static int text_of(CFTypeRef v, char *to, size_t room) {
    return v && CFGetTypeID(v) == CFStringGetTypeID() && CFStringGetCString(v, to, (CFIndex)room, kCFStringEncodingUTF8);
}
static uint32_t index_in(CFDictionaryRef d, CFStringRef key) {
    char name[IF_NAMESIZE + 16];
    return d && text_of(CFDictionaryGetValue(d, key), name, sizeof name) ? if_nametoindex(name) : 0;
}
/// An address that the settings have as text, which may name an interface after a %.
static void add_text(Facts *f, uint32_t index, uint32_t kind, CFTypeRef v) {
    char text[128];
    struct sockaddr_in four = { .sin_len = sizeof four, .sin_family = AF_INET };
    struct sockaddr_in6 six = { .sin6_len = sizeof six, .sin6_family = AF_INET6 };
    if (!text_of(v, text, sizeof text)) return;
    if (inet_pton(AF_INET, text, &four.sin_addr) == 1) { add(f, index, kind, &four, sizeof four); return; }
    text[strcspn(text, "%")] = 0;
    if (inet_pton(AF_INET6, text, &six.sin6_addr) != 1) return;
    if (IN6_IS_ADDR_LINKLOCAL(&six.sin6_addr)) {
        // The Mac's own tunnels have fe80:: itself as their way out, which is nobody.
        static const uint8_t nobody[8];
        if (!memcmp(six.sin6_addr.s6_addr + 8, nobody, 8)) return;
        six.sin6_scope_id = index;
    }
    add(f, index, kind, &six, sizeof six);
}
static void add_servers(Facts *f, uint32_t index, CFDictionaryRef names) {
    CFArrayRef all = names ? CFDictionaryGetValue(names, kSCPropNetDNSServerAddresses) : NULL;
    if (!all || CFGetTypeID(all) != CFArrayGetTypeID()) return;
    for (CFIndex i = 0; i < CFArrayGetCount(all); i++) add_text(f, index, NAMES, CFArrayGetValueAtIndex(all, i));
}
static void add_lease(Facts *f, uint32_t index, SCDynamicStoreRef store, CFStringRef service) {
    CFDictionaryRef lease = SCDynamicStoreCopyDHCPInfo(store, service);
    if (!lease) return;
    // Options 54, the server, and 51, how many seconds it lasts, of RFC 2132.
    CFDataRef server = DHCPInfoGetOptionData(lease, 54), lasts = DHCPInfoGetOptionData(lease, 51);
    CFDateRef began = DHCPInfoGetLeaseStartTime(lease);
    if (server && CFDataGetLength(server) == 4) {
        struct sockaddr_in four = { .sin_len = sizeof four, .sin_family = AF_INET };
        memcpy(&four.sin_addr, CFDataGetBytePtr(server), 4);
        add(f, index, DHCP, &four, sizeof four);
    }
    if (began && lasts && CFDataGetLength(lasts) == 4) {
        uint32_t n;
        memcpy(&n, CFDataGetBytePtr(lasts), 4);
        uint64_t times[2] = { (uint64_t)(CFDateGetAbsoluteTime(began) + kCFAbsoluteTimeIntervalSince1970) };
        times[1] = times[0] + ntohl(n);
        add(f, index, LEASE, times, sizeof times);
    }
    CFRelease(lease);
}

/// Writes up to `most` facts, those of the interface that the Mac reaches the world by first, and its domain's name: how many.
uint64_t mast_network(Fact *to, uint64_t most, char *domain, uint64_t room) {
    Facts f = { to, 0, most };
    if (room) memset(domain, 0, room);
    if (mast_offline()) return 0;
    SCDynamicStoreRef store = SCDynamicStoreCreate(NULL, CFSTR("Mast"), NULL, NULL);
    if (!store) return 0;
    CFDictionaryRef four = value_of(store, "State:/Network/Global", NULL, "IPv4"), six = value_of(store, "State:/Network/Global", NULL, "IPv6");
    CFDictionaryRef names = value_of(store, "State:/Network/Global", NULL, "DNS");
    uint32_t first4 = index_in(four, kSCDynamicStorePropNetPrimaryInterface), first6 = index_in(six, kSCDynamicStorePropNetPrimaryInterface);
    uint32_t first = first4 ? first4 : first6;
    // What the user set by hand is in these too, and in none of the services' below.
    add_servers(&f, first, names);
    if (names && room && !text_of(CFDictionaryGetValue(names, kSCPropNetDNSDomainName), domain, room)) *domain = 0;
    if (four) add_text(&f, first4, WAY_OUT, CFDictionaryGetValue(four, kSCPropNetIPv4Router));
    if (six) add_text(&f, first6, WAY_OUT, CFDictionaryGetValue(six, kSCPropNetIPv6Router));
    CFArrayRef keys = SCDynamicStoreCopyKeyList(store, CFSTR("State:/Network/Service/[^/]+/IPv[46]"));
    for (CFIndex i = 0; keys && i < CFArrayGetCount(keys); i++) {
        CFArrayRef parts = CFStringCreateArrayBySeparatingStrings(NULL, CFArrayGetValueAtIndex(keys, i), CFSTR("/"));
        if (CFArrayGetCount(parts) == 5) {
            CFStringRef service = CFArrayGetValueAtIndex(parts, 3);
            int is4 = CFEqual(CFArrayGetValueAtIndex(parts, 4), kSCEntNetIPv4);
            CFDictionaryRef one = value_of(store, "State:/Network/Service", service, is4 ? "IPv4" : "IPv6");
            uint32_t index = index_in(one, kSCPropInterfaceName);
            if (index) {
                add_text(&f, index, WAY_OUT, CFDictionaryGetValue(one, is4 ? kSCPropNetIPv4Router : kSCPropNetIPv6Router));
                if (index != first) {
                    CFDictionaryRef own = value_of(store, "Setup:/Network/Service", service, "DNS");
                    if (!own || !CFDictionaryContainsKey(own, kSCPropNetDNSServerAddresses)) { if (own) CFRelease(own); own = value_of(store, "State:/Network/Service", service, "DNS"); }
                    add_servers(&f, index, own);
                    if (own) CFRelease(own);
                }
                if (is4) add_lease(&f, index, store, service);
            }
            if (one) CFRelease(one);
        }
        CFRelease(parts);
    }
    if (keys) CFRelease(keys);
    if (four) CFRelease(four);
    if (six) CFRelease(six);
    if (names) CFRelease(names);
    CFRelease(store);
    return f.count;
}
