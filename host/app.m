// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Mast.app and mast-stub: what Finder opens Windows programs with. Neither holds runtime code: each loads
// mast.framework and starts programs with mast_launch, and quits when the last of them has ended.
//
// - Mast.app (built without MAST_APP_STUB) opens .exe files that it is given, each in its own container, and asks for
//   one if it is opened on its own. Its framework is in its Contents/Frameworks, or beside it in a build. Before a program that was
//   downloaded runs for the first time it asks, and says who signed it. A program that has started gets an app in ~/Applications/Mast.
// - mast-stub is the program of each app in ~/Applications/Mast, see host/bundles.m: its Info.plist names the
//   program (MastProgram), its arguments, its container and the framework. Documents dropped on the app become
//   grants of the container, and the program gets them as the paths it sees. The stub stays in the background,
//   so that the Dock shows the program itself; macOS's privacy prompts name the app, which started it.
//
// A game that lacks a DLL of Visual C++, DirectX, OpenAL or PhysX, and has the installer in a folder beside it, gets it after one question,
// see host/addons.m. If a program still can't start, an alert says what is missing: it never just doesn't open. Programs that this one's
// program starts tell so too, by the file that MAST_CANNOT_START names. What a launcher installed is left to the launcher.
//
// Both ask once, for an app of ~/Applications/Mast that is now in the Trash, whether its container goes there too.
//
// MAST_APP_LOG, for tests, names a file that gets a line for each program started, each that ended and each
// failure, and turns the alerts off; MAST_TRASH_ANSWER answers the question about the Trash, and MAST_OPEN_ANSWER the one about a
// downloaded program. MAST_ADDON_ANSWER, `install`, `open` or `cancel`, answers whether a game gets what it lacks, and is `open` without it.

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/sysctl.h>
#include <sys/xattr.h>
#include <mast.h>

static struct {
    mast_status (*launch)(const char *, const char *const[], const mast_options *, mast_process **);
    mast_status (*wait_async)(mast_process *, dispatch_queue_t, void (^)(int));
    void (*release)(mast_process *);
    const char *(*strerror)(mast_status);
    mast_status (*container_open)(const char *, mast_container **);
    void (*container_free)(mast_container *);
    mast_status (*container_grant)(mast_container *, const char *, mast_access, char *, size_t);
    const char *(*container_path)(mast_container *);
    mast_status (*container_for)(const char *, mast_container **);
    int (*signer)(const char *, char *, size_t);
    mast_status (*app_add)(const char *, mast_container *);
    int (*is_addon)(const char *);
    mast_status (*apps_update)(void);
    mast_status (*lacks)(const char *, mast_container *, uint32_t, mast_lack ***, size_t *);
    void (*lacks_free)(mast_lack **, size_t);
    int (*lacks_answer)(const char *, mast_container *, const char *);
    mast_status (*lack_install)(const char *, mast_container *, const mast_lack *, uint32_t, int *, int *);
} mast;

static void note(const char *what, const char *path, int code) {
    const char *log = getenv("MAST_APP_LOG");
    if (!log || !*log) return;
    FILE *f = fopen(log, "a");
    if (!f) return;
    fprintf(f, "%s %d %s\n", what, code, path);
    fclose(f);
}
static BOOL quiet(void) { return getenv("MAST_APP_LOG") != NULL; }

// Loads the framework from where it is: the stub's Info.plist says; Mast.app has it inside or beside it.
static BOOL load_framework(void) {
    NSBundle *me = [NSBundle mainBundle];
    NSMutableArray *places = [NSMutableArray array];
    NSString *named = [me objectForInfoDictionaryKey:@"MastFramework"];
    if (named) [places addObject:[named stringByAppendingPathComponent:@"mast"]];
    [places addObject:[[me privateFrameworksPath] stringByAppendingPathComponent:@"mast.framework/mast"]];
    [places addObject:[[[me bundlePath] stringByDeletingLastPathComponent] stringByAppendingPathComponent:@"mast.framework/mast"]];
    [places addObject:@"/Library/Frameworks/mast.framework/mast"];
    void *h = NULL;
    for (NSString *p in places) if ((h = dlopen([p fileSystemRepresentation], RTLD_NOW | RTLD_LOCAL))) break;
    if (!h) return NO;
    mast.launch = dlsym(h, "mast_launch");
    mast.wait_async = dlsym(h, "mast_wait_async");
    mast.release = dlsym(h, "mast_release");
    mast.strerror = dlsym(h, "mast_strerror");
    mast.container_open = dlsym(h, "mast_container_open");
    mast.container_free = dlsym(h, "mast_container_free");
    mast.container_grant = dlsym(h, "mast_container_grant");
    mast.container_path = dlsym(h, "mast_container_path");
    mast.container_for = dlsym(h, "mast_container_for");
    mast.signer = dlsym(h, "mast_signer");
    mast.is_addon = dlsym(h, "mast_is_addon");
    mast.app_add = dlsym(h, "mast_app_add");
    mast.apps_update = dlsym(h, "mast_apps_update");
    // An app made by this version may load an older framework, which has none of these.
    mast.lacks = dlsym(h, "mast_lacks");
    mast.lacks_free = dlsym(h, "mast_lacks_free");
    mast.lacks_answer = dlsym(h, "mast_lacks_answer");
    mast.lack_install = dlsym(h, "mast_lack_install");
    if (!mast.lacks_free || !mast.lacks_answer || !mast.lack_install) mast.lacks = NULL;
    return mast.launch && mast.wait_async && mast.release && mast.strerror && mast.container_open
        && mast.container_free && mast.container_grant && mast.container_path && mast.container_for && mast.signer && mast.is_addon && mast.app_add && mast.apps_update;
}

#ifdef MAST_APP_STUB
// A command's arguments as a list, which spaces are between but for those in quotes, with the link for %1.
static NSArray *arguments_of(NSString *command, NSString *link) {
    NSMutableArray *all = [NSMutableArray array];
    NSMutableString *one = [NSMutableString string];
    BOOL quoted = NO, some = NO;
    for (NSUInteger i = 0; i <= [command length]; i++) {
        unichar c = i < [command length] ? [command characterAtIndex:i] : ' ';
        if (c == '"') { quoted = !quoted; some = YES; }
        else if (c == ' ' && (!quoted || i == [command length])) {
            if (some || [one length]) {
                for (NSString *place in @[@"%1", @"%l", @"%L"]) [one replaceOccurrencesOfString:place withString:link options:0 range:NSMakeRange(0, [one length])];
                if (![one isEqualToString:@"%*"]) [all addObject:[[one copy] autorelease]];
            }
            [one setString:@""];
            some = NO;
        } else [one appendFormat:@"%C", c];
    }
    return all;
}
#endif

@interface MastAppDelegate : NSObject <NSApplicationDelegate> {
    NSUInteger running;
    BOOL opened_something;
    NSString *trouble;              // the file of MAST_CANNOT_START
    dispatch_source_t watcher;
    unsigned long long heard;       // how much of it was read
    NSMutableDictionary<NSString *, NSString *> *reasons; // the last line about each program, by its path
    NSMutableSet<NSString *> *started, *told;
    NSString *container_id;         // the container of what was started last, where the programs that it starts are too
    NSPanel *progress;
    BOOL installing;                // an add-on for every program runs, and these wait for its end
    NSMutableArray<NSString *> *waiting;
}
- (void)start:(NSString *)path arguments:(NSArray *)arguments container:(mast_container *)container;
@end

@implementation MastAppDelegate

- (void)complain:(NSString *)title about:(NSString *)path because:(NSString *)why {
    note("failed", [path fileSystemRepresentation], 0);
    if (quiet()) return;
    NSAlert *alert = [[NSAlert alloc] init];
    [alert setMessageText:title];
    [alert setInformativeText:[NSString stringWithFormat:@"%@\n\n%@", [path lastPathComponent], why]];
    [NSApp activateIgnoringOtherApps:YES];
    [alert runModal];
    [alert release];
}

- (void)quitIfIdle { if (running == 0) [NSApp terminate:nil]; }


// What a game lacks, and why it doesn't start.

// Status codes that Windows ends a program with whose DLLs aren't there, or lack a function.
enum { NO_DLL = (int)0xC0000135, NO_FUNCTION = (int)0xC0000139 };

- (void)listen {
    reasons = [[NSMutableDictionary alloc] init], started = [[NSMutableSet alloc] init], told = [[NSMutableSet alloc] init], waiting = [[NSMutableArray alloc] init];
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/mast-start.XXXXXX", [NSTemporaryDirectory() fileSystemRepresentation]);
    int f = mkstemp(path);
    if (f < 0) return;
    trouble = [[NSString alloc] initWithUTF8String:path];
    setenv("MAST_CANNOT_START", path, 1);
    watcher = dispatch_source_create(DISPATCH_SOURCE_TYPE_VNODE, (uintptr_t)f, DISPATCH_VNODE_WRITE | DISPATCH_VNODE_EXTEND, dispatch_get_main_queue());
    dispatch_source_set_event_handler(watcher, ^{ [self hearReasons:YES]; });
    dispatch_source_set_cancel_handler(watcher, ^{ close(f); });
    dispatch_resume(watcher);
}
- (void)applicationWillTerminate:(NSNotification *)n { if (trouble) unlink([trouble fileSystemRepresentation]); }

// The new lines: `nodll DLL MACHINE FILE` or `nofunction DLL!NAME FILE`, a tab, and the program's path. One that this app started is told
// of as it ends; one that another program started, at once.
- (void)hearReasons:(BOOL)others {
    NSFileHandle *f = trouble ? [NSFileHandle fileHandleForReadingAtPath:trouble] : nil;
    if (!f || ![f seekToOffset:heard error:nil]) return;
    NSData *data = [f readDataToEndOfFile];
    NSUInteger whole = data.length;
    while (whole && ((const char *)data.bytes)[whole - 1] != '\n') whole--;
    heard += whole;
    NSString *text = [[[NSString alloc] initWithData:[data subdataWithRange:NSMakeRange(0, whole)] encoding:NSUTF8StringEncoding] autorelease];
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        NSRange tab = [line rangeOfString:@"\t"];
        if (tab.location == NSNotFound) continue;
        NSString *path = [line substringFromIndex:tab.location + 1];
        reasons[path] = [line substringToIndex:tab.location];
        if ([started containsObject:path] || !others || [told containsObject:line]) continue;
        [told addObject:line];
        mast_container *c = NULL;
        if (container_id) mast.container_open([container_id UTF8String], &c);
        [self explain:path arguments:nil container:c];
        mast.container_free(c);
    }
}

// Whether a launcher has the program, which then sees to what it needs.
- (BOOL)isOfLauncher:(NSString *)path container:(mast_container *)container {
    if ([path containsString:@"/steamapps/"]) return YES;
    char real[PATH_MAX];
    if (container && realpath(mast.container_path(container), real) && [path hasPrefix:[[[NSString stringWithUTF8String:real] stringByDeletingLastPathComponent] stringByAppendingString:@"/"]]) return YES;
    NSString *folder = [path stringByDeletingLastPathComponent];
    for (int i = 0; i < 4 && folder.length > 1; i++, folder = [folder stringByDeletingLastPathComponent])
        if ([[NSFileManager defaultManager] fileExistsAtPath:[folder stringByAppendingPathComponent:@".egstore"]]) return YES;
    return NO;
}

- (NSInteger)ask:(NSString *)title text:(NSString *)text buttons:(NSArray<NSString *> *)buttons {
    NSAlert *alert = [[NSAlert alloc] init];
    [alert setMessageText:title];
    [alert setInformativeText:text];
    for (NSString *b in buttons) { NSButton *made = [alert addButtonWithTitle:b]; if ([b isEqual:@"Cancel"] || [b isEqual:@"Close"]) [made setKeyEquivalent:@"\e"]; }
    [NSApp activateIgnoringOtherApps:YES];
    NSInteger r = [alert runModal] - NSAlertFirstButtonReturn;
    [alert release];
    return r;
}
- (void)showProgress:(NSString *)text {
    if (quiet()) return;
    if (!progress) {
        progress = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 380, 84) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        [progress setTitle:@"Mast"];
        [progress setReleasedWhenClosed:NO];
        [progress setHidesOnDeactivate:NO];
        NSTextField *label = [NSTextField labelWithString:@""];
        [label setFrame:NSMakeRect(20, 48, 340, 18)];
        [label setLineBreakMode:NSLineBreakByTruncatingMiddle];
        [label setTag:1];
        NSProgressIndicator *bar = [[[NSProgressIndicator alloc] initWithFrame:NSMakeRect(20, 18, 340, 20)] autorelease];
        [bar setIndeterminate:YES];
        [bar startAnimation:nil];
        [[progress contentView] addSubview:label];
        [[progress contentView] addSubview:bar];
        [progress center];
    }
    [(NSTextField *)[[progress contentView] viewWithTag:1] setStringValue:text];
    [NSApp activateIgnoringOtherApps:YES];
    [progress makeKeyAndOrderFront:nil];
}

// Runs the installers of these lacks, one after another, away from the main thread, and then says how many DLLs aren't there still. It
// takes the list.
- (void)install:(mast_lack **)list count:(size_t)count which:(NSIndexSet *)which for:(NSString *)path container:(mast_container *)container then:(void (^)(NSUInteger))then {
    NSString *program = [path copy];
    void (^after)(NSUInteger) = [then copy];
    NSIndexSet *these = [which copy];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        __block NSUInteger left = 0;
        [these enumerateIndexesUsingBlock:^(NSUInteger i, BOOL *stop) {
            const mast_lack *l = list[i];
            dispatch_sync(dispatch_get_main_queue(), ^{ [self showProgress:[NSString stringWithFormat:@"Installing %s…", l->package]]; });
            int code = 0, there = 0;
            // Once it has failed without its windows, it shows them: they say more than its number.
            mast_status status = mast.lack_install([program fileSystemRepresentation], container, l, l->state == MAST_INSTALL_ENDED ? MAST_INSTALL_SHOWN : 0, &code, &there);
            if (!there && l->needed) left++;
            note(there ? "addon" : "noaddon", l->installer, status == MAST_OK ? code : -(int)status);
        }];
        dispatch_async(dispatch_get_main_queue(), ^{
            [self->progress orderOut:nil];
            mast.lacks_free(list, count);
            after(left);
            [after release]; [program release]; [these release];
        });
    });
}

static NSString *joined(NSArray<NSString *> *words) {
    if (words.count < 2) return [words firstObject] ?: @"";
    return [NSString stringWithFormat:@"%@ and %@", [[words subarrayWithRange:NSMakeRange(0, words.count - 1)] componentsJoinedByString:@", "], [words lastObject]];
}

// Before a game starts: what it lacks and its folder has an installer for. `go` starts it, and `no` doesn't. The person is asked once for each
// version of the program. It costs next to nothing where no installer is.
- (void)prepare:(NSString *)path container:(mast_container *)container go:(void (^)(void))go no:(void (^)(void))no {
    mast_lack **list = NULL;
    size_t count = 0;
    if (!mast.lacks || !container || [self isOfLauncher:path container:container] || mast.lacks_answer([path fileSystemRepresentation], container, NULL)
        || mast.lacks([path fileSystemRepresentation], container, MAST_LACKS_INSTALLABLE, &list, &count) != MAST_OK || !count) { go(); return; }
    NSMutableIndexSet *which = [NSMutableIndexSet indexSet];
    NSMutableArray *names = [NSMutableArray array], *doubtful = [NSMutableArray array];
    BOOL needed = NO;
    for (size_t i = 0; i < count; i++) {
        note(list[i]->verified ? "lacks" : "doubts", list[i]->dll, list[i]->needed);
        needed = needed || list[i]->needed;
        if (list[i]->verified) { [which addIndex:i]; [names addObject:[NSString stringWithUTF8String:list[i]->package]]; } else [doubtful addObject:@(i)];
    }
    const char *given = getenv("MAST_ADDON_ANSWER");
    NSString *title = [path lastPathComponent];
    // What it needs too, and has no installer for: better said now than after the others ran.
    NSMutableArray *without = [NSMutableArray array];
    mast_lack **all = NULL;
    size_t more = 0;
    if (mast.lacks([path fileSystemRepresentation], container, 0, &all, &more) == MAST_OK)
        for (size_t i = 0; i < more; i++) if (all[i]->needed && all[i]->package && !all[i]->installer) { note("without", all[i]->dll, 0); [without addObject:[NSString stringWithUTF8String:all[i]->package]]; }
    mast.lacks_free(all, more);
    NSString *also = without.count ? [NSString stringWithFormat:@"\n\nIt needs %@ too, and the folder has no installer for that. Mast helps you get it if the game doesn't start.", joined(without)] : @"";
    NSInteger answer = quiet() ? (given && !strcmp(given, "install") ? 0 : given && !strcmp(given, "cancel") ? 2 : 1) : 0;
    if (!quiet() && names.count) answer = [self ask:[NSString stringWithFormat:@"“%@” %@ %@", title, needed ? @"needs" : @"may need", joined(names)]
        text:[NSString stringWithFormat:@"%@ in the game's folder, signed by %@. Mast can install %@ now, for all your Windows programs. By installing you accept the licence of whoever made %@.%@", names.count > 1 ? @"The installers are" : @"The installer is",
            names.count > 1 ? @"their makers" : @"its maker", names.count > 1 ? @"them" : @"it", names.count > 1 ? @"them" : @"it", also] buttons:@[@"Install and Open", @"Open Anyway", @"Cancel"]];
    if (answer == 1) [which removeAllIndexes];
    // Nobody can say who made these, so each is a question of its own, and none works for other programs.
    for (NSNumber *n in doubtful) {
        if (answer == 2) break;
        const mast_lack *l = list[[n unsignedIntegerValue]];
        NSInteger r = quiet() ? answer : [self ask:[NSString stringWithFormat:@"Install “%@” for “%@”?", [[NSString stringWithUTF8String:l->installer] lastPathComponent], title]
            text:[NSString stringWithFormat:@"The game %@ %s, and this installer is in its folder. Mast can't verify who made it, as happens with old installers. Install it only if you trust where the game comes from. It works for this game alone, and shows its own windows.", l->needed ? @"needs" : @"may ask for", l->package]
            buttons:@[@"Open Without It", @"Install", @"Cancel"]];
        if (!quiet()) r = r == 0 ? 1 : r == 1 ? 0 : 2;
        if (r == 0) [which addIndex:[n unsignedIntegerValue]];
        if (r == 2) answer = 2;
    }
    if (answer == 2) { note("cancelled", [path fileSystemRepresentation], 0); mast.lacks_free(list, count); no(); return; }
    if (!which.count) { mast.lacks_answer([path fileSystemRepresentation], container, "open"); mast.lacks_free(list, count); go(); return; }
    NSString *program = [path copy];
    void (^start)(void) = [go copy];
    [self install:list count:count which:which for:path container:container then:^(NSUInteger left) {
        // Written down only now: if the Mac is switched off meanwhile, the next start asks again.
        mast.lacks_answer([program fileSystemRepresentation], container, "install");
        start();
        [start release]; [program release];
    }];
}

// Microsoft's own file for a package of Visual C++, by "Microsoft Visual C++ Redistributable latest supported downloads" on
// learn.microsoft.com, or nil: that page has none for 2005.
static NSString *download_of(const char *package) {
    static const char *const files[][2] = {
        {"Microsoft Visual C++ 2008 (x86)", "https://download.microsoft.com/download/5/D/8/5D8C65CB-C849-4025-8E95-C3966CAFD8AE/vcredist_x86.exe"},
        {"Microsoft Visual C++ 2008 (x64)", "https://download.microsoft.com/download/5/D/8/5D8C65CB-C849-4025-8E95-C3966CAFD8AE/vcredist_x64.exe"},
        {"Microsoft Visual C++ 2010 (x86)", "https://download.microsoft.com/download/1/6/5/165255E7-1014-4D0A-B094-B6A430A6BFFC/vcredist_x86.exe"},
        {"Microsoft Visual C++ 2010 (x64)", "https://download.microsoft.com/download/1/6/5/165255E7-1014-4D0A-B094-B6A430A6BFFC/vcredist_x64.exe"},
        {"Microsoft Visual C++ 2012 (x86)", "https://download.microsoft.com/download/1/6/B/16B06F60-3B20-4FF2-B699-5E9B7962F9AE/VSU_4/vcredist_x86.exe"},
        {"Microsoft Visual C++ 2012 (x64)", "https://download.microsoft.com/download/1/6/B/16B06F60-3B20-4FF2-B699-5E9B7962F9AE/VSU_4/vcredist_x64.exe"},
        {"Microsoft Visual C++ 2013 (x86)", "https://aka.ms/highdpimfc2013x86enu"}, {"Microsoft Visual C++ 2013 (x64)", "https://aka.ms/highdpimfc2013x64enu"},
        {"Microsoft Visual C++ 2015-2022 (x86)", "https://aka.ms/vc14/vc_redist.x86.exe"}, {"Microsoft Visual C++ 2015-2022 (x64)", "https://aka.ms/vc14/vc_redist.x64.exe"},
        {"Microsoft Visual C++ 2015-2022 (arm64)", "https://aka.ms/vc14/vc_redist.arm64.exe"}};
    for (size_t i = 0; package && i < sizeof files / sizeof *files; i++) if (!strcmp(files[i][0], package)) return [NSString stringWithUTF8String:files[i][1]];
    return nil;
}

// Says why a program didn't start, and what helps. `arguments` are those that it was started with, or nil if another program started it.
- (void)explain:(NSString *)path arguments:(NSArray *)arguments container:(mast_container *)container {
    NSArray *words = [reasons[path] componentsSeparatedByString:@" "];
    NSString *what = words.count > 1 ? words[1] : @"";
    BOOL dll = ![[words firstObject] isEqual:@"nofunction"];
    note(dll ? "missing" : "nofunction", [[NSString stringWithFormat:@"%@ %@", what, path] UTF8String], 0);
    if (quiet()) return;
    NSString *title = [NSString stringWithFormat:@"“%@” can't start", [path lastPathComponent]];
    if (!dll) {
        NSArray *parts = [what componentsSeparatedByString:@"!"];
        [self ask:title text:[NSString stringWithFormat:@"It needs the function %@ of %@, which isn't there. If the DLL is part of the game, its files may be damaged or of another version. If it is one of Windows', Mast doesn't have the function yet.", [parts lastObject], [parts firstObject]] buttons:@[@"Close"]];
        return;
    }
    mast_lack **list = NULL;
    size_t count = 0;
    if (mast.lacks) mast.lacks([path fileSystemRepresentation], container, 0, &list, &count);
    NSMutableString *text = [NSMutableString string];
    NSMutableIndexSet *which = [NSMutableIndexSet indexSet];
    BOOL launcher = [self isOfLauncher:path container:container], visual = NO;
    // What Microsoft has a file of its own for, if that is one alone.
    NSString *file_of = nil;
    int wanted = 0;
    for (size_t i = 0; i < count; i++) {
        const mast_lack *l = list[i];
        if (!l->needed) continue;
        NSString *file = l->installer ? [[NSString stringWithUTF8String:l->installer] lastPathComponent] : nil;
        [text appendFormat:l->package ? @"%s is missing. It comes with %s.\n" : @"%s is missing. It isn't part of Windows, and may belong to the game: its files may not be complete.\n", l->dll, l->package];
        if (l->package && strstr(l->package, "Visual C++")) visual = YES, wanted++, file_of = download_of(l->package);
        if (!file || launcher || !container) continue;
        [which addIndex:i];
        if (l->state == MAST_INSTALL_ENDED) [text appendFormat:@"Its installer “%@” ran already and ended with code %d, but the DLL still isn't there.\n", file, l->exit_code];
        else if (l->state == MAST_INSTALL_BEGAN) [text appendFormat:@"Its installer “%@” began once and wasn't finished.\n", file];
        else [text appendFormat:@"Its installer “%@” is in the game's folder%@.\n", file, l->verified ? @", signed by its maker" : @"; Mast can't verify who made it, so install it only if you trust where the game comes from"];
    }
    if (!text.length) [text appendFormat:@"%@ is missing.\n", what.length ? what : @"A DLL that it needs"];
    if (launcher) [text appendString:@"\nA launcher installed this game, and usually this too: let it verify the game's files, then start the game again."];
    NSMutableArray *buttons = [NSMutableArray array];
    if (which.count) [buttons addObject:arguments ? @"Install and Open" : @"Install"]; else if (visual) [buttons addObject:wanted == 1 && file_of ? @"Download from Microsoft" : @"Microsoft's Downloads…"];
    [buttons addObject:@"Close"];
    if (visual && !which.count && !launcher) [text appendString:wanted == 1 && file_of
        ? @"\nThe game's folder has no installer for it, but Microsoft gives it out for free. Download it in your browser, open the file with Mast, and start this again. Every Windows program has it then."
        : @"\nMicrosoft gives it out for free. Open its installer once, and every Windows program has it."];
    NSInteger r = [self ask:title text:[text stringByTrimmingCharactersInSet:[NSCharacterSet newlineCharacterSet]] buttons:buttons];
    if (r == 0 && which.count) {
        running++;
        NSString *program = [path copy];
        NSArray *given = [arguments copy];
        char *id = strdup([[[NSString stringWithUTF8String:mast.container_path(container)] lastPathComponent] UTF8String]);
        mast_container *kept = NULL;
        mast.container_open(id, &kept);
        free(id);
        [self install:list count:count which:which for:path container:kept then:^(NSUInteger left) {
            // Its own end says what still lacks. What another program started is that one's to start again.
            if (given) [self start:program arguments:given container:kept];
            else [self ask:left ? @"It isn't there yet" : @"It is installed" text:left ? @"The installer ended, but what the program needs still isn't there." : [NSString stringWithFormat:@"Start “%@” again.", [program lastPathComponent]] buttons:@[@"Close"]];
            mast.container_free(kept);
            [program release]; [given release];
            self->running--;
            [self quitIfIdle];
        }];
        return;
    }
    if (r == 0 && visual) [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:wanted == 1 && file_of ? file_of : @"https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist"]];
    if (list) mast.lacks_free(list, count);
}

#ifndef MAST_APP_STUB
// What is where add-ons for every program put theirs, but for the folder where DirectX's setup has its own parts from its start on.
- (NSSet *)addedFiles:(mast_container *)container {
    NSMutableSet *all = [NSMutableSet set];
    NSString *place = [NSString stringWithUTF8String:mast.container_path(container)];
    for (NSString *folder in @[@"Windows/System32", @"Windows/SysWOW64", @"Windows/WinSxS", @"Windows/Installer", @"Program Files", @"Program Files (x86)"]) {
        NSString *whole = [place stringByAppendingPathComponent:folder];
        for (NSString *name in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:whole error:nil]) if (![name hasPrefix:@"."] && [name caseInsensitiveCompare:@"directx"]) [all addObject:[whole stringByAppendingPathComponent:name]];
    }
    return all;
}
#endif

// Starts a program with arguments, in this container, or in its own.
- (void)start:(NSString *)path arguments:(NSArray *)arguments container:(mast_container *)container {
    opened_something = YES;
    char real[PATH_MAX];
    NSString *whole = [NSString stringWithUTF8String:realpath([path fileSystemRepresentation], real) ? real : [path fileSystemRepresentation]];
    [started addObject:whole];
    [reasons removeObjectForKey:whole];
    [container_id release];
    container_id = container ? [[[NSString stringWithUTF8String:mast.container_path(container)] lastPathComponent] copy] : nil;
    const char **argv = calloc(arguments.count + 1, sizeof *argv);
    for (NSUInteger i = 0; i < arguments.count; i++) argv[i] = [arguments[i] UTF8String];
    mast_options o = {sizeof o, .container = container};
    mast_process *process = NULL;
    mast_status status = mast.launch([path fileSystemRepresentation], argv, &o, &process);
    free(argv);
    if (status != MAST_OK) {
#ifdef MAST_APP_STUB
        // Its program may have been deleted, and then this app goes too.
        if (status == MAST_NOT_FOUND) {
            [self complain:@"The program isn't there any more." about:path because:@"If it was deleted, this app goes too. If it is on a disk that isn't connected, connect it and try again."];
            mast.apps_update();
            [self quitIfIdle];
            return;
        }
#endif
        [self complain:@"The program can't be opened." about:path because:[NSString stringWithUTF8String:mast.strerror(status)]];
        [self quitIfIdle];
        return;
    }
    running++;
    note("started", [path fileSystemRepresentation], 0);
#ifndef MAST_APP_STUB
    // What it is for every program has no app. Its app is made beside it else, which the program needn't wait for.
    BOOL everybody = [container_id isEqual:@"shared"];
    if (everybody) { installing = YES; note("shared", [path fileSystemRepresentation], 0); }
    NSSet *before = everybody ? [[self addedFiles:container] copy] : nil;
    mast_container *shared = NULL;
    if (everybody) mast.container_open("shared", &shared); else running++;
    NSString *program = [path copy];
    if (!everybody) dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        mast_container *own = NULL;
        mast_status made = mast.container_for([program fileSystemRepresentation], &own);
        if (made == MAST_OK) { made = mast.app_add([program fileSystemRepresentation], own); mast.container_free(own); }
        dispatch_async(dispatch_get_main_queue(), ^{
            if (made == MAST_OK) note("app", [program fileSystemRepresentation], 0);
            [program release];
            self->running--;
            [self quitIfIdle];
        });
    });
#endif
    for (NSString *a in arguments) note("argument", [a UTF8String], 0);
    NSString *kept = [path copy], *full = [whole copy], *in_place = [container_id copy];
    NSArray *given = [arguments copy];
    mast.wait_async(process, dispatch_get_main_queue(), ^(int code) {
        note("ended", [kept fileSystemRepresentation], code);
#ifndef MAST_APP_STUB
        if (shared) {
            // ERROR_SUCCESS_REBOOT_REQUIRED and ERROR_SUCCESS_REBOOT_INITIATED are successes too.
            BOOL more = (code == 0 || code == 3010 || code == 1641) && ![[self addedFiles:shared] isSubsetOfSet:before];
            mast.container_free(shared);
            if (more) [self tellInstalled:kept];
            self->installing = NO;
            while (self->waiting.count && !self->installing) {
                NSString *next = [[[self->waiting firstObject] retain] autorelease];
                [self->waiting removeObjectAtIndex:0];
                mast_container *all = NULL;
                if (mast.container_open("shared", &all) != MAST_OK) continue;
                [self start:next arguments:@[] container:all];
                mast.container_free(all);
            }
        }
        [before release];
#endif
        if (code == NO_DLL || code == NO_FUNCTION) {
            [self hearReasons:NO];
            // A program may end with such a code of its own accord. The loader says why.
            if (self->reasons[full]) {
                mast_container *c = NULL;
                if (in_place) mast.container_open([in_place UTF8String], &c);
                [self explain:full arguments:given container:c];
                mast.container_free(c);
            }
        }
        [kept release]; [full release]; [in_place release]; [given release];
        mast.release(process);
        self->running--;
        [self quitIfIdle];
    });
}

#ifdef MAST_APP_STUB
// The app's program, with the documents given to it as grants of its container.
- (void)startWithDocuments:(NSArray<NSURL *> *)documents {
    NSDictionary *info = [[NSBundle mainBundle] infoDictionary];
    NSString *program = info[@"MastProgram"];
    mast_container *container = NULL;
    if (!program || mast.container_open([info[@"MastContainer"] UTF8String], &container) != MAST_OK) {
        opened_something = YES;
        [self complain:@"The program's files are gone." about:program ?: @"" because:@"Its container was deleted. Install the program again to use it."];
        [self quitIfIdle];
        return;
    }
    NSMutableArray *arguments = [NSMutableArray arrayWithArray:info[@"MastArguments"] ?: @[]];
    for (NSURL *u in documents) {
        // A link: with the arguments that the program registered for its scheme, instead of the shortcut's.
        NSString *command = [u isFileURL] ? nil : info[@"MastLinks"][[[u scheme] lowercaseString]];
        if (command) { [arguments setArray:arguments_of(command, [u absoluteString])]; break; }
        if (![u isFileURL]) { [arguments addObject:[u absoluteString]]; continue; }
        char seen[4096];
        if (mast.container_grant(container, [[u path] fileSystemRepresentation], MAST_ACCESS_READ_WRITE, seen, sizeof seen) == MAST_OK)
            [arguments addObject:[NSString stringWithUTF8String:seen]];
    }
    // "Start in" of the shortcut that the app was made for, a Windows path. Only the program that this one starts reads it.
    NSString *start_in = info[@"MastStartIn"];
    if (start_in.length) setenv("MAST_START_IN", [start_in UTF8String], 1);
    if (![info[@"MastKind"] isEqual:@"own"]) { [self start:program arguments:arguments container:container]; mast.container_free(container); return; }
    opened_something = YES;
    running++;
    [self prepare:program container:container go:^{
        [self start:program arguments:arguments container:container];
        mast.container_free(container);
        self->running--;
        [self quitIfIdle];
    } no:^{ mast.container_free(container); self->running--; [self quitIfIdle]; }];
}
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)urls { [self startWithDocuments:urls]; }
- (void)chooseOrStart { if (!opened_something) [self startWithDocuments:@[]]; }

// Clicking the app while its program runs brings the program's windows forward.
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible {
    pid_t me = getpid();
    for (NSRunningApplication *r in [[NSWorkspace sharedWorkspace] runningApplications]) {
        struct kinfo_proc k; size_t size = sizeof k;
        int name[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, r.processIdentifier};
        if (sysctl(name, 4, &k, &size, NULL, 0) == 0 && size && k.kp_eproc.e_ppid == me)
            [r activateWithOptions:NSApplicationActivateAllWindows];
    }
    return NO;
}
#else
// Whether a downloaded program may run: asked once, before it runs for the first time. macOS asks that for its own programs only. The
// answer is kept with the file, so one that is downloaded again is asked about again.
- (BOOL)mayOpen:(NSString *)path {
    static const char *const kept = "framework.mast.opened";
    const char *file = [path fileSystemRepresentation];
    char mark[1024];
    ssize_t n = getxattr(file, "com.apple.quarantine", mark, sizeof mark - 1, 0, 0);
    if (n <= 0 || getxattr(file, kept, NULL, 0, 0, 0) >= 0) return YES;
    mark[n] = 0;
    // Flags, the time, the program that downloaded it, and an identifier.
    NSArray *parts = [[NSString stringWithUTF8String:mark] componentsSeparatedByString:@";"];
    NSString *by = parts.count > 2 && [parts[2] length] ? parts[2] : nil;
    char name[256];
    int is = mast.signer(file, name, sizeof name);
    note(is == 1 ? "signer" : is ? "badsigner" : "unsigned", is == 1 ? name : file, 0);
    BOOL yes = NO;
    const char *given = getenv("MAST_OPEN_ANSWER");
    if (given) yes = !strcmp(given, "open");
    else if (quiet()) yes = YES;
    else {
        NSAlert *alert = [[NSAlert alloc] init];
        [alert setMessageText:[NSString stringWithFormat:@"Open “%@”?", [path lastPathComponent]]];
        NSString *who = is == 1 ? [NSString stringWithFormat:@"It is signed by %s.", name]
            : is ? @"Its signature isn't valid: it was changed after it was signed, or its signer can't be verified. Open it only if you trust where it comes from."
            : @"It isn't signed, so nobody can say who made it. Open it only if you trust where it comes from.";
        [alert setInformativeText:[NSString stringWithFormat:@"%@\n\n%@ Windows programs can use your files in the folders that they are given.", by ? [NSString stringWithFormat:@"%@ downloaded this Windows program from the internet.", by] : @"This Windows program was downloaded from the internet.", who]];
        if (is < 0) [alert setAlertStyle:NSAlertStyleCritical];
        [alert addButtonWithTitle:@"Open"];
        [[alert addButtonWithTitle:@"Cancel"] setKeyEquivalent:@"\e"];
        [NSApp activateIgnoringOtherApps:YES];
        yes = [alert runModal] == NSAlertFirstButtonReturn;
        [alert release];
    }
    if (yes) setxattr(file, kept, "1", 1, 0, 0);
    else note("refused", file, 0);
    return yes;
}
- (void)tellInstalled:(NSString *)path {
    note("installed", [path fileSystemRepresentation], 0);
    if (quiet()) return;
    NSAlert *alert = [[NSAlert alloc] init];
    [alert setMessageText:@"Installed for all your Windows programs"];
    [alert setInformativeText:[NSString stringWithFormat:@"Every program finds what “%@” installed, from the next time it starts.", [path lastPathComponent]]];
    [NSApp activateIgnoringOtherApps:YES];
    [alert runModal];
    [alert release];
}
// Whether an installer whose signature can't be checked may change what every program uses. -1 is not to open it at all.
- (int)mayShare:(NSString *)path {
    const char *given = getenv("MAST_SHARE_ANSWER");
    if (given) return !strcmp(given, "all") ? 1 : !strcmp(given, "itself") ? 0 : -1;
    if (quiet()) return 0;
    NSAlert *alert = [[NSAlert alloc] init];
    [alert setMessageText:[NSString stringWithFormat:@"Install “%@” for all your Windows programs?", [path lastPathComponent]]];
    [alert setInformativeText:@"It says that it is an add-on that many programs share, but Mast can't verify who made it, as happens with old installers. What it installs would be loaded by every Windows program. Choose this only if you trust where it comes from.\n\nInstalled only for itself, it helps no other program."];
    [alert addButtonWithTitle:@"Only for Itself"];
    [alert addButtonWithTitle:@"For All Programs"];
    [[alert addButtonWithTitle:@"Cancel"] setKeyEquivalent:@"\e"];
    [NSApp activateIgnoringOtherApps:YES];
    NSModalResponse r = [alert runModal];
    [alert release];
    return r == NSAlertSecondButtonReturn ? 1 : r == NSAlertFirstButtonReturn ? 0 : -1;
}
- (void)open:(NSString *)path {
    opened_something = YES;
    if (![self mayOpen:path]) { [self quitIfIdle]; return; }
    int addon = mast.is_addon([path fileSystemRepresentation]);
    if (addon == 2) addon = [self mayShare:path];
    if (addon < 0) { [self quitIfIdle]; return; }
    mast_container *container = NULL;
    if ((addon == 1 ? mast.container_open("shared", &container) : mast.container_for([path fileSystemRepresentation], &container)) != MAST_OK) container = NULL;
    if (addon == 1) {
        // One after another: they write the same folders and registry, and Windows runs one installer at a time too.
        if (installing) [waiting addObject:path]; else [self start:path arguments:@[] container:container];
        mast.container_free(container);
        return;
    }
    running++;
    [self prepare:path container:container go:^{
        [self start:path arguments:@[] container:container];
        mast.container_free(container);
        self->running--;
        [self quitIfIdle];
    } no:^{ mast.container_free(container); self->running--; [self quitIfIdle]; }];
}
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)urls {
    // One that is refused, or can't start, doesn't end the app before the others had their turn.
    running++;
    for (NSURL *u in urls) if ([u isFileURL]) [self open:[u path]];
    running--;
    if (opened_something) [self quitIfIdle];
}
- (void)choose {
    [NSApp activateIgnoringOtherApps:YES];
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    [panel setMessage:@"Choose a Windows program to open."];
    [panel setAllowedContentTypes:@[[UTType typeWithIdentifier:@"com.microsoft.windows-executable"]]];
    if ([panel runModal] == NSModalResponseOK) { for (NSURL *u in [panel URLs]) [self open:[u path]]; }
    else [self quitIfIdle];
}
- (void)chooseOrStart { if (!opened_something) [self choose]; }
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible { [self choose]; return NO; }
#endif

// Adds a line to a container's list of apps, as host/bundles.m does under the same lock: a program that ends there may write it now.
static void add_to_list(NSString *place, NSString *line) {
    int lock = open([[place stringByAppendingPathComponent:@".mast.bundles.lock"] fileSystemRepresentation], O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock >= 0) flock(lock, LOCK_EX);
    int f = open([[place stringByAppendingPathComponent:@".mast.bundles"] fileSystemRepresentation], O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    const char *text = [[line stringByAppendingString:@"\n"] UTF8String];
    if (f >= 0) { if (write(f, text, strlen(text)) < 0) note("noask", [place fileSystemRepresentation], errno); close(f); }
    if (lock >= 0) close(lock);
}

// A container into the Trash, from where it can be put back, unless a program runs in it. Each has its registry's file locked.
static BOOL into_trash(NSString *place, NSString *trash) {
    int f = open([[place stringByAppendingPathComponent:@".mast.registry"] fileSystemRepresentation], O_RDONLY | O_CLOEXEC);
    if (f >= 0 && flock(f, LOCK_EX | LOCK_NB) != 0) { close(f); return NO; }
    NSFileManager *files = [NSFileManager defaultManager];
    BOOL gone = getenv("MAST_TRASH") ? [files moveItemAtPath:place toPath:[trash stringByAppendingPathComponent:[place lastPathComponent]] error:nil]
        : [files trashItemAtURL:[NSURL fileURLWithPath:place] resultingItemURL:nil error:nil];
    if (f >= 0) close(f);
    return gone;
}

// Apps of ~/Applications/Mast in the Trash: asked once each whether their container goes too, unless another of
// the container's apps is still in place.
- (void)askAboutTrash {
    NSFileManager *files = [NSFileManager defaultManager];
    const char *trash_given = getenv("MAST_TRASH");
    NSString *trash = trash_given ? [NSString stringWithUTF8String:trash_given] : [NSHomeDirectory() stringByAppendingPathComponent:@".Trash"];
    for (NSString *name in [files contentsOfDirectoryAtPath:trash error:nil]) {
        if (![name hasSuffix:@".app"]) continue;
        NSString *app = [trash stringByAppendingPathComponent:name];
        NSDictionary *info = [NSDictionary dictionaryWithContentsOfFile:[app stringByAppendingPathComponent:@"Contents/Info.plist"]];
        NSString *id = info[@"MastContainer"];
        // A launcher's game has its files with the launcher, which has its own app.
        if (!id || !info[@"MastProgram"] || [info[@"MastKind"] isEqual:@"game"]) continue;
        mast_container *c = NULL;
        if (mast.container_open([id UTF8String], &c) != MAST_OK) continue;
        NSString *place = [NSString stringWithUTF8String:mast.container_path(c)], *manifest = [place stringByAppendingPathComponent:@".mast.bundles"];
        NSString *list = [NSString stringWithContentsOfFile:manifest encoding:NSUTF8StringEncoding error:nil] ?: @"";
        NSString *mark = [NSString stringWithFormat:@"asked\t%@", info[@"CFBundleIdentifier"]];
        if ([list containsString:mark]) { mast.container_free(c); continue; }
        BOOL others = NO;
        for (NSString *line in [list componentsSeparatedByString:@"\n"])
            if ([line hasPrefix:@"app\t"] && [files fileExistsAtPath:[line componentsSeparatedByString:@"\t"][1]]) others = YES;
        // Not written down yet: once the other apps are in the Trash too, it is time to ask.
        if (others) { note("kept", [id UTF8String], 1); mast.container_free(c); continue; }
        // Return and Escape keep it: saved games may be nowhere else.
        const char *given = getenv("MAST_TRASH_ANSWER");
        BOOL remove = NO;
        if (given) remove = !strcmp(given, "trash");
        else if (!quiet()) remove = [self ask:[NSString stringWithFormat:@"Move the saved games and files of “%@” to the Trash too?", info[@"CFBundleName"]]
            text:@"Its app is in the Trash. What it saved and installed is still in its container on this Mac, also what other programs left in there. If you may play it again, keep them. You can put them back until you empty the Trash."
            buttons:@[@"Keep", @"Move to Trash"]] == 1;
        if (!remove) { add_to_list(place, mark); note("kept", [id UTF8String], 0); }
        // One that is in use is asked about again the next time.
        else if (into_trash(place, trash)) note("trashed", [id UTF8String], 0);
        else { note("kept", [id UTF8String], 2); if (!quiet()) [self ask:@"The files are still there" text:@"A program in the container is running, or the Mac didn't let Mast move it. Quit the program, then open Mast again." buttons:@[@"Close"]]; }
        mast.container_free(c);
    }
}

// Before macOS hands over the documents that the app was opened with, which comes ahead of applicationDidFinishLaunching.
- (void)applicationWillFinishLaunching:(NSNotification *)n {
    if (load_framework()) { [self listen]; return; }
    [self complain:@"Mast isn't installed." about:[[NSBundle mainBundle] bundlePath] because:@"mast.framework can't be found."];
    exit(1);
}
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    [self askAboutTrash];
    // Documents given at the launch arrive before this goes on; with none, the program starts, or Mast asks for one.
    const char *given = getenv("MAST_APP_OPEN");
#ifdef MAST_APP_STUB
    if (given && *given) {
        NSString *what = [NSString stringWithUTF8String:given];
        [self startWithDocuments:@[[what hasPrefix:@"/"] ? [NSURL fileURLWithPath:what] : [NSURL URLWithString:what]]];
        return;
    }
#else
    if (given && *given) {
        // More than one, as a selection in the Finder, with a line for each.
        NSMutableArray *urls = [NSMutableArray array];
        for (NSString *path in [[NSString stringWithUTF8String:given] componentsSeparatedByString:@"\n"]) [urls addObject:[NSURL fileURLWithPath:path]];
        [self application:NSApp openURLs:urls];
        return;
    }
#endif
    dispatch_async(dispatch_get_main_queue(), ^{ [self chooseOrStart]; });
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app { return NO; }

@end

int main(int count, char **arguments) {
    @autoreleasepool {
#ifndef MAST_APP_STUB
        // From launchd, see mast_watch_update: without a window or an icon in the Dock. It is this app that does it, not the command, so
        // what the user allowed Mast to read holds for it too.
        if (count == 2 && !strcmp(arguments[1], "--update-apps")) return load_framework() ? (int)mast.apps_update() : 1;
#endif
        NSApplication *app = [NSApplication sharedApplication];
        MastAppDelegate *delegate = [[MastAppDelegate alloc] init];
        [app setDelegate:delegate];
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [app run];
    }
    return 0;
}
