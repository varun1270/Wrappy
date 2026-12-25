#include "text_image.h"

#include <math.h>

#ifdef __APPLE__

#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>

static CTLineRef
create_line(const char *text, CTFontRef font) {
    CFStringRef string =
        CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);
    if (!string) {
        return NULL; // not valid UTF-8
    }
    CGColorRef white = CGColorCreateGenericGray(1, 1);
    const void *keys[] = {kCTFontAttributeName, kCTForegroundColorAttributeName};
    const void *values[] = {font, white};
    CFDictionaryRef attributes =
        CFDictionaryCreate(NULL, keys, values, 2,
                           &kCFTypeDictionaryKeyCallBacks,
                           &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef attributed =
        CFAttributedStringCreate(NULL, string, attributes);
    CTLineRef line = CTLineCreateWithAttributedString(attributed);
    CFRelease(attributed);
    CFRelease(attributes);
    CGColorRelease(white);
    CFRelease(string);
    return line;
}

SDL_Surface *
sc_text_image_create(const char *text, float size, float max_width, bool bold) {
    CTFontUIFontType type = bold ? kCTFontUIFontEmphasizedSystem
                                 : kCTFontUIFontSystem;
    CTFontRef font = CTFontCreateUIFontForLanguage(type, size, NULL);
    if (!font) {
        return NULL;
    }

    SDL_Surface *image = NULL;
    CTLineRef line = create_line(text, font);
    if (line && CTLineGetTypographicBounds(line, NULL, NULL, NULL)
                    > max_width) {
        CTLineRef ellipsis = create_line("\xE2\x80\xA6", font);
        CTLineRef truncated =
            CTLineCreateTruncatedLine(line, max_width, kCTLineTruncationEnd,
                                      ellipsis);
        CFRelease(ellipsis);
        CFRelease(line);
        line = truncated; // NULL if there is not even room for the ellipsis
    }
    if (!line) {
        CFRelease(font);
        return NULL;
    }

    CGFloat ascent;
    CGFloat descent;
    double width = CTLineGetTypographicBounds(line, &ascent, &descent, NULL);
    int w = ceil(width) + 2;
    int h = ceil(ascent) + ceil(descent) + 2;
    image = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    if (image) {
        SDL_ClearSurface(image, 0, 0, 0, 0);
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef context =
            CGBitmapContextCreate(image->pixels, w, h, 8, image->pitch, space,
                                  (CGBitmapInfo) kCGImageAlphaPremultipliedLast);
        CGColorSpaceRelease(space);
        if (context) {
            CGContextSetTextPosition(context, 1, ceil(descent) + 1);
            CTLineDraw(line, context);
            CGContextRelease(context);
        } else {
            SDL_DestroySurface(image);
            image = NULL;
        }
    }
    CFRelease(line);
    CFRelease(font);
    return image;
}

#else

SDL_Surface *
sc_text_image_create(const char *text, float size, float max_width, bool bold) {
    (void) text;
    (void) size;
    (void) max_width;
    (void) bold;
    return NULL;
}

#endif
