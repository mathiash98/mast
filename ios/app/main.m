// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Mast as an app for iPhone and iPad, for who works on it: a list of the Windows programs in its folder, and the screen of the one
// that runs, with touch, keyboards and mice. What programs print is on the screen too, and in Documents/mast.txt. docs/ios.md has how to
// build it and how it is used.

#import <UIKit/UIKit.h>

#include "../desktop.h"
#include "../ios.h"
#include "../jit.h"
#include "../layers.h"
#include "front.h"

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

// What programs print and what Mast and the app tell: all of it goes to the file by descriptors 1 and 2, so that the last words before an end
// are there too. The end of the file is on the screen.

static UITextView *text;
static void say(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *format, ...) {
    va_list more;
    va_start(more, format);
    vdprintf(1, format, more);
    va_end(more);
}
static void show_text(void) {
    static off_t shown;
    struct stat about;
    if (fstat(1, &about) || about.st_size == shown) return;
    char end[6000];
    shown = about.st_size;
    ssize_t have = pread(1, end, sizeof end - 1, shown < (off_t)sizeof end ? 0 : shown - (off_t)sizeof end + 1), n = 0;
    // A character may be cut at the beginning, and a program may print what is no UTF-8.
    for (ssize_t i = 0; i < have; i++) if (end[i] == '\n' || (end[i] >= 32 && end[i] < 127)) end[n++] = end[i];
    end[n] = 0;
    text.text = [NSString stringWithUTF8String:end];
    [text scrollRangeToVisible:NSMakeRange(n ? (NSUInteger)n - 1 : 0, 1)];
}
static void why_it_stops(NSException *e) { say("The app stops: %s: %s\n", e.name.UTF8String, e.reason.UTF8String); }

// Memory for translated code, see ios/jit.h.

// Who gives it: StikDebug, or a debugger that somebody attaches from a computer. Without it programs are interpreted.
enum { STIKDEBUG, COMPUTER, NOBODY, GIVERS };
static NSString *const givers[] = {@"Translated, by StikDebug", @"Translated, by a computer's debugger", @"Interpreted"};
static int giver;
static BOOL open_stikdebug(void) {
    NSData *script = [NSData dataWithContentsOfFile:[NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"debugger.js"]];
    const char *data = [script base64EncodedStringWithOptions:0].UTF8String;
    NSMutableString *url = [[NSMutableString alloc] init];
    [url appendFormat:@"stikdebug://enable-jit?bundle-id=%s&pid=%d&script-data=", NSBundle.mainBundle.bundleIdentifier.UTF8String, getpid()];
    if (!data) return NO;
    // In a URL's query these three mean something else.
    for (size_t n; *data; data += n) {
        n = strcspn(data, "+/=");
        [url appendFormat:@"%.*s", (int)n, data];
        if (data[n]) [url appendFormat:@"%%%02X", data[n++]];
    }
    __block BOOL opened = NO;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_main_queue(), ^{
        [UIApplication.sharedApplication openURL:[NSURL URLWithString:url] options:@{} completionHandler:^(BOOL good) {
            opened = good;
            dispatch_semaphore_signal(done);
        }];
    });
    dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC));
    return opened;
}
static void get_jit(void) {
    static const char *const why[] = {
        "The program is translated.\n", "no debugger is attached", "the debugger gave no memory", "the memory can't be written", "code doesn't run in the memory",
        "the processor lacks what the translated code needs",
    };
    int error = mast_ios_get_jit();
    if (error == 1 && giver == STIKDEBUG && !open_stikdebug()) say("StikDebug couldn't be opened.\n");
    else if (error == 1) {
        say(giver == STIKDEBUG ? "Waiting for StikDebug. Come back here when it is done.\n" : "Waiting for a debugger, for process %d.\n", getpid());
        // A debugger that is attached has to go on before it can answer.
        for (int i = 0; i < 1200 && !mast_ios_debugged(); i++) usleep(100000);
        if (mast_ios_debugged()) usleep(1500000);
        error = mast_ios_get_jit();
    }
    if (error) say("The program is interpreted, which is slow: %s.\n", why[error]);
    else say("%s", why[0]);
}

// The programs: those of 64 bits in Documents/Programs, up to four folders deep.

static NSMutableArray<NSString *> *programs;
static NSString *folder;
static int is_program(const char *path) {
    unsigned char head[64], signature[6] = "";
    int f = open(path, O_RDONLY | O_CLOEXEC);
    if (f < 0) return 0;
    if (pread(f, head, sizeof head, 0) == sizeof head && head[0] == 'M' && head[1] == 'Z') pread(f, signature, sizeof signature, *(uint32_t *)(head + 60));
    close(f);
    return !memcmp(signature, "PE\0\0\x64\x86", 6);
}
static void look_in(NSString *path, NSString *name, int deeper) {
    DIR *d = opendir(path.fileSystemRepresentation);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        NSString *part = e->d_name[0] == '.' ? nil : [NSString stringWithUTF8String:e->d_name];
        if (!part) continue;
        NSString *one = [path stringByAppendingPathComponent:part], *called = [name stringByAppendingPathComponent:part];
        struct stat about;
        if (stat(one.fileSystemRepresentation, &about)) continue;
        size_t n = strlen(e->d_name);
        if (S_ISDIR(about.st_mode)) { if (deeper) look_in(one, called, deeper - 1); }
        else if (n > 4 && !strcasecmp(e->d_name + n - 4, ".exe") && is_program(one.fileSystemRepresentation)) [programs addObject:called];
    }
    closedir(d);
}
static void look(void) {
    [programs removeAllObjects];
    look_in(folder, @"", 4);
    [programs sortUsingComparator:^(NSString *a, NSString *b) {
        int order = strcasecmp(a.UTF8String, b.UTF8String);
        return (NSComparisonResult)(order > 0) - (NSComparisonResult)(order < 0);
    }];
}

static BOOL running;
static void show_menu(void);
static void *run(void *given) {
    @autoreleasepool {
        NSString *program = CFBridgingRelease(given);
        NSString *home = NSHomeDirectory(), *bundle = NSBundle.mainBundle.bundlePath;
        say("%s\n", program.UTF8String);
        if (giver != NOBODY) get_jit();
        mast_ios_translate(giver != NOBODY);
        int status = 0;
        int error = mast_ios_run([home stringByAppendingPathComponent:@"Documents/Windows"].fileSystemRepresentation,
                                 [bundle stringByAppendingPathComponent:@"mast"].fileSystemRepresentation, [folder stringByAppendingPathComponent:program].fileSystemRepresentation, 0,
                                 0, &status);
        if (error) say("The program couldn't be run: %s.\n\n", strerror(error));
        else say("The program ended with %d (0x%x).\n\n", status, (unsigned)status);
        dispatch_async(dispatch_get_main_queue(), ^{ running = NO; show_menu(); });
    }
    return 0;
}

// The screen of the programs: its size in their points, and where the app's view has it.

static UIViewController *controller;
static UIView *desktop;
static int across, down;
static double scale_of(double *left, double *top) {
    CGSize all = desktop.bounds.size;
    double scale = all.width / across < all.height / down ? all.width / across : all.height / down;
    *left = (all.width - across * scale) / 2;
    *top = (all.height - down * scale) / 2;
    return scale;
}

// The layers that bridges draw in. What a thread without a run loop changes needs a transaction, or it isn't shown.
static id<MTLDevice> gpu(void) {
    static id<MTLDevice> device;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ device = MTLCreateSystemDefaultDevice(); });
    return device;
}
static void changing(void) {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
}
static void changed(void) {
    [CATransaction commit];
    if (!pthread_main_np()) [CATransaction flush];
}
static void *make_layer(int width, int height) {
    changing();
    CAMetalLayer *l = [[CAMetalLayer alloc] init];
    l.device = gpu();
    l.opaque = YES;
    l.contentsGravity = @"resize";
    l.drawableSize = (CGSize){width, height};
    changed();
    return (__bridge_retained void *)l;
}
static void configure_layer(void *layer, const mbi_layer_config *config) {
    CAMetalLayer *l = (__bridge CAMetalLayer *)layer;
    changing();
    if (config->pixel_format) l.pixelFormat = (MTLPixelFormat)config->pixel_format;
    if (config->drawable_width && config->drawable_height) l.drawableSize = (CGSize){config->drawable_width, config->drawable_height};
    if (config->drawable_count == 2 || config->drawable_count == 3) l.maximumDrawableCount = config->drawable_count;
    l.opaque = config->opaque != 0;
    CFStringRef name = kCGColorSpaceSRGB;
    switch (config->color_space) {
    case MBI_COLOR_SCRGB_LINEAR: name = kCGColorSpaceExtendedLinearSRGB; break;
    case MBI_COLOR_HDR10_PQ: name = kCGColorSpaceITUR_2100_PQ; break;
    case MBI_COLOR_BT2020: name = kCGColorSpaceITUR_2020; break;
    case MBI_COLOR_SRGB_LINEAR: name = kCGColorSpaceLinearSRGB; break;
    default: break;
    }
    CGColorSpaceRef space = CGColorSpaceCreateWithName(name);
    l.colorspace = space;
    CGColorSpaceRelease(space);
    changed();
}
static void keep_layer(void *layer) { CFRetain(layer); }
static void let_layer_go(void *layer) { CFRelease(layer); }
static uint64_t gpu_number(void) { return [gpu() registryID]; }
static void place_layer(void *layer, const MastLayerPlace *p) {
    CAMetalLayer *l = (__bridge CAMetalLayer *)layer;
    if (p->gone) { [l removeFromSuperlayer]; return; }
    double left, top, scale = scale_of(&left, &top);
    if (![l superlayer]) [desktop.layer addSublayer:l];
    l.hidden = !p->visible;
    if (p->visible) l.frame = CGRectMake(left + p->x * scale, top + p->y * scale, p->width * scale, p->height * scale);
}

// Every engine hands its work to Metal by the same few methods. The app puts its own before them, which wait while it is in the
// background: see front.h.
static void (*commit_buffer)(id, SEL), (*commit_some)(id, SEL, const id __unsafe_unretained *, NSUInteger);
static void (*commit_with)(id, SEL, const id __unsafe_unretained *, NSUInteger, id);
static void buffer_committed(id self, SEL s) {
    front_begin(!pthread_main_np());
    [(id<MTLCommandBuffer>)self addScheduledHandler:^(id<MTLCommandBuffer> b) { front_end(); }];
    commit_buffer(self, s);
}
// Metal 4 doesn't say when work has reached the GPU, only that its call is over.
static void some_committed(id self, SEL s, const id __unsafe_unretained *all, NSUInteger n) {
    front_begin(!pthread_main_np());
    commit_some(self, s, all, n);
    front_end();
}
static void with_committed(id self, SEL s, const id __unsafe_unretained *all, NSUInteger n, id options) {
    front_begin(!pthread_main_np());
    commit_with(self, s, all, n, options);
    front_end();
}
static void *put_before(id object, NSString *method, void *ours, void *theirs) {
    Method m = class_getInstanceMethod(object_getClass(object), NSSelectorFromString(method));
    if (!m) return 0;
    *(void **)theirs = (void *)method_getImplementation(m);
    return (void *)method_setImplementation(m, (IMP)ours);
}
static void mind_the_front(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        put_before([[gpu() newCommandQueue] commandBuffer], @"commit", (void *)buffer_committed, &commit_buffer);
        if (![(id)gpu() respondsToSelector:NSSelectorFromString(@"newMTL4CommandQueue")]) return;
        // Either may call the other, and is then counted twice, which does no harm.
        id queue = [gpu() newMTL4CommandQueue];
        put_before(queue, @"commit:count:options:", (void *)with_committed, &commit_with);
        put_before(queue, @"commit:count:", (void *)some_committed, &commit_some);
    });
}

static CGImageRef image_of(const uint32_t *pixels, int width, int height, uint32_t alpha) {
    static CGColorSpaceRef space;
    if (!space) space = CGColorSpaceCreateDeviceRGB();
    size_t row = 4 * (size_t)width;
    CFDataRef data = CFDataCreate(0, (const UInt8 *)pixels, (CFIndex)(row * (size_t)height));
    CGDataProviderRef from = CGDataProviderCreateWithCFData(data);
    CGImageRef image = CGImageCreate((size_t)width, (size_t)height, 8, 32, row, space, kCGBitmapByteOrder32Little | alpha, from, 0, 0, 0);
    CGDataProviderRelease(from);
    CFRelease(data);
    return image;
}

// A mouse. While a program is on the screen the app asks for the system's pointer: that one hides then and stays where it is, the mouse
// tells how far it went, and the program's pointer is drawn here.
static BOOL playing, has_mouse;
static CALayer *pointer;
static BOOL is_locked(void) { return desktop.window.windowScene.pointerLockState.locked; }
// The parts of a movement that are less than one stay for the next.
static int whole(double *rest, double much) {
    *rest += much;
    int n = (int)*rest;
    *rest -= n;
    return n;
}
static void listen_to_button(GCControllerButtonInput *button, int number) {
    button.pressedChangedHandler = ^(GCControllerButtonInput *b, float value, BOOL pressed) { if (!pressed || is_locked()) mast_ios_mouse_button(number, pressed); };
}
static void watch_mouse(void) {
    static GCMouse *known;
    GCMouse *now = GCMouse.current;
    if (now == known) return;
    known = now;
    has_mouse = now != nil;
    GCMouseInput *input = now.mouseInput;
    input.mouseMovedHandler = ^(GCMouseInput *i, float right, float up) {
        static double x, y;
        if (is_locked()) mast_ios_mouse(whole(&x, right), whole(&y, -up));
    };
    listen_to_button(input.leftButton, 1);
    listen_to_button(input.rightButton, 2);
    listen_to_button(input.middleButton, 3);
    for (NSUInteger i = 0; i < input.auxiliaryButtons.count && i < 2; i++) listen_to_button(input.auxiliaryButtons[i], 4 + (int)i);
    // On iOS the first number is the wheel's, less than 0 away from the person, and the second is sideways.
    input.scroll.valueChangedHandler = ^(GCControllerDirectionPad *pad, float first, float second) {
        static double x, y;
        if (is_locked()) mast_ios_mouse_wheel(whole(&x, 120 * second), whole(&y, -120 * first));
    };
    [controller setNeedsUpdateOfPrefersPointerLocked];
}
static void show_pointer(void) {
    static MastCursor cursor;
    int number = cursor.number, seen = has_mouse && is_locked() && mast_ios_cursor(&cursor);
    if (!pointer) {
        pointer = [[CALayer alloc] init];
        pointer.zPosition = 1000;
        [desktop.layer addSublayer:pointer];
    }
    pointer.hidden = !seen;
    if (!seen) return;
    double left, top, scale = scale_of(&left, &top);
    if (cursor.number != number && cursor.pixels) pointer.contents = CFBridgingRelease(image_of(cursor.pixels, cursor.width, cursor.height, kCGImageAlphaPremultipliedFirst));
    pointer.frame = CGRectMake(left + (cursor.x - cursor.hot_x) * scale, top + (cursor.y - cursor.hot_y) * scale, cursor.width * scale, cursor.height * scale);
}

// The app's own controller. For a program the system's bars go, a swipe from an edge is the program's first, and the screen lies.
@interface Controller : UIViewController
@end
@implementation Controller
- (BOOL)prefersPointerLocked { return playing && has_mouse; }
- (BOOL)prefersStatusBarHidden { return playing; }
- (BOOL)prefersHomeIndicatorAutoHidden { return playing; }
- (NSUInteger)supportedInterfaceOrientations { return playing ? UIInterfaceOrientationMaskLandscape : UIInterfaceOrientationMaskAll; }
- (NSUInteger)preferredScreenEdgesDeferringSystemGestures { return playing ? UIRectEdgeAll : 0; }
@end

// What the display has for programs. One of 120 Hz changes between that and less as it likes, and programs count on a rate.
enum { REFRESHES = 60 };
@interface Desktop : UIView <UIKeyInput>
@end
@implementation Desktop {
    double _x, _y;
    int _button, _wait;
    BOOL _held, _keyboard;
    UIView *_none;
    UIAlertController *_box;
    int _question;
    unsigned _times;
}
- (void)refresh:(CADisplayLink *)link {
    BOOL shown = mast_ios_windows() > 0;
    if (!shown && _times++ % 10 == 0) show_text();
    [self ask];
    mast_ios_refreshed(mach_absolute_time(), REFRESHES);
    watch_mouse();
    changing();
    mast_ios_layers(place_layer);
    show_pointer();
    changed();
    if (shown != playing) {
        playing = shown;
        self.hidden = !shown;
        if (shown) [self becomeFirstResponder];
        [controller setNeedsUpdateOfPrefersPointerLocked];
        [controller setNeedsStatusBarAppearanceUpdate];
        [controller setNeedsUpdateOfHomeIndicatorAutoHidden];
        [controller setNeedsUpdateOfSupportedInterfaceOrientations];
        [controller setNeedsUpdateOfScreenEdgesDeferringSystemGestures];
    }
    if (_wait && !--_wait) [self press];
    int width, height;
    const uint32_t *pixels = shown ? mast_ios_frame(&width, &height) : 0;
    if (pixels) self.layer.contents = CFBridgingRelease(image_of(pixels, width, height, kCGImageAlphaNoneSkipFirst));
}
// A message box of the program's.
- (void)ask {
    MastQuestion q;
    int number = mast_ios_question(&q);
    if (number == _question) return;
    if (_box) [_box dismissViewControllerAnimated:NO completion:nil];
    _box = nil;
    _question = number;
    if (!number) return;
    _box = [UIAlertController alertControllerWithTitle:[NSString stringWithCharacters:q.title length:(NSUInteger)q.title_length]
                                               message:[NSString stringWithCharacters:q.text length:(NSUInteger)q.text_length] preferredStyle:UIAlertControllerStyleAlert];
    for (int i = 0; i < q.buttons; i++)
        [_box addAction:[UIAlertAction actionWithTitle:[NSString stringWithUTF8String:q.names[i]] style:0 handler:^(UIAlertAction *a) { mast_ios_answer(number, i); }]];
    [controller presentViewController:_box animated:NO completion:nil];
}

// Touch is the mouse: one finger is its left button, and two are the right one, so the first waits a little for a second.
- (void)take:(UITouch *)touch {
    CGPoint p = [touch locationInView:self];
    double left, top, scale = scale_of(&left, &top);
    if (scale <= 0) return;
    _x = (p.x - left) / scale;
    _y = (p.y - top) / scale;
}
- (void)press {
    _wait = 0;
    _held = YES;
    mast_ios_pointer(1, _button, _x, _y);
}
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    UITouch *touch = touches.anyObject;
    if (_held) return;
    // A mouse that the system kept.
    if (touch.type == UITouchTypeIndirectPointer) {
        [self take:touch];
        _button = event.buttonMask & UIEventButtonMaskSecondary ? 2 : 1;
        [self press];
        return;
    }
    if (!_wait) [self take:touch];
    _button = _wait || touches.count > 1 ? 2 : 1;
    if (_button == 2) [self press];
    else _wait = 6;
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    if (_button == 2) return;
    double x = _x, y = _y;
    [self take:touches.anyObject];
    if (_wait) {
        // It has gone far enough to be one finger that draws, from where it was put down.
        double to_x = _x, to_y = _y;
        _x = x;
        _y = y;
        if ((to_x - x) * (to_x - x) + (to_y - y) * (to_y - y) < 36) return;
        [self press];
        _x = to_x;
        _y = to_y;
    }
    if (_held) mast_ios_pointer(0, _button, _x, _y);
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    if (_wait) [self press];
    if (_held) mast_ios_pointer(2, _button, _x, _y);
    _held = NO;
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { [self touchesEnded:touches withEvent:event]; }

// Keys, of a keyboard that is attached and of the one on the screen, which shows only while it is asked for.
- (BOOL)canBecomeFirstResponder { return YES; }
- (id)inputView {
    if (!_none) _none = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 0, 0)];
    return _keyboard ? nil : _none;
}
- (void)toggle {
    _keyboard = !_keyboard;
    [self reloadInputViews];
    [self becomeFirstResponder];
}
- (BOOL)hasText { return YES; }
- (void)insertText:(NSString *)more { for (NSUInteger i = 0; i < more.length; i++) mast_ios_type([more characterAtIndex:i]); }
- (void)deleteBackward { mast_ios_type(8); }
- (NSInteger)autocorrectionType { return 1; } // none, and none of the next two
- (NSInteger)autocapitalizationType { return 0; }
- (NSInteger)spellCheckingType { return 1; }
- (void)keys:(NSSet<UIPress *> *)presses down:(BOOL)pressed {
    for (UIPress *press in presses) {
        UIKey *key = press.key;
        if (!key) continue;
        NSInteger held = key.modifierFlags;
        int modifiers = (held & UIKeyModifierShift ? 1 : 0) | (held & UIKeyModifierControl ? 2 : 0) | (held & UIKeyModifierAlternate ? 4 : 0);
        // For keys such as the arrows there is a name in place of a character: "UIKeyInputUpArrow".
        mast_ios_key((int)key.keyCode, pressed, 0, key.characters.length == 1 ? [key.characters characterAtIndex:0] : 0, modifiers);
    }
}
- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event { [self keys:presses down:YES]; }
- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event { [self keys:presses down:NO]; }
- (void)pressesCancelled:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event { [self keys:presses down:NO]; }
@end

// The menu: the programs, who translates them, and a controller on the screen, which the system draws.

static UIScrollView *menu;
static GCVirtualController *pad;
enum { WHO, PAD, AGAIN, FIRST }; // the lines of the menu, and then the programs
@interface Menu : NSObject
@end
@implementation Menu
- (void)chosen:(UIButton *)line {
    if (line.tag >= FIRST) {
        NSUInteger which = (NSUInteger)(line.tag - FIRST);
        if (running || which >= programs.count) return;
        running = YES;
        pthread_t thread;
        void *program = (void *)CFBridgingRetain(programs[which]);
        if (pthread_create(&thread, 0, run, program)) { running = NO; CFRelease(program); }
        else pthread_detach(thread);
    } else if (line.tag == WHO) giver = (giver + 1) % GIVERS;
    else if (line.tag == PAD && pad) {
        [pad disconnect];
        pad = nil;
    } else if (line.tag == PAD) {
        GCVirtualControllerConfiguration *how = [[GCVirtualControllerConfiguration alloc] init];
        NSMutableSet *parts = [NSMutableSet set];
        NSString *const all[] = {GCInputLeftThumbstick, GCInputRightThumbstick, GCInputButtonA, GCInputButtonB, GCInputButtonX, GCInputButtonY,
                                 GCInputLeftShoulder, GCInputRightShoulder, GCInputLeftTrigger, GCInputRightTrigger};
        for (size_t i = 0; i < sizeof all / sizeof *all; i++) [parts addObject:all[i]];
        how.elements = parts;
        pad = [[GCVirtualController alloc] initWithConfiguration:how];
        [pad connectWithReplyHandler:^(NSError *error) { if (error) say("The system has no controller for the screen: %s\n", error.localizedDescription.UTF8String); }];
    }
    show_menu();
}
@end
static void show_menu(void) {
    static Menu *target;
    if (!target) target = [[Menu alloc] init];
    [menu removeFromSuperview];
    menu = nil;
    UIView *back = controller.view;
    CGSize all = back.bounds.size;
    UIEdgeInsets in = back.safeAreaInsets;
    // The text has the whole view while a program runs, and else what the menu leaves.
    double wide = all.width < 540 ? all.width - 40 : 500, top = in.top + 130;
    text.frame = CGRectMake(in.left + 16, in.top, all.width - in.left - in.right - 32, running ? all.height - in.top - in.bottom : 125);
    text.autoresizingMask = UIViewAutoresizingFlexibleWidth | (running ? UIViewAutoresizingFlexibleHeight : 0);
    if (running) return;
    look();
    menu = [[UIScrollView alloc] initWithFrame:CGRectMake((all.width - wide) / 2, top, wide, all.height - top - in.bottom)];
    menu.autoresizingMask = UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleRightMargin | UIViewAutoresizingFlexibleHeight;
    menu.backgroundColor = UIColor.blackColor;
    menu.contentSize = (CGSize){wide, 60 * (double)(FIRST + programs.count)};
    for (NSUInteger i = 0; i < FIRST + programs.count; i++) {
        UIButton *line = [UIButton buttonWithType:0];
        line.frame = CGRectMake(0, 60 * (double)i, wide, 50);
        line.backgroundColor = [UIColor colorWithWhite:i < FIRST ? 0.15 : 0.3 alpha:1];
        line.tag = (NSInteger)i;
        [line setTitle:i == WHO ? givers[giver] : i == PAD ? (pad ? @"A controller on the screen: on" : @"A controller on the screen: off") : i == AGAIN ? @"Look for programs again" : programs[i - FIRST]
              forState:0];
        [line addTarget:target action:@selector(chosen:) forControlEvents:UIControlEventTouchUpInside];
        [menu addSubview:line];
    }
    [back addSubview:menu];
}

@interface SceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (strong) UIWindow *window;
@end
@implementation SceneDelegate
- (void)sceneDidEnterBackground:(UIScene *)scene { front_leave(1000); }
- (void)sceneWillEnterForeground:(UIScene *)scene {
    front_return();
    // ios/audio/device.m listens to this: the system may stop the sound and not say when it can go on.
    [NSNotificationCenter.defaultCenter postNotificationName:@"MastIsBack" object:nil];
}
- (void)scene:(UIWindowScene *)scene willConnectToSession:(id)session options:(id)options {
    static const MastLayerKind kind = {make_layer, configure_layer, keep_layer, let_layer_go, gpu_number};
    self.window = [[UIWindow alloc] initWithWindowScene:scene];
    controller = [[Controller alloc] init];
    self.window.rootViewController = controller;
    [self.window makeKeyAndVisible];
    UIView *back = controller.view;
    back.backgroundColor = UIColor.blackColor;
    UIEdgeInsets in = self.window.safeAreaInsets;
    CGRect all = back.bounds;
    all.origin.x += in.left;
    all.origin.y += in.top;
    all.size.width -= in.left + in.right;
    all.size.height -= in.top + in.bottom;
    // The screen lies on its side for programs, and a phone's is given as a larger one, as their windows need.
    double longer = all.size.width > all.size.height ? all.size.width : all.size.height, shorter = all.size.width + all.size.height - longer;
    double more = shorter < 640 ? 640 / shorter : 1;
    across = (int)(longer * more);
    down = (int)(shorter * more);
    mast_ios_screen(across, down);
    mast_ios_layer_kind(&kind);
    mind_the_front();

    text = [[UITextView alloc] initWithFrame:all]; // show_menu places it
    text.backgroundColor = UIColor.blackColor;
    text.textColor = UIColor.whiteColor;
    text.font = [UIFont monospacedSystemFontOfSize:13 weight:0];
    text.editable = NO;
    [back addSubview:text];

    Desktop *screen = [[Desktop alloc] initWithFrame:all];
    desktop = screen;
    screen.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    screen.backgroundColor = UIColor.blackColor;
    screen.contentMode = UIViewContentModeScaleAspectFit;
    screen.multipleTouchEnabled = YES;
    screen.clipsToBounds = YES;
    screen.hidden = YES;
    screen.layer.magnificationFilter = @"nearest";
    [back addSubview:screen];
    UIButton *keyboard = [UIButton buttonWithType:0];
    keyboard.frame = CGRectMake(all.size.width - 110, all.size.height - 40, 100, 36);
    keyboard.autoresizingMask = UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleTopMargin;
    keyboard.backgroundColor = [UIColor colorWithWhite:0.2 alpha:0.6];
    [keyboard setTitle:@"Keyboard" forState:0];
    [keyboard addTarget:screen action:@selector(toggle) forControlEvents:UIControlEventTouchUpInside];
    keyboard.layer.zPosition = 900; // above the layers of bridges
    [screen addSubview:keyboard];

    CADisplayLink *link = [CADisplayLink displayLinkWithTarget:screen selector:@selector(refresh:)];
    link.preferredFramesPerSecond = REFRESHES;
    [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    say("Mast. Put each program's folder into this app's folder Programs with the Files app.\n\n");
    show_menu();
}
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@end
@implementation AppDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options { return YES; }
@end

int main(int count, char **arguments) {
    @autoreleasepool {
        NSString *documents = [NSHomeDirectory() stringByAppendingPathComponent:@"Documents"];
        folder = [documents stringByAppendingPathComponent:@"Programs"];
        programs = [NSMutableArray arrayWithCapacity:16];
        mkdir(documents.fileSystemRepresentation, 0700);
        mkdir(folder.fileSystemRepresentation, 0700);
        mkdir([documents stringByAppendingPathComponent:@"Windows"].fileSystemRepresentation, 0700);
        // The text of the time before stays too, which may have ended in the middle.
        const char *told = [documents stringByAppendingPathComponent:@"mast.txt"].fileSystemRepresentation;
        rename(told, [documents stringByAppendingPathComponent:@"mast-before.txt"].fileSystemRepresentation);
        int file = open(told, O_RDWR | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0600);
        if (file >= 0) {
            dup2(file, 1);
            dup2(file, 2);
            close(file);
        }
        NSSetUncaughtExceptionHandler(why_it_stops);
        return UIApplicationMain(count, arguments, nil, @"AppDelegate");
    }
}
