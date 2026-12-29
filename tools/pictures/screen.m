/* A screen with two pixels to a point, for the pictures. A Mac in the cloud has none, so this one is made up with what macOS has inside for it, and is the main one
 * for as long as this runs. SPDX-License-Identifier: MIT */
#import <AppKit/AppKit.h>

@interface CGVirtualDisplayDescriptor : NSObject
@property (retain) dispatch_queue_t queue;
@property (retain) NSString *name;
@property unsigned maxPixelsWide, maxPixelsHigh, productID, vendorID, serialNum;
@property CGSize sizeInMillimeters;
@end
@interface CGVirtualDisplayMode : NSObject
- (instancetype)initWithWidth:(unsigned)w height:(unsigned)h refreshRate:(double)hz;
@end
@interface CGVirtualDisplaySettings : NSObject
@property (retain) NSArray *modes;
@property unsigned hiDPI;
@end
@interface CGVirtualDisplay : NSObject
@property (readonly) unsigned displayID;
- (instancetype)initWithDescriptor:(CGVirtualDisplayDescriptor *)d;
- (BOOL)applySettings:(CGVirtualDisplaySettings *)s;
@end

static BOOL sharp(CGDirectDisplayID d)   /* the mode of 1440 to 1920 points with twice the pixels */
{
    NSArray *all = CFBridgingRelease(CGDisplayCopyAllDisplayModes(d, (__bridge CFDictionaryRef)@{(__bridge id)kCGDisplayShowDuplicateLowResolutionModes: @YES}));
    for (id m in all) {
        CGDisplayModeRef r = (__bridge CGDisplayModeRef)m;
        size_t w = CGDisplayModeGetWidth(r);
        if (w >= 1440 && w <= 1920 && CGDisplayModeGetPixelWidth(r) == 2 * w) return CGDisplaySetDisplayMode(d, r, NULL) == kCGErrorSuccess;
    }
    return NO;
}

int main(void)
{
    @autoreleasepool {
        CGDirectDisplayID was = CGMainDisplayID(), d = was;
        CGVirtualDisplay *v = nil;
        BOOL ok = sharp(was);
        if (!ok) {
            CGVirtualDisplayDescriptor *a = [NSClassFromString(@"CGVirtualDisplayDescriptor") new];
            a.queue = dispatch_get_main_queue(); a.name = @"Pictures"; a.maxPixelsWide = 3840; a.maxPixelsHigh = 2400; a.sizeInMillimeters = CGSizeMake(345, 215); a.productID = 1; a.vendorID = 0x1234; a.serialNum = 1;
            v = [[NSClassFromString(@"CGVirtualDisplay") alloc] initWithDescriptor:a];
            CGVirtualDisplaySettings *s = [NSClassFromString(@"CGVirtualDisplaySettings") new];
            Class M = NSClassFromString(@"CGVirtualDisplayMode");
            s.hiDPI = 1; s.modes = @[[[M alloc] initWithWidth:1920 height:1200 refreshRate:60], [[M alloc] initWithWidth:1440 height:900 refreshRate:60]];
            [v applySettings:s];
            d = v.displayID;
            for (int i = 0; i < 50 && !CGDisplayIsActive(d); i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.1]];
            sharp(d);
            CGDisplayConfigRef c;
            CGBeginDisplayConfiguration(&c);
            CGConfigureDisplayOrigin(c, d, 0, 0); CGConfigureDisplayOrigin(c, was, 1920, 0);
            ok = CGCompleteDisplayConfiguration(c, kCGConfigureForSession) == kCGErrorSuccess;
        }
        CGDisplayModeRef now = CGDisplayCopyDisplayMode(d);
        printf("screen %u, main %u: %zu x %zu points, %zu x %zu pixels, ok %d\n", d, CGMainDisplayID(), CGDisplayModeGetWidth(now), CGDisplayModeGetHeight(now), CGDisplayModeGetPixelWidth(now), CGDisplayModeGetPixelHeight(now), ok);
        fflush(stdout);
        if (v) [NSRunLoop.mainRunLoop run];
        return !ok;
    }
}
