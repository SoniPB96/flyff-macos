// update package, Cocoa side: the progress window and alerts of compat/src/update.cpp (plain C++ interface).
// Compiled WITHOUT the game prefix and without ARC, like the port's other .mm files. Uses SDL's NSApp: no window
// when there is none (headless, SDL_VIDEODRIVER=offscreen, called before SDL's video init) or FF_UPDATE_HEADLESS=1.
#import <AppKit/AppKit.h>
#include <cstdlib>
#include <cstring>

#if __has_feature(objc_arc)
#error manual retain/release code: compile without -fobjc-arc
#endif

@interface FFUpdateTarget : NSObject <NSWindowDelegate> {
@public
    BOOL cancelled;
}
@end
@implementation FFUpdateTarget
- (void)cancel:(id)sender { cancelled = YES; }
- (BOOL)windowShouldClose:(NSWindow*)sender { cancelled = YES; return NO; }   // the close box cancels too
@end

static NSWindow* g_win;
static NSTextField* g_text;
static NSProgressIndicator* g_bar;
static FFUpdateTarget* g_target;

static bool canShow() {
    const char* h = getenv("FF_UPDATE_HEADLESS");
    return !(h && *h && strcmp(h, "0") != 0) && NSApp != nil && [NSThread isMainThread];
}

static NSString* appName() {
    id n = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleName"];
    return [n isKindOfClass:[NSString class]] ? n : @"Game";
}

bool ff_update_ui_open() {
    if (g_win || !canShow()) return g_win != nil;
    @autoreleasepool {
        g_target = [[FFUpdateTarget alloc] init];
        g_win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 460, 118)
                                            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                              backing:NSBackingStoreBuffered defer:NO];
        [g_win setReleasedWhenClosed:NO];
        [g_win setTitle:[appName() stringByAppendingString:@" – Update"]];
        [g_win setDelegate:g_target];
        NSView* v = [g_win contentView];
        g_text = [[NSTextField labelWithString:@"Checking game files…"] retain];
        [g_text setFrame:NSMakeRect(20, 80, 420, 18)];
        [g_text setLineBreakMode:NSLineBreakByTruncatingMiddle];
        g_bar = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(20, 52, 420, 20)];
        [g_bar setIndeterminate:NO];
        [g_bar setMinValue:0];
        [g_bar setMaxValue:1];
        NSButton* b = [NSButton buttonWithTitle:@"Cancel" target:g_target action:@selector(cancel:)];
        [b setFrame:NSMakeRect(350, 12, 92, 32)];
        [b setKeyEquivalent:@"\e"];
        [v addSubview:g_text];
        [v addSubview:g_bar];
        [v addSubview:b];
        [g_win center];
        [g_win makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
    }
    return true;
}

// Updates the window and handles pending events. Returns false once the player cancelled.
bool ff_update_ui_pump(double fraction, const char* status) {
    if (!g_win) return true;
    @autoreleasepool {
        [g_bar setDoubleValue:fraction];
        [g_text setStringValue:[NSString stringWithUTF8String:status ? status : ""] ?: @""];
        [g_win displayIfNeeded];
        while (NSEvent* e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES])
            [NSApp sendEvent:e];
    }
    return !g_target->cancelled;
}

void ff_update_ui_close() {
    if (!g_win) return;
    [g_win orderOut:nil];
    [g_win setDelegate:nil];
    [g_win release];
    [g_text release];
    [g_bar release];
    [g_target release];
    g_win = nil, g_text = nil, g_bar = nil, g_target = nil;
}

// Modal alert; without a UI the message is only in stderr and update.log (update.cpp logged it).
void ff_update_ui_alert(const char* title, const char* text) {
    if (!canShow()) return;
    @autoreleasepool {
        NSAlert* a = [[[NSAlert alloc] init] autorelease];
        [a setMessageText:[NSString stringWithUTF8String:title] ?: @""];
        [a setInformativeText:[NSString stringWithUTF8String:text] ?: @""];
        [NSApp activateIgnoringOtherApps:YES];
        [a runModal];
    }
}
