#include "text_recognition.h"

#include <string.h>

#import <Foundation/Foundation.h>
#import <Vision/Vision.h>

#include "util/log.h"

bool
sc_text_recognition_is_available(void) {
    return true;
}

static char *
recognize(CGImageRef image) {
    VNRecognizeTextRequest *request =
        [[[VNRecognizeTextRequest alloc] init] autorelease];
    request.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
    // a correction would change codes, names and addresses
    request.usesLanguageCorrection = NO;
    if (@available(macOS 13.0, *)) {
        request.automaticallyDetectsLanguage = YES;
    }

    VNImageRequestHandler *handler =
        [[[VNImageRequestHandler alloc] initWithCGImage:image
                                                options:@{}] autorelease];
    NSError *error = nil;
    if (![handler performRequests:@[request] error:&error]) {
        LOGW("Could not recognize the text: %s",
             error.localizedDescription.UTF8String);
        return NULL;
    }

    // from top to bottom, then from left to right on the same line
    NSArray<VNRecognizedTextObservation *> *blocks = [request.results
        sortedArrayUsingComparator:^NSComparisonResult(
                VNRecognizedTextObservation *a,
                VNRecognizedTextObservation *b) {
            CGRect ra = a.boundingBox;
            CGRect rb = b.boundingBox;
            CGFloat dy = CGRectGetMidY(rb) - CGRectGetMidY(ra);
            if (fabs(dy) > MIN(ra.size.height, rb.size.height) / 2) {
                return dy < 0 ? NSOrderedAscending : NSOrderedDescending;
            }
            return ra.origin.x < rb.origin.x ? NSOrderedAscending
                                             : NSOrderedDescending;
        }];
    NSMutableArray<NSString *> *lines = [NSMutableArray array];
    for (VNRecognizedTextObservation *block in blocks) {
        VNRecognizedText *text = [block topCandidates:1].firstObject;
        if (text) {
            [lines addObject:text.string];
        }
    }
    return strdup([lines componentsJoinedByString:@"\n"].UTF8String);
}

char *
sc_text_recognition_run(const SDL_Surface *image) {
    char *result = NULL;
    @autoreleasepool {
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef context =
            CGBitmapContextCreate(image->pixels, image->w, image->h, 8,
                                  image->pitch, space,
                                  (CGBitmapInfo) kCGImageAlphaNoneSkipLast);
        CGColorSpaceRelease(space);
        CGImageRef cg_image =
            context ? CGBitmapContextCreateImage(context) : NULL;
        if (cg_image) {
            result = recognize(cg_image);
            CGImageRelease(cg_image);
        }
        CGContextRelease(context);
    }
    return result;
}
