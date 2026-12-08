#include "ui/MacWindowChrome.h"

#include <QWidget>

#import <Cocoa/Cocoa.h>

namespace dl {

namespace {

NSAppearance* appearanceForMode(MacAppearanceMode mode) {
    switch (mode) {
    case MacAppearanceMode::Dark:
        return [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    case MacAppearanceMode::Light:
        return [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    case MacAppearanceMode::System:
    default:
        return nil;
    }
}

NSWindow* nsWindowFromWidget(QWidget* widget) {
    if (!widget) return nil;
    NSView* view = (__bridge NSView*)reinterpret_cast<void*>(widget->winId());
    return view ? [view window] : nil;
}

} // namespace

void configureMacWindowChrome(QWidget* window, bool darkMode) {
    @autoreleasepool {
        NSWindow* nsWin = nsWindowFromWidget(window);
        if (!nsWin) return;

        // Engineering Redline #5: Transparent titlebar + hidden title,
        // and explicitly CLEAR NSWindowStyleMaskFullSizeContentView so QNSView
        // never intrudes into the traffic-light strip and eats AppKit drag events.
        nsWin.styleMask &= ~NSWindowStyleMaskFullSizeContentView;
        nsWin.titlebarAppearsTransparent = YES;
        nsWin.titleVisibility = NSWindowTitleHidden;
        nsWin.movableByWindowBackground = NO;

        if (darkMode) {
            nsWin.backgroundColor = [NSColor colorWithSRGBRed:0x1E / 255.0
                                                        green:0x1E / 255.0
                                                         blue:0x22 / 255.0
                                                        alpha:1.0];
        } else {
            nsWin.backgroundColor = [NSColor colorWithSRGBRed:0xF7 / 255.0
                                                        green:0xF7 / 255.0
                                                         blue:0xF9 / 255.0
                                                        alpha:1.0];
        }
    }
}

void applyMacWindowAppearance(QWidget* window, MacAppearanceMode mode) {
    @autoreleasepool {
        NSWindow* nsWin = nsWindowFromWidget(window);
        if (!nsWin) return;
        nsWin.appearance = appearanceForMode(mode);
    }
}

void applyMacApplicationAppearance(MacAppearanceMode mode) {
    @autoreleasepool {
        [NSApp setAppearance:appearanceForMode(mode)];
    }
}

} // namespace dl
