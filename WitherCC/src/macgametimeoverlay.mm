#include "macgametimeoverlay.h"

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#include <cmath>
#include <limits>

namespace MacGameTimeOverlay {
struct Surface {
    NSPanel *panel=nil;
    NSTextField *label=nil;
};

static bool fillsDisplay(CGRect bounds) {
    CGDirectDisplayID displays[16]{};
    uint32_t count=0;
    if(CGGetDisplaysWithRect(bounds,16,displays,&count)!=kCGErrorSuccess) return false;
    for(uint32_t i=0;i<count && i<16;++i) {
        const auto display=CGDisplayBounds(displays[i]);
        if(std::abs(CGRectGetMinX(bounds)-CGRectGetMinX(display))<=2 &&
           std::abs(CGRectGetMinY(bounds)-CGRectGetMinY(display))<=2 &&
           std::abs(CGRectGetMaxX(bounds)-CGRectGetMaxX(display))<=2 &&
           std::abs(CGRectGetMaxY(bounds)-CGRectGetMaxY(display))<=2) return true;
    }
    return false;
}

static CGRect gameBounds(pid_t pid,NSInteger *layer=nullptr) {
    // Use window metadata only; do not capture pixels or look at window titles.
    if(NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid) return CGRectNull;
    NSArray *windows=CFBridgingRelease(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,kCGNullWindowID));
    for(NSDictionary *window in windows) {
        if([window[(__bridge NSString *)kCGWindowOwnerPID] intValue]!=pid) continue;
        const auto candidateLayer=[window[(__bridge NSString *)kCGWindowLayer] integerValue];
        if(candidateLayer<0 || candidateLayer>NSStatusWindowLevel) continue;
        NSDictionary *raw=window[(__bridge NSString *)kCGWindowBounds];
        CGRect bounds{};
        if(!raw || !CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)raw,&bounds)
           || bounds.size.width<250 || bounds.size.height<150) continue;
        // GLFW fullscreen can be at the status layer instead of the normal layer.
        // Match an elevated window only when it covers an entire display.
        if(candidateLayer!=0 && !fillsDisplay(bounds)) continue;
        if(layer) *layer=candidateLayer;
        return bounds;
    }
    return CGRectNull;
}

Surface *create() { return new Surface; }
void destroy(Surface *surface) {
    if(surface) [surface->panel orderOut:nil];
    delete surface;
}
void hide(Surface *surface) {
    if(surface && surface->panel.visible) [surface->panel orderOut:nil];
}
void update(Surface *surface,std::int64_t pid,const char *label) {
    if(!surface || pid<=0 || pid>std::numeric_limits<pid_t>::max() || !label) {hide(surface);return;}
    @autoreleasepool {
        NSInteger gameLayer=0;
        const CGRect bounds=gameBounds(pid_t(pid),&gameLayer);
        NSScreen *primary=NSScreen.screens.firstObject;
        if(!primary || CGRectIsNull(bounds)) {hide(surface);return;}
        NSString *text=[NSString stringWithUTF8String:label];
        if(!text) {hide(surface);return;}
        const CGFloat width=MAX(86,24+text.length*8),height=26,gap=11;
        const NSRect frame=NSMakeRect(CGRectGetMaxX(bounds)-width-gap,
            NSMaxY(primary.frame)-CGRectGetMinY(bounds)-height-gap,width,height);
        if(!surface->panel) {
            NSPanel *panel=[[NSPanel alloc] initWithContentRect:frame
                styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                backing:NSBackingStoreBuffered defer:NO];
            panel.opaque=NO;
            panel.backgroundColor=NSColor.clearColor;
            panel.hasShadow=NO;
            // Do not leave a fading timer on screen after switching apps or stopping playtime.
            panel.animationBehavior=NSWindowAnimationBehaviorNone;
            panel.ignoresMouseEvents=YES;
            panel.hidesOnDeactivate=NO;
            panel.collectionBehavior=NSWindowCollectionBehaviorCanJoinAllSpaces |
                NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
            panel.accessibilityLabel=@"Wither modpack playtime";
            NSView *body=[[NSView alloc] initWithFrame:NSMakeRect(0,0,width,height)];
            body.wantsLayer=YES;
            body.layer.cornerRadius=8.5;
            body.layer.borderWidth=1;
            body.layer.borderColor=[NSColor colorWithWhite:1 alpha:.32].CGColor;
            body.layer.backgroundColor=[NSColor colorWithRed:.063 green:.051 blue:.09 alpha:.77].CGColor;
            NSTextField *field=[NSTextField labelWithString:text];
            field.font=[NSFont monospacedDigitSystemFontOfSize:14 weight:NSFontWeightSemibold];
            field.textColor=NSColor.whiteColor;
            field.alignment=NSTextAlignmentCenter;
            field.frame=NSMakeRect(0,4,width,18);
            field.autoresizingMask=NSViewWidthSizable;
            [body addSubview:field];
            panel.contentView=body;
            surface->panel=panel;
            surface->label=field;
        }
        if(![surface->label.stringValue isEqualToString:text]) surface->label.stringValue=text;
        if(!NSEqualRects(surface->panel.frame,frame)) [surface->panel setFrame:frame display:YES];
        const NSInteger overlayLevel=MAX(NSFloatingWindowLevel,gameLayer+1);
        if(surface->panel.level!=overlayLevel) surface->panel.level=overlayLevel;
        if(!surface->panel.visible) [surface->panel orderFrontRegardless];
    }
}
}
