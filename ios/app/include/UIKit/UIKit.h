// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What ios/app uses of UIKit, and of its neighbours beyond what the declarations for the bridges have, declared after Apple's
// documentation, so that building it needs no SDK.

#include <dispatch/dispatch.h>
#include <CoreGraphics/CoreGraphics.h>
typedef double CFTimeInterval;
struct __IOHIDDevice;
#import <Foundation/Foundation.h>
#import <GameController/GameController.h>
#import <QuartzCore/QuartzCore.h>

// What code with reference counting uses to hand objects to Core Foundation's and to get them from there.
static inline CFTypeRef CFBridgingRetain(id object) { return (__bridge_retained CFTypeRef)object; }
static inline id CFBridgingRelease(CFTypeRef object) { return (__bridge_transfer id)object; }

typedef uint16_t unichar;
@interface NSString (App)
+ (instancetype)stringWithCharacters:(const unichar *)characters length:(NSUInteger)length;
- (unichar)characterAtIndex:(NSUInteger)index;
@end
@interface NSURL (App)
+ (NSURL *)URLWithString:(NSString *)text;
@end
@interface NSData (App)
- (NSString *)base64EncodedStringWithOptions:(NSUInteger)options;
@end
@interface NSRunLoop : NSObject
@property (class, readonly) NSRunLoop *mainRunLoop;
@end
extern NSString *const NSRunLoopCommonModes;

@interface CALayer (App)
@property (strong) id contents;
@property (copy) NSString *magnificationFilter;
@property CGFloat zPosition;
@end
@interface CADisplayLink : NSObject
+ (CADisplayLink *)displayLinkWithTarget:(id)target selector:(SEL)selector;
- (void)addToRunLoop:(NSRunLoop *)loop forMode:(NSString *)mode;
@property NSInteger preferredFramesPerSecond;
@end

typedef struct { CGFloat top, left, bottom, right; } UIEdgeInsets;
@interface UIColor : NSObject
@property (class, readonly) UIColor *blackColor, *whiteColor;
+ (UIColor *)colorWithWhite:(CGFloat)white alpha:(CGFloat)alpha;
@end
@interface UIFont : NSObject
+ (UIFont *)monospacedSystemFontOfSize:(CGFloat)size weight:(CGFloat)weight;
@end

@class UIEvent, UITouch, UIPress, UIPressesEvent, UIWindow;
@interface UIResponder : NSObject
- (BOOL)becomeFirstResponder;
- (void)reloadInputViews;
@property (readonly) BOOL canBecomeFirstResponder;
@property (readonly) id inputView;
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event;
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event;
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event;
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event;
- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event;
- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event;
- (void)pressesCancelled:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event;
@end
typedef NS_OPTIONS(NSUInteger, UIViewAutoresizing) {
    UIViewAutoresizingFlexibleLeftMargin = 1, UIViewAutoresizingFlexibleWidth = 2, UIViewAutoresizingFlexibleRightMargin = 4,
    UIViewAutoresizingFlexibleTopMargin = 8, UIViewAutoresizingFlexibleHeight = 16, UIViewAutoresizingFlexibleBottomMargin = 32,
};
@interface UIView : UIResponder
- (instancetype)initWithFrame:(CGRect)frame;
@property CGRect frame;
@property (readonly) CGRect bounds;
@property (strong) UIColor *backgroundColor;
@property UIViewAutoresizing autoresizingMask;
@property BOOL hidden, multipleTouchEnabled, clipsToBounds;
@property NSInteger contentMode;
@property (readonly) UIEdgeInsets safeAreaInsets;
@property (readonly) CALayer *layer;
@property (readonly) UIWindow *window;
@property (readonly, copy) NSArray<UIView *> *subviews;
- (void)addSubview:(UIView *)view;
- (void)removeFromSuperview;
@end
enum { UIViewContentModeScaleAspectFit = 1 };
@interface UIScrollView : UIView
@property CGSize contentSize;
@end
@interface UITextView : UIScrollView
@property (copy) NSString *text;
@property (strong) UIColor *textColor;
@property (strong) UIFont *font;
@property BOOL editable;
- (void)scrollRangeToVisible:(NSRange)range;
@end
@interface UIControl : UIView
- (void)addTarget:(id)target action:(SEL)action forControlEvents:(NSUInteger)events;
@property NSInteger tag;
@end
enum { UIControlEventTouchUpInside = 1 << 6 };
@interface UIButton : UIControl
+ (instancetype)buttonWithType:(NSInteger)type;
- (void)setTitle:(NSString *)title forState:(NSUInteger)state;
- (void)setTitleColor:(UIColor *)color forState:(NSUInteger)state;
@end

@interface UIEvent : NSObject
@property (readonly) NSInteger buttonMask;
@end
enum { UIEventButtonMaskSecondary = 2 };
typedef NS_ENUM(NSInteger, UITouchType) { UITouchTypeDirect, UITouchTypeIndirect, UITouchTypePencil, UITouchTypeIndirectPointer };
@interface UITouch : NSObject
@property (readonly) UITouchType type;
- (CGPoint)locationInView:(UIView *)view;
@end
enum { UIKeyModifierShift = 1 << 17, UIKeyModifierControl = 1 << 18, UIKeyModifierAlternate = 1 << 19 };
@interface UIKey : NSObject
@property (readonly) NSInteger keyCode, modifierFlags; // the code is the key's USB usage
@property (readonly, copy) NSString *characters;
@end
@interface UIPress : NSObject
@property (readonly) UIKey *key;
@end
@protocol UITextInputTraits <NSObject>
@end
@protocol UIKeyInput <UITextInputTraits>
@property (readonly) BOOL hasText;
- (void)insertText:(NSString *)text;
- (void)deleteBackward;
@end

@interface UIViewController : UIResponder
@property (strong) UIView *view;
@property (readonly) BOOL prefersPointerLocked, prefersStatusBarHidden, prefersHomeIndicatorAutoHidden;
@property (readonly) NSUInteger supportedInterfaceOrientations, preferredScreenEdgesDeferringSystemGestures;
- (void)setNeedsUpdateOfPrefersPointerLocked;
- (void)setNeedsStatusBarAppearanceUpdate;
- (void)setNeedsUpdateOfHomeIndicatorAutoHidden;
- (void)setNeedsUpdateOfSupportedInterfaceOrientations;
- (void)setNeedsUpdateOfScreenEdgesDeferringSystemGestures;
- (void)presentViewController:(UIViewController *)other animated:(BOOL)animated completion:(void (^)(void))completion;
- (void)dismissViewControllerAnimated:(BOOL)animated completion:(void (^)(void))completion;
@end
enum { UIInterfaceOrientationMaskAll = 30, UIInterfaceOrientationMaskLandscape = 24, UIRectEdgeAll = 15 };
@interface UIAlertAction : NSObject
+ (instancetype)actionWithTitle:(NSString *)title style:(NSInteger)style handler:(void (^)(UIAlertAction *action))handler;
@end
enum { UIAlertControllerStyleAlert = 1 };
@interface UIAlertController : UIViewController
+ (instancetype)alertControllerWithTitle:(NSString *)title message:(NSString *)message preferredStyle:(NSInteger)style;
- (void)addAction:(UIAlertAction *)action;
@end

@interface UIPointerLockState : NSObject
@property (readonly, getter=isLocked) BOOL locked;
@end
@interface UIScene : UIResponder
@end
@interface UIWindowScene : UIScene
@property (readonly) UIPointerLockState *pointerLockState;
@end
@interface UIWindow : UIView
- (instancetype)initWithWindowScene:(UIWindowScene *)scene;
@property (strong) UIViewController *rootViewController;
@property (readonly) UIWindowScene *windowScene;
- (void)makeKeyAndVisible;
@end
// UIKit asks a delegate whether it conforms, by the protocol's name, and stops the app if it doesn't.
@protocol UIApplicationDelegate <NSObject>
@end
@protocol UISceneDelegate <NSObject>
@end
@protocol UIWindowSceneDelegate <UISceneDelegate>
@end
@interface UIApplication : UIResponder
@property (class, readonly) UIApplication *sharedApplication;
@property BOOL idleTimerDisabled;
- (void)openURL:(NSURL *)url options:(NSDictionary *)options completionHandler:(void (^)(BOOL opened))completion;
@end
extern int UIApplicationMain(int count, char **arguments, NSString *application, NSString *delegate);

// A mouse of GameController's: how far it went, whatever the system does with its own pointer.
@interface GCControllerButtonInput (App)
@property (copy) void (^pressedChangedHandler)(GCControllerButtonInput *button, float value, BOOL pressed);
@end
@interface GCControllerDirectionPad (App)
@property (copy) void (^valueChangedHandler)(GCControllerDirectionPad *pad, float x, float y);
@end
@interface GCMouseInput : NSObject
@property (copy) void (^mouseMovedHandler)(GCMouseInput *mouse, float right, float up);
@property (readonly) GCControllerButtonInput *leftButton, *rightButton, *middleButton;
@property (readonly) NSArray<GCControllerButtonInput *> *auxiliaryButtons;
@property (readonly) GCControllerDirectionPad *scroll;
@end
@interface GCMouse : NSObject
@property (class, readonly) GCMouse *current;
@property (readonly) GCMouseInput *mouseInput;
@end
