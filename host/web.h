// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// web.h: the page of Windows' web browser control, see web.m.

#pragma once
#include <stdint.h>

// UI_WEB, on any thread: what, the control's number, and two texts of UTF-8 with their sizes, or numbers.
uint64_t mast_web_told(uint64_t what, uint64_t id, uint64_t a, uint64_t b, uint64_t c, uint64_t d);
// host/ui.m: EV_WEB, not on AppKit's thread. The runtime gives the text back.
void mast_ui_web_event(uint64_t id, uint64_t what, uint64_t number, uint64_t text, uint64_t size);
// host/bridge-ui.m: where a window is, WINDOW_NUMBERS numbers as ASK_WINDOW gives them.
void mast_bridge_page_window(uint64_t hwnd, const int64_t *numbers);
#ifdef __OBJC__
@class NSView;
// host/bridge-ui.m, on AppKit's thread, after mast_bridge_page_window: a view with a page in it follows what can be seen of the client
// area of a window, or none more with 0. For a test, MAST_WEB_LOG names a file for the places.
void mast_bridge_put_view(uint64_t hwnd, NSView *view);
#endif
