// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// host/addons.m: what a program needs of the add-ons that Microsoft and others give out apart from Windows, and how it gets them. A game
// that comes from no launcher often has their installers in a folder beside it, such as `_Redist`, and starts only once they ran.
//
// - `mast_lacks` says which DLLs a program needs and hasn't got, which package has each, and which installer beside the game brings that.
// - `mast_lack_install` runs such an installer, one at a time in a container. Whether it did its work is told by the DLL, not by its exit
//   code: newer packages of Visual C++ say that they failed if a still newer one is there.
//
// One whose maker's signature is good works in the container of add-ons for every program, and shows no window if its maker documents how.
// Any other works in the program's own container, and always shows its windows. Nothing is run here without somebody having asked for it.
//
// A container's file .mast.addons remembers, with tabs between: `began` and `ended`, the installer's digest, its exit code and its name;
// and `asked`, which program it was, and what the person said.

#import <Foundation/Foundation.h>
#include <CommonCrypto/CommonDigest.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "include/mast.h"

// From runtime/src/check.rt: the DLLs that are nowhere, see `lacking`.
extern mast_status mast_lacking(const char *path, const char *place, const char *more, char **to);
// From host/confine.c: how much of a program's path is its game's folder, and the folder over one, which is 0 where many programs lie.
extern size_t mast_game_folder(const char *program);
extern size_t mast_folder_above(const char *path, size_t size);

// The packages.
enum { NOTHING, VC2005, VC2008, VC2010, VC2012, VC2013, VC14, DIRECTX, OPENAL, PHYSX };
static NSString *const names[] = {nil, @"Microsoft Visual C++ 2005", @"Microsoft Visual C++ 2008", @"Microsoft Visual C++ 2010", @"Microsoft Visual C++ 2012",
    @"Microsoft Visual C++ 2013", @"Microsoft Visual C++ 2015-2022", @"Microsoft DirectX End-User Runtime", @"OpenAL", @"NVIDIA PhysX System Software"};
static const char *machine_name(uint32_t machine) { return machine == 0x14C ? "x86" : machine == 0xAA64 ? "arm64" : "x64"; }

// The package that has a DLL, whose name is in small letters. Those of Visual C++ by "Determining which DLLs to redistribute" and
// "Visual C++ compiler and runtime versions" on learn.microsoft.com; those that end in `d` are for developers, and no package has them.
static int package_of(const char *dll) {
    static const char *const visual[] = {"msvcp", "msvcr", "vcruntime", "concrt", "vccorlib", "vcomp", "vcamp", "mfcm", "mfc", "atl"};
    for (size_t i = 0; i < sizeof visual / sizeof *visual; i++) {
        size_t n = strlen(visual[i]);
        if (strncmp(dll, visual[i], n) || dll[n] < '0' || dll[n] > '9') continue;
        char *rest;
        long version = strtol(dll + n, &rest, 10);
        size_t left = strcspn(rest, ".");
        if (left && rest[left - 1] == 'd' && (left == 1 || rest[left - 2] == 'u' || (rest[left - 2] >= '0' && rest[left - 2] <= '9'))) return NOTHING;
        return version == 80 ? VC2005 : version == 90 ? VC2008 : version == 100 ? VC2010 : version == 110 ? VC2012 : version == 120 ? VC2013 : version == 140 ? VC14 : NOTHING;
    }
    static const char *const direct[] = {"d3dx9_", "d3dx10", "d3dx11_", "d3dcompiler_3", "d3dcompiler_4", "d3dcsx_", "xinput1_1.", "xinput1_2.", "xinput1_3.", "xaudio2_", "x3daudio1_", "xactengine", "xapofx1_"};
    for (size_t i = 0; i < sizeof direct / sizeof *direct; i++) if (!strncmp(dll, direct[i], strlen(direct[i]))) return DIRECTX;
    if (!strcmp(dll, "openal32.dll")) return OPENAL;
    if (!strncmp(dll, "physxloader", 11)) return PHYSX;
    return NOTHING;
}
static BOOL has_kinds(int package) { return package >= VC2005 && package <= VC14; }

// The person's name for it. Those of Visual C++ are apart for each kind of processor.
static NSString *package_name(int package, uint32_t machine) {
    return has_kinds(package) ? [NSString stringWithFormat:@"%@ (%s)", names[package], machine_name(machine)] : names[package];
}

// Where a DLL is for a program of 64 or of 32 bits, as the loader looks: installed in the container at `place`, which may be NULL, or in
// the folder of an assembly beside the program, as Visual C++ of 2005 and 2008 may be. 1 with its path in `to`, of 1024 bytes, or 0.
int64_t mast_dll_at(const char *folder, const char *place, const char *dll, int64_t wide, char *to) {
    const char *dot = strrchr(dll, '.');
    BOOL assembly = dot && dot - dll > 2 && (!strncmp(dot - 2, "80", 2) || !strncmp(dot - 2, "90", 2));
    if (place && *place) {
        snprintf(to, 1024, "%s/Windows/%s/%s", place, wide ? "System32" : "SysWOW64", dll);
        if (!access(to, R_OK)) return 1;
    }
    if (!assembly) return 0;
    for (int i = 0; i < 2; i++) {
        char where[1024];
        if (i && !(place && *place)) break;
        if (i) snprintf(where, sizeof where, "%s/Windows/WinSxS", place); else snprintf(where, sizeof where, "%s", folder && *folder ? folder : ".");
        DIR *d = opendir(where);
        const char *starts = i ? wide ? "amd64_" : "x86_" : "Microsoft.VC";
        for (struct dirent *e; d && (e = readdir(d));) {
            if (strncasecmp(e->d_name, starts, strlen(starts))) continue;
            snprintf(to, 1024, "%s/%s/%s", where, e->d_name, dll);
            if (!access(to, R_OK)) { closedir(d); return 1; }
        }
        if (d) closedir(d);
    }
    return 0;
}

// The DLLs of packages that a program has the names of, a line for each. One that it loads by itself is in none of its lists of imports.
static NSString *named_in(NSString *program) {
    NSMutableOrderedSet *all = [NSMutableOrderedSet orderedSet];
    int f = open([program fileSystemRepresentation], O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (f < 0) return @"";
    if (!fstat(f, &st) && st.st_size > 0 && st.st_size < 0x40000000) {
        size_t size = (size_t)st.st_size;
        const uint8_t *p = mmap(NULL, size, PROT_READ, MAP_PRIVATE, f, 0);
        if (p != MAP_FAILED) {
            // As text of one byte for each character, and of two.
            for (size_t wide = 1; wide <= 2; wide++) for (const uint8_t *at = p, *end = p + size; (at = memchr(at, '.', (size_t)(end - at)));) {
                const uint8_t *dot = at++;
                if ((size_t)(end - dot) < 5 * wide || (dot[wide] | 32) != 'd' || (dot[2 * wide] | 32) != 'l' || (dot[3 * wide] | 32) != 'l') continue;
                if (wide == 2 && (dot[1] || dot[3] || dot[5])) continue;
                char name[32];
                size_t n = 0;
                const uint8_t *from = dot;
                while (n < sizeof name - 5 && (size_t)(from - p) >= wide && (isalnum(from[-(ptrdiff_t)wide]) || from[-(ptrdiff_t)wide] == '_') && (wide == 1 || !from[-1])) { from -= wide; n++; }
                for (size_t i = 0; i < n; i++) name[i] = (char)tolower(from[i * wide]);
                memcpy(name + n, ".dll", 5);
                int package = n ? package_of(name) : NOTHING;
                // Visual C++'s own libraries have names of others in them, which they ask for only if they are there.
                if (package >= DIRECTX) [all addObject:[NSString stringWithUTF8String:name]];
            }
            munmap((void *)p, size);
        }
    }
    close(f);
    return [[all array] componentsJoinedByString:@"\n"];
}

// An installer beside a game.
@interface MastInstaller : NSObject { @public NSString *path; int package; uint32_t machine; BOOL verified; NSString *product; }
@end
@implementation MastInstaller
- (void)dealloc { [path release]; [product release]; [super dealloc]; }
@end

// What an installer brings, by what the file says of itself: its name alone says nothing. Nil if it is none of the packages.
static MastInstaller *installer_at(NSString *path) {
    const char *file = [path fileSystemRepresentation];
    mast_image_info info = {sizeof info};
    if (mast_inspect(file, &info) != MAST_OK || info.is_library) return nil;
    NSString *product = [NSString stringWithUTF8String:info.product] ?: @"", *low = [product lowercaseString], *name = [[path lastPathComponent] lowercaseString];
    int package = NOTHING;
    uint32_t machine = 0;
    if ([low hasPrefix:@"microsoft visual c++ "]) {
        NSString *year = [[low substringFromIndex:21] stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
        static const struct { const char *year; int package; } years[] = {{"2005", VC2005}, {"2008", VC2008}, {"2010", VC2010}, {"2012", VC2012}, {"2013", VC2013},
            {"2015", VC14}, {"2017", VC14}, {"2019", VC14}, {"2022", VC14}, {"v14", VC14}};
        for (size_t i = 0; i < sizeof years / sizeof *years; i++) if ([year hasPrefix:[NSString stringWithUTF8String:years[i].year]]) package = years[i].package;
        // The oldest ones say it in the file's name alone.
        for (NSString *text in @[low, name]) if (!machine) machine = [text containsString:@"arm64"] ? 0xAA64 : [text containsString:@"x64"] ? 0x8664 : [text containsString:@"x86"] ? 0x14C : 0;
        if (!machine) return nil;
    } else if ([name isEqual:@"dxsetup.exe"] || [name isEqual:@"dxwebsetup.exe"]) package = DIRECTX;
    else if ([low hasPrefix:@"openal installer"]) package = OPENAL;
    else if (!strncmp(info.description, "NVIDIA PhysX", 12) || [name hasPrefix:@"physx"]) package = PHYSX;
    int is = package ? mast_is_addon(file) : 0;
    if (!is) return nil;
    MastInstaller *one = [[[MastInstaller alloc] init] autorelease];
    one->path = [path copy], one->package = package, one->machine = machine, one->verified = is == 1, one->product = [product copy];
    return one;
}

// The folders beside a game that are named for installers: in the game's folder and in the two above it, but
// never where many programs lie, as in Downloads.
static NSArray<NSString *> *folders_beside(NSString *program) {
    static NSString *const folders[] = {@"_redist", @"redist", @"_commonredist", @"commonredist", @"redistributable", @"redistributables", @"_redistributables", @"support",
        @"directx", @"prerequisites", @"prereqs", @"vcredist", @"__installer", @"installers", @"runtimes", @"dependencies"};
    NSFileManager *files = [NSFileManager defaultManager];
    NSMutableArray *found = [NSMutableArray array];
    const char *path = [program fileSystemRepresentation];
    size_t size = mast_game_folder(path);
    for (int up = 0; up < 3 && size; up++, size = mast_folder_above(path, size)) {
        NSString *base = [files stringWithFileSystemRepresentation:path length:size];
        for (NSString *name in [files contentsOfDirectoryAtPath:base error:nil]) {
            BOOL named = NO;
            for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) named = named || ![name caseInsensitiveCompare:folders[i]];
            if (named) [found addObject:[base stringByAppendingPathComponent:name]];
        }
    }
    return found;
}
// The installers in them, and no others.
static NSArray<MastInstaller *> *installers_in(NSArray<NSString *> *places) {
    NSMutableArray *found = [NSMutableArray array];
    int looked = 0, read = 0;
    for (NSString *place in places) {
        NSDirectoryEnumerator *all = [[NSFileManager defaultManager] enumeratorAtPath:place];
        for (NSString *inside in all) {
            if (++looked > 500 || read > 60) break;
            if ([all level] >= 3) [all skipDescendants];
            if ([[inside pathExtension] caseInsensitiveCompare:@"exe"]) continue;
            read++;
            MastInstaller *one = installer_at([place stringByAppendingPathComponent:inside]);
            if (one) [found addObject:one];
        }
    }
    return found;
}
// The one to take of several: one whose signature is good, DirectX's that has all it needs with it, and the newest.
static MastInstaller *best(NSArray<MastInstaller *> *all, int package, uint32_t machine) {
    MastInstaller *it = nil;
    for (MastInstaller *one in all) {
        if (one->package != package || (one->machine && one->machine != machine)) continue;
        if (it) {
            BOOL whole = ![[one->path lastPathComponent] caseInsensitiveCompare:@"dxsetup.exe"], had = ![[it->path lastPathComponent] caseInsensitiveCompare:@"dxsetup.exe"];
            if (one->verified != it->verified) { if (!one->verified) continue; }
            else if (whole != had) { if (!whole) continue; }
            else if ([one->product compare:it->product options:NSNumericSearch] != NSOrderedDescending) continue;
        }
        it = one;
    }
    return it;
}

// The list of a container.
static NSString *list_of(const mast_container *c) { return [[NSString stringWithUTF8String:mast_container_path(c)] stringByAppendingPathComponent:@".mast.addons"]; }
static NSArray<NSArray *> *lines_of(NSString *list) {
    NSMutableArray *all = [NSMutableArray array];
    for (NSString *line in [[NSString stringWithContentsOfFile:list encoding:NSUTF8StringEncoding error:nil] componentsSeparatedByString:@"\n"]) if (line.length) [all addObject:[line componentsSeparatedByString:@"\t"]];
    return all;
}
static void add_line(NSString *list, NSString *line) {
    int f = open([list fileSystemRepresentation], O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
    const char *text = [[line stringByAppendingString:@"\n"] UTF8String];
    if (f >= 0) { (void)!write(f, text, strlen(text)); close(f); }
}
static NSString *digest_of(NSString *path) {
    NSData *data = [NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:nil];
    if (!data) return nil;
    uint8_t sum[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes, (CC_LONG)data.length, sum);
    NSMutableString *text = [NSMutableString string];
    for (int i = 0; i < 16; i++) [text appendFormat:@"%02x", sum[i]];
    return text;
}
// How it went last: MAST_INSTALL_NEW, _BEGAN or _ENDED.
static uint32_t state_of(NSString *list, NSString *digest, int32_t *code) {
    uint32_t state = MAST_INSTALL_NEW;
    for (NSArray *line in lines_of(list)) if (line.count >= 3 && [line[1] isEqual:digest]) {
        if ([line[0] isEqual:@"began"]) state = MAST_INSTALL_BEGAN;
        if ([line[0] isEqual:@"ended"]) { state = MAST_INSTALL_ENDED; *code = (int32_t)[line[2] intValue]; }
    }
    return state;
}

// The program's file as it is now: an update may need something else.
static NSString *file_mark(NSString *program) {
    struct stat st;
    if (stat([program fileSystemRepresentation], &st)) return @"";
    return [NSString stringWithFormat:@"%@.%lld.%lld", [[program lastPathComponent] stringByReplacingOccurrencesOfString:@"\t" withString:@" "], (long long)st.st_size, (long long)st.st_mtimespec.tv_sec];
}

static char *kept(NSString *text) { return text ? strdup([text UTF8String]) : NULL; }
static void free_lack(mast_lack *l) { if (!l) return; free((void *)l->dll); free((void *)l->package); free((void *)l->installer); free(l); }
void mast_lacks_free(mast_lack **list, size_t count) {
    if (list) for (size_t i = 0; i < count; i++) free_lack(list[i]);
    free(list);
}

mast_status mast_lacks(const char *exe_path, mast_container *container, uint32_t flags, mast_lack ***out, size_t *count) {
    if (!exe_path || !out || !count) return MAST_INVALID_ARGUMENT;
    *out = NULL, *count = 0;
    @autoreleasepool {
        char real[PATH_MAX];
        if (!realpath(exe_path, real)) return MAST_NOT_FOUND;
        NSString *program = [NSString stringWithUTF8String:real];
        mast_image_info info = {sizeof info};
        mast_status status = mast_inspect(real, &info);
        if (status != MAST_OK) return status;
        NSArray<NSString *> *places = folders_beside(program);
        if ((flags & MAST_LACKS_INSTALLABLE) && !places.count) return MAST_OK;
        char *text = NULL;
        status = mast_lacking(real, container ? mast_container_path(container) : NULL, [named_in(program) UTF8String], &text);
        if (status != MAST_OK) return status;
        NSArray *lines = [[NSString stringWithUTF8String:text] componentsSeparatedByString:@"\n"];
        free(text);
        // Each start of a game comes here. The installers' signatures take the longest, so they are read only if something is missing.
        BOOL known = NO;
        for (NSString *line in lines) known = known || package_of([([line hasPrefix:@"?"] ? [line substringFromIndex:1] : line) UTF8String]);
        NSArray<MastInstaller *> *beside = known ? installers_in(places) : @[];
        // One for each package, and one for each DLL that no package has. What it needs at its start comes first in the text.
        NSMutableDictionary<NSNumber *, NSValue *> *had = [NSMutableDictionary dictionary];
        mast_lack **list = calloc(lines.count + 1, sizeof *list);
        size_t n = 0;
        for (NSString *line in lines) {
            BOOL needed = ![line hasPrefix:@"?"];
            NSString *dll = needed ? line : [line substringFromIndex:1];
            if (!dll.length) continue;
            int package = package_of([dll UTF8String]);
            if (package && had[@(package)]) continue;
            MastInstaller *from = package ? best(beside, package, info.machine) : nil;
            // What it only has the name of is worth telling if there is something to be done about it.
            if (!from && (!needed || (flags & MAST_LACKS_INSTALLABLE))) continue;
            mast_lack *l = calloc(1, sizeof *l);
            *l = (mast_lack){.struct_size = sizeof *l, .needed = needed, .dll = kept(dll), .package = package ? kept(package_name(package, info.machine)) : NULL,
                .installer = kept(from ? from->path : nil), .verified = from && from->verified};
            if (from) {
                mast_container *shared = NULL;
                if (from->verified) mast_container_open("shared", &shared);
                mast_container *where = from->verified ? shared : container;
                if (where) l->state = state_of(list_of(where), digest_of(from->path), &l->exit_code);
                mast_container_free(shared);
            }
            if (package) had[@(package)] = [NSValue valueWithPointer:l];
            list[n++] = l;
        }
        *out = list, *count = n;
        return MAST_OK;
    }
}

int mast_lacks_answer(const char *exe_path, mast_container *container, const char *answer) {
    if (!exe_path || !container) return 0;
    @autoreleasepool {
        NSString *mark = file_mark([NSString stringWithUTF8String:exe_path]), *list = list_of(container);
        if (answer) { add_line(list, [NSString stringWithFormat:@"asked\t%@\t%s", mark, answer]); return 1; }
        for (NSArray *line in lines_of(list)) if (line.count >= 3 && [line[0] isEqual:@"asked"] && [line[1] isEqual:mark]) return 1;
        return 0;
    }
}

// Whether a DLL is still nowhere.
static BOOL still_lacks(const char *program, const mast_container *container, const char *dll) {
    char *text = NULL;
    if (mast_lacking(program, container ? mast_container_path(container) : NULL, dll, &text) != MAST_OK) return YES;
    BOOL lacks = NO;
    for (NSString *line in [[NSString stringWithUTF8String:text] componentsSeparatedByString:@"\n"])
        lacks = lacks || !strcmp([line hasPrefix:@"?"] ? [line UTF8String] + 1 : [line UTF8String], dll);
    free(text);
    return lacks;
}
// Whether a program still runs in a container: each holds a lock on its registry.
static BOOL in_use(const mast_container *c) {
    int f = open([[[NSString stringWithUTF8String:mast_container_path(c)] stringByAppendingPathComponent:@".mast.registry"] fileSystemRepresentation], O_RDONLY | O_CLOEXEC);
    if (f < 0) return NO;
    BOOL used = flock(f, LOCK_EX | LOCK_NB) != 0;
    close(f);
    return used;
}
// The words that keep an installer from asking, only where its maker documents them: Visual C++'s of 2015 and later by "Redistributing
// Visual C++ Files", and DXSETUP by "DirectX Installation for Game Developers", both on learn.microsoft.com. The packages of 2012 and 2013
// take the same words as the later ones do; the 2013 one was tried.
static const char *const *quiet_words(NSString *path) {
    static const char *const visual[] = {"/install", "/quiet", "/norestart", NULL}, *const direct[] = {"/silent", NULL}, *const none[] = {NULL};
    MastInstaller *one = installer_at(path);
    if (!one || !one->verified) return none;
    if (one->package == VC2012 || one->package == VC2013 || one->package == VC14) return visual;
    return one->package == DIRECTX && ![[path lastPathComponent] caseInsensitiveCompare:@"dxsetup.exe"] ? direct : none;
}

mast_status mast_lack_install(const char *exe_path, mast_container *container, const mast_lack *lack, uint32_t flags, int *exit_code, int *there) {
    if (!exe_path || !container || !lack || !lack->installer || !lack->dll) return MAST_INVALID_ARGUMENT;
    if (exit_code) *exit_code = 0;
    if (there) *there = 0;
    @autoreleasepool {
        NSString *path = [NSString stringWithUTF8String:lack->installer];
        char real[PATH_MAX];
        if (!realpath(exe_path, real)) return MAST_NOT_FOUND;
        // Looked at again: the file may have been changed since the person said yes.
        MastInstaller *now = installer_at(path);
        if (!now || (lack->verified && !now->verified)) return MAST_NOT_A_PROGRAM;
        mast_container *shared = NULL;
        if (lack->verified) { mast_status status = mast_container_open("shared", &shared); if (status != MAST_OK) return status; }
        mast_container *where = lack->verified ? shared : container;
        NSString *list = list_of(where);
        // Two games that are started together want the same one.
        int lock = open([[list stringByAppendingString:@".lock"] fileSystemRepresentation], O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (lock >= 0) while (flock(lock, LOCK_EX) && errno == EINTR) {}
        mast_status status = MAST_OK;
        BOOL lacks = still_lacks(real, container, lack->dll);
        if (lacks) {
            NSString *digest = digest_of(path), *name = [[path lastPathComponent] stringByReplacingOccurrencesOfString:@"\t" withString:@" "];
            add_line(list, [NSString stringWithFormat:@"began\t%@\t0\t%@", digest, name]);
            mast_options o = {sizeof o, .container = where, .stdio = MAST_STDIO_NULL};
            mast_process *process = NULL;
            int code = 0;
            // A program that ran there before may stay for hours, and says nothing about the installer.
            BOOL busy = in_use(where);
            const char *const none[] = {NULL};
            status = mast_launch([path fileSystemRepresentation], flags & MAST_INSTALL_SHOWN ? none : quiet_words(path), &o, &process);
            if (status == MAST_OK) { status = mast_wait(process, &code); mast_release(process); }
            // One that hands its work to another program ends before that does.
            for (int i = 0; status == MAST_OK && (lacks = still_lacks(real, container, lack->dll)) && (busy ? i < 10 : in_use(where) && i < 300); i++) sleep(1);
            add_line(list, [NSString stringWithFormat:@"ended\t%@\t%d\t%@", digest, status == MAST_OK ? code : -1, name]);
            if (exit_code) *exit_code = code;
        }
        if (there) *there = !lacks;
        if (lock >= 0) close(lock);
        mast_container_free(shared);
        return status;
    }
}

const char *mast_addon_name(const char *dll, uint32_t machine) {
    static _Thread_local char name[128];
    if (!dll) return NULL;
    char low[128];
    snprintf(low, sizeof low, "%s", dll);
    for (char *p = low; *p; p++) *p = (char)tolower(*p);
    int package = package_of(low);
    if (!package) return NULL;
    @autoreleasepool { snprintf(name, sizeof name, "%s", [package_name(package, machine) UTF8String]); }
    return name;
}

// For `mast run`, which asks nothing: what is missing, and what to do about it.
int64_t mast_lacks_say(const char *program, mast_container *chosen) {
    mast_container *own = NULL;
    if (!chosen) mast_container_for(program, &own);
    mast_lack **list = NULL;
    size_t count = 0;
    if (mast_lacks(program, chosen ?: own, 0, &list, &count) == MAST_OK) for (size_t i = 0; i < count; i++) {
        const mast_lack *l = list[i];
        if (!l->needed) continue;
        fprintf(stderr, "mast: %s is missing", l->dll);
        if (l->package) fprintf(stderr, ", which comes with %s", l->package);
        fputs("\n", stderr);
        if (l->installer) fprintf(stderr, "mast: its installer is beside the program: mast run %s%s%s'%s'\n", l->verified ? "" : "--container ", l->verified ? "" : mast_container_id(chosen ?: own), l->verified ? "" : " ", l->installer);
    }
    mast_lacks_free(list, count);
    mast_container_free(own);
    return 0;
}
