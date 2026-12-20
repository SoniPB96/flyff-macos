// user2 package, Cocoa/CoreGraphics side (plain C++ interface for user2_win.cpp and user_win.cpp).
// Compiled WITHOUT the game prefix and without ARC (manual retain/release), like the port's other .mm files.
#import <Foundation/Foundation.h>
#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#include <cstdint>
#include <cstdlib>
#include <vector>

#if __has_feature(objc_arc)
#error manual retain/release code: compile without -fobjc-arc
#endif

// No App Nap and no timer coalescing for the game: called from ff_user_sdl() (overrides the weak no-op in
// user_win.cpp). Held for the life of the process. Returns whether the activity is held.
bool ff_user2_app_activity() {
    static id token = nil;
    if (!token) @autoreleasepool {
        token = [[[NSProcessInfo processInfo]
            beginActivityWithOptions:(NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical)
                              reason:@"game main loop and timers"] retain];
    }
    return token != nil;
}

static void restoreGamma() { CGDisplayRestoreColorSyncSettings(); }

// Gamma ramp WORD[3][256] of the display at (x, y) in global display coordinates (SDL's window coordinates).
bool ff_user2_gamma(bool set, uint16_t* ramp, int x, int y) {
    CGDirectDisplayID d = 0;
    uint32_t count = 0;
    if (CGGetDisplaysWithPoint(CGPointMake(x, y), 1, &d, &count) != kCGErrorSuccess || !count) d = CGMainDisplayID();
    if (!d) return false;
    if (set) {
        CGGammaValue r[256], g[256], b[256];
        for (int i = 0; i < 256; i++) { r[i] = ramp[i] / 65535.0f; g[i] = ramp[256 + i] / 65535.0f; b[i] = ramp[512 + i] / 65535.0f; }
        if (CGSetDisplayTransferByTable(d, 256, r, g, b) != kCGErrorSuccess) return false;
        static bool hooked = false;              // macOS also restores the ColorSync settings when the process ends
        if (!hooked) { hooked = true; atexit(restoreGamma); }
        return true;
    }
    uint32_t cap = CGDisplayGammaTableCapacity(d), n = 0;
    if (cap < 2) cap = 256;
    std::vector<CGGammaValue> r(cap), g(cap), b(cap);
    if (CGGetDisplayTransferByTable(d, cap, r.data(), g.data(), b.data(), &n) != kCGErrorSuccess || n < 2) return false;
    for (int i = 0; i < 256; i++) {                // resample n entries to 256
        float pos = i * (n - 1) / 255.0f, f = pos - (int)pos;
        int k = (int)pos, k1 = k + 1 < (int)n ? k + 1 : k;
        const std::vector<CGGammaValue>* ch[3] = { &r, &g, &b };
        for (int c = 0; c < 3; c++) {
            float v = (*ch[c])[k] * (1 - f) + (*ch[c])[k1] * f;
            ramp[c * 256 + i] = (uint16_t)((v < 0 ? 0 : v > 1 ? 1 : v) * 65535.0f + 0.5f);
        }
    }
    return true;
}

// Dock attention for FlashWindow(Ex): 0 = cancel, 1 = bounce once, 2 = bounce until the app is activated.
// AppKit does nothing while the app is active, and there is no NSApp in a headless (offscreen) process.
static NSInteger g_attention = 0;
void ff_user2_attention(int mode) {
    void (^run)(void) = ^{
        if (!NSApp) return;
        if (g_attention) { [NSApp cancelUserAttentionRequest:g_attention]; g_attention = 0; }
        if (mode) g_attention = [NSApp requestUserAttention:mode == 2 ? NSCriticalRequest : NSInformationalRequest];
    };
    if ([NSThread isMainThread]) run();
    else dispatch_async(dispatch_get_main_queue(), run);
}
