#import "VirtualDisplay.h"

#import <Foundation/Foundation.h>

// Not declared by the SDK
@interface CGVirtualDisplayDescriptor : NSObject
@property(retain, nonatomic) dispatch_queue_t queue;
@property(retain, nonatomic) NSString *name;
@property(nonatomic) uint32_t maxPixelsWide, maxPixelsHigh;
@property(nonatomic) CGSize sizeInMillimeters;
@property(nonatomic) uint32_t vendorID, productID, serialNum;
@property(nonatomic) CGPoint redPrimary, greenPrimary, bluePrimary, whitePoint;
@end

@interface CGVirtualDisplayMode : NSObject
- (instancetype)initWithWidth:(uint32_t)width
                       height:(uint32_t)height
                  refreshRate:(double)refreshRate;
@end

@interface CGVirtualDisplaySettings : NSObject
@property(retain, nonatomic) NSArray *modes;
@property(nonatomic) uint32_t hiDPI;
@end

@interface CGVirtualDisplay : NSObject
@property(readonly, nonatomic) CGDirectDisplayID displayID;
- (instancetype)initWithDescriptor:(CGVirtualDisplayDescriptor *)descriptor;
- (BOOL)applySettings:(CGVirtualDisplaySettings *)settings;
@end

#define VENDOR 0x5752 // "WR"
#define PRODUCT 0x4c4b // "LK"

struct link_display {
    void *display; // retained
};

bool
link_display_available(void) {
    Class descriptor = NSClassFromString(@"CGVirtualDisplayDescriptor");
    Class mode = NSClassFromString(@"CGVirtualDisplayMode");
    Class settings = NSClassFromString(@"CGVirtualDisplaySettings");
    Class display = NSClassFromString(@"CGVirtualDisplay");
    return [descriptor instancesRespondToSelector:@selector(setSerialNum:)]
        && [descriptor instancesRespondToSelector:@selector(setSizeInMillimeters:)]
        && [mode instancesRespondToSelector:@selector(initWithWidth:height:refreshRate:)]
        && [settings instancesRespondToSelector:@selector(setHiDPI:)]
        && [display instancesRespondToSelector:@selector(initWithDescriptor:)]
        && [display instancesRespondToSelector:@selector(applySettings:)];
}

struct link_display *
link_display_create(const char *name, uint32_t serial, uint32_t max_pixels,
                    CGSize millimeters) {
    if (!link_display_available()) {
        return NULL;
    }
    @autoreleasepool {
        CGVirtualDisplayDescriptor *descriptor =
            [NSClassFromString(@"CGVirtualDisplayDescriptor") new];
        descriptor.queue = dispatch_get_main_queue();
        descriptor.name = @(name);
        descriptor.vendorID = VENDOR;
        descriptor.productID = PRODUCT;
        descriptor.serialNum = serial;
        descriptor.maxPixelsWide = max_pixels;
        descriptor.maxPixelsHigh = max_pixels;
        descriptor.sizeInMillimeters = millimeters;
        // sRGB, as the video
        descriptor.redPrimary = CGPointMake(0.640, 0.330);
        descriptor.greenPrimary = CGPointMake(0.300, 0.600);
        descriptor.bluePrimary = CGPointMake(0.150, 0.060);
        descriptor.whitePoint = CGPointMake(0.3127, 0.3290);

        CGVirtualDisplay *display = [[NSClassFromString(@"CGVirtualDisplay") alloc]
            initWithDescriptor:descriptor];
        if (!display) {
            return NULL;
        }
        struct link_display *result = malloc(sizeof(*result));
        if (result) {
            result->display = (void *) CFBridgingRetain(display);
        }
        return result;
    }
}

bool
link_display_set_size(struct link_display *display, uint32_t width,
                      uint32_t height, double refresh_rate, bool retina) {
    @autoreleasepool {
        Class mode = NSClassFromString(@"CGVirtualDisplayMode");
        id points = [[mode alloc] initWithWidth:width height:height refreshRate:refresh_rate];
        id pixels = [[mode alloc] initWithWidth:width * 2 height:height * 2 refreshRate:refresh_rate];
        CGVirtualDisplaySettings *settings =
            [NSClassFromString(@"CGVirtualDisplaySettings") new];
        settings.hiDPI = retina;
        // macOS only accepts the Retina mode if both sizes are given
        settings.modes = retina ? @[pixels, points] : @[points];
        return [(__bridge CGVirtualDisplay *) display->display applySettings:settings];
    }
}

CGDirectDisplayID
link_display_get_id(struct link_display *display) {
    return ((__bridge CGVirtualDisplay *) display->display).displayID;
}

void
link_display_destroy(struct link_display *display) {
    if (display) {
        CFRelease(display->display);
        free(display);
    }
}
