// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// host/web.m: the page that Windows' web browser control shows, see runtime/src/webview.rt. The Mac's WebKit draws it, in a view
// above what the program draws, where the control's window is; the mouse and the keyboard go to it as in any app.
//
// - mast_web_told is the runtime's side, UI_WEB. What it is told is done on AppKit's thread, in order.
// - What happens to the page goes back with mast_ui_web_event. Before a page is left for another the runtime is asked, for the
//   program may say no; the page waits for ANSWER.
//
// WebKit is loaded with the first control: most programs have none. Cookies and the like are kept in memory, and end with the program.
//
// Built without ARC.

#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>
#include <dlfcn.h>
#include <pthread.h>
#include "host/web.h"

extern void mast_ui_work(void (^work)(void));
extern NSView *mast_ui_view_of(uint64_t slot);

// What the runtime tells, and what it is told. `runtime/src/webview.rt` has the same numbers.
enum { NEW = 1, LOAD, OPEN_FILE, HTML, SCRIPT, PLACE, ANSWER, STOP, RELOAD, BACK, FORWARD, CLOSE };
enum { ASKS = 1, COMMITTED, DONE, FAILED, TITLE, PROGRESS, HISTORY, NEW_WINDOW };

@interface MastWeb : NSObject <WKNavigationDelegate, WKUIDelegate> {
@public
    uint64_t control;
    WKWebView *view;
    // What the page is in, which cuts off what the program's windows would.
    NSView *frame;
    // A file of the program's: where it is on the Mac, and what the program calls it.
    NSURL *file;
    NSString *name;
    // The questions that wait for an answer.
    NSMutableDictionary *questions;
    uint64_t asked;
    // A page that the program writes itself, which it hears nothing of, and one that waits for another to end.
    WKNavigation *written;
    NSString *waiting;
    BOOL loads, offline, watched;
}
@end

static NSMutableDictionary *controls;

static void tell(MastWeb *w, uint64_t what, uint64_t number, NSString *text) {
    NSData *d = [text dataUsingEncoding:NSUTF8StringEncoding];
    void *block = NULL;
    // The runtime gives it back.
    if ([d length]) { block = malloc([d length]); memcpy(block, [d bytes], [d length]); }
    uint64_t id = w->control, size = [d length];
    static dispatch_queue_t telling;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ telling = dispatch_queue_create("mast.web", DISPATCH_QUEUE_SERIAL); });
    // Not from here: whoever has the runtime's lock may be at something long.
    dispatch_async(telling, ^{ mast_ui_web_event(id, what, number, (uint64_t)block, size); });
}

@implementation MastWeb
- (void)dealloc {
    [file release]; [name release]; [questions release]; [written release]; [waiting release];
    [super dealloc];
}
// A page's address as the program knows it.
- (NSString *)called:(NSURL *)url {
    if (!url) return @"about:blank";
    if (file && [url isFileURL] && [[url path] isEqualToString:[file path]]) {
        NSString *place = [url fragment];
        return [place length] ? [name stringByAppendingFormat:@"#%@", place] : name;
    }
    return [url absoluteString];
}
- (void)write:(NSString *)text {
    if (loads) { [waiting release]; waiting = [text copy]; return; }
    [written release];
    written = [[view loadHTMLString:text baseURL:nil] retain];
}
- (void)over {
    loads = NO;
    if (!waiting) return;
    NSString *text = [waiting autorelease];
    waiting = nil;
    [self write:text];
}
- (void)history { tell(self, HISTORY, ([view canGoBack] ? 1 : 0) | ([view canGoForward] ? 2 : 0), nil); }

- (void)webView:(WKWebView *)v decidePolicyForNavigationAction:(WKNavigationAction *)a decisionHandler:(void (^)(WKNavigationActionPolicy))decide {
    NSURL *url = [[a request] URL];
    WKFrameInfo *to = [a targetFrame];
    // Without a network only what the program has itself is shown.
    BOOL own = [url isFileURL] || [[url scheme] isEqualToString:@"about"] || [[url scheme] isEqualToString:@"data"];
    if (offline && !own) { decide(WKNavigationActionPolicyCancel); if (to && [to isMainFrame]) { [self over]; tell(self, FAILED, 0, [self called:url]); } return; }
    // One for a new window is told by createWebView. Frames in the page and what the program writes aren't asked about.
    if (!to || ![to isMainFrame] || (!loads && [a navigationType] == WKNavigationTypeOther && [[url scheme] isEqualToString:@"about"])) { decide(WKNavigationActionPolicyAllow); return; }
    uint64_t number = ++asked;
    [questions setObject:[[decide copy] autorelease] forKey:@(number)];
    tell(self, ASKS, number, [self called:url]);
}
- (void)webView:(WKWebView *)v didStartProvisionalNavigation:(WKNavigation *)n { if (n != written) loads = YES; }
- (void)webView:(WKWebView *)v didCommitNavigation:(WKNavigation *)n { if (n != written) tell(self, COMMITTED, 0, [self called:[v URL]]); }
- (void)webView:(WKWebView *)v didFinishNavigation:(WKNavigation *)n {
    if (n == written) return;
    [self history];
    tell(self, DONE, 0, [self called:[v URL]]);
    [self over];
}
- (void)failed:(NSError *)e of:(WKNavigation *)n {
    if (n == written) return;
    NSURL *url = [[e userInfo] objectForKey:NSURLErrorFailingURLErrorKey];
    // One that was cancelled ended because another began, or because the program said no.
    if ([e code] != NSURLErrorCancelled && !([[e domain] isEqualToString:@"WebKitErrorDomain"] && [e code] == 102)) tell(self, FAILED, (uint64_t)(int64_t)[e code], [self called:url]);
    [self over];
}
- (void)webView:(WKWebView *)v didFailProvisionalNavigation:(WKNavigation *)n withError:(NSError *)e { [self failed:e of:n]; }
- (void)webView:(WKWebView *)v didFailNavigation:(WKNavigation *)n withError:(NSError *)e { [self failed:e of:n]; }
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)v { [self over]; tell(self, FAILED, 0, [self called:[v URL]]); }
- (WKWebView *)webView:(WKWebView *)v createWebViewWithConfiguration:(WKWebViewConfiguration *)c forNavigationAction:(WKNavigationAction *)a windowFeatures:(WKWindowFeatures *)f {
    if (!offline) tell(self, NEW_WINDOW, 0, [self called:[[a request] URL]]);
    return nil;
}
- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)o change:(NSDictionary *)change context:(void *)context {
    if ([path isEqualToString:@"title"]) { if ([[view title] length]) tell(self, TITLE, 0, [view title]); }
    else if (loads) tell(self, PROGRESS, (uint64_t)([view estimatedProgress] * 100), nil);
}
@end

// On AppKit's thread from here on.

static BOOL ready(void) {
    static int there;
    if (!there) there = dlopen("/System/Library/Frameworks/WebKit.framework/WebKit", RTLD_LAZY | RTLD_GLOBAL) && NSClassFromString(@"WKWebView") ? 1 : -1;
    return there > 0;
}
static void begin(uint64_t id) {
    if (!ready()) return;
    if (!controls) controls = [[NSMutableDictionary alloc] init];
    const char *network = getenv("MAST_NETWORK");
    MastWeb *w = [[MastWeb alloc] init];
    w->control = id;
    w->offline = network && !strcmp(network, "off");
    w->questions = [[NSMutableDictionary alloc] init];
    WKWebViewConfiguration *c = [[NSClassFromString(@"WKWebViewConfiguration") alloc] init];
    [c setWebsiteDataStore:[NSClassFromString(@"WKWebsiteDataStore") nonPersistentDataStore]];
    [[c preferences] setJavaScriptCanOpenWindowsAutomatically:NO];
    // A script could reach the network in ways that nobody is asked about.
    if (w->offline) [[c defaultWebpagePreferences] setAllowsContentJavaScript:NO];
    w->view = [[NSClassFromString(@"WKWebView") alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:c];
    [c release];
    w->frame = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)];
    [w->frame setClipsToBounds:YES];
    [w->view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    [w->frame addSubview:w->view];
    [w->view setNavigationDelegate:w];
    [w->view setUIDelegate:w];
    [w->view addObserver:w forKeyPath:@"title" options:0 context:NULL];
    [w->view addObserver:w forKeyPath:@"estimatedProgress" options:0 context:NULL];
    w->watched = YES;
    [controls setObject:w forKey:@(id)];
    [w release];
}
static void end(MastWeb *w) {
    [w retain];
    mast_bridge_put_view(0, w->frame);
    if (w->watched) { [w->view removeObserver:w forKeyPath:@"title"]; [w->view removeObserver:w forKeyPath:@"estimatedProgress"]; }
    [w->view setNavigationDelegate:nil];
    [w->view setUIDelegate:nil];
    // WebKit wants every question answered.
    for (void (^decide)(WKNavigationActionPolicy) in [w->questions allValues]) decide(WKNavigationActionPolicyCancel);
    [w->questions removeAllObjects];
    [w->view stopLoading];
    [w->view removeFromSuperview];
    [w->view release];
    w->view = nil;
    [w->frame release];
    w->frame = nil;
    [controls removeObjectForKey:@(w->control)];
    [w release];
}
// Without a network a page's pictures and frames are kept from it too: a rule that WebKit itself follows. Until it is there nothing is shown.
static void with_rules(MastWeb *w, void (^load)(void)) {
    static WKContentRuleList *rules;
    if (!w->offline) { load(); return; }
    void (^set)(void) = ^{ [[[w->view configuration] userContentController] addContentRuleList:rules]; load(); };
    if (rules) { set(); return; }
    NSString *folder = [NSTemporaryDirectory() stringByAppendingPathComponent:@"mast-web-rules"];
    WKContentRuleListStore *store = [NSClassFromString(@"WKContentRuleListStore") storeWithURL:[NSURL fileURLWithPath:folder isDirectory:YES]];
    [store compileContentRuleListForIdentifier:@"mast.offline" encodedContentRuleList:@"[{\"trigger\":{\"url-filter\":\".*\"},\"action\":{\"type\":\"block\"}},"
        "{\"trigger\":{\"url-filter\":\"^file:\"},\"action\":{\"type\":\"ignore-previous-rules\"}},"
        "{\"trigger\":{\"url-filter\":\"^about:\"},\"action\":{\"type\":\"ignore-previous-rules\"}},"
        "{\"trigger\":{\"url-filter\":\"^data:\"},\"action\":{\"type\":\"ignore-previous-rules\"}}]"
        completionHandler:^(WKContentRuleList *list, NSError *e) {
            if (list && !rules) rules = [list retain];
            if (rules && w->view) set();
            else if (w->view) tell(w, FAILED, 0, @"about:blank");
        }];
}

static NSString *text_at(uint64_t at, uint64_t size) { return at ? [[NSString alloc] initWithBytes:(const void *)at length:size encoding:NSUTF8StringEncoding] : nil; }

uint64_t mast_web_told(uint64_t what, uint64_t id, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    BOOL texts = what == LOAD || what == OPEN_FILE || what == HTML || what == SCRIPT;
    NSString *first = texts ? text_at(a, b) : nil, *second = texts ? text_at(c, d) : nil;
    // The numbers are the caller's, and only there now.
    if (what == PLACE && a) mast_bridge_page_window(a, (const int64_t *)b);
    mast_ui_work(^{
        @autoreleasepool {
            if (what == NEW) begin(id);
            MastWeb *w = [controls objectForKey:@(id)];
            if (w) switch (what) {
            case LOAD: {
                NSURL *url = [NSURL URLWithString:first ?: @""];
                if (!url) { tell(w, FAILED, 0, first); break; }
                w->loads = YES;
                with_rules(w, ^{ [w->view loadRequest:[NSURLRequest requestWithURL:url]]; });
                break;
            }
            case OPEN_FILE: {
                // The page may read what is in its folder.
                NSURL *url = first ? [NSURL fileURLWithPath:first isDirectory:NO] : nil;
                if (!url) { tell(w, FAILED, 0, second); break; }
                [w->file release]; w->file = [url retain];
                [w->name release]; w->name = [second copy];
                w->loads = YES;
                with_rules(w, ^{ [w->view loadFileURL:url allowingReadAccessToURL:[url URLByDeletingLastPathComponent]]; });
                break;
            }
            case HTML: with_rules(w, ^{ [w write:first ?: @""]; }); break;
            case SCRIPT: [w->view evaluateJavaScript:first ?: @"" completionHandler:nil]; break;
            case PLACE: mast_bridge_put_view(a, w->frame); break;
            case ANSWER: {
                void (^decide)(WKNavigationActionPolicy) = [[[w->questions objectForKey:@(a)] retain] autorelease];
                [w->questions removeObjectForKey:@(a)];
                if (decide) decide(b ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
                if (!b) [w over];
                break;
            }
            case STOP: [w->view stopLoading]; break;
            case RELOAD: [w->view reload]; break;
            case BACK: [w->view goBack]; break;
            case FORWARD: [w->view goForward]; break;
            case CLOSE: end(w); break;
            }
            // Without WebKit a program that waits for its page hears that there is none.
            else if (what == LOAD || what == OPEN_FILE) {
                MastWeb *none = [[MastWeb alloc] init];
                none->control = id;
                tell(none, FAILED, 0, what == LOAD ? first : second);
                [none release];
            }
            [first release];
            [second release];
        }
    });
    return 1;
}
