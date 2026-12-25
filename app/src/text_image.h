#ifndef SC_TEXT_IMAGE_H
#define SC_TEXT_IMAGE_H

#include "common.h"

#include <SDL3/SDL.h>

// Paint a line of text with the font of the system, in any language
//
// The image is white on transparent, to be tinted when drawn. A text wider than
// max_width is truncated by an ellipsis.
//
// Return NULL if the system does not provide it (only macOS does for now): the
// caller should have a fallback.
SDL_Surface *
sc_text_image_create(const char *text, float size, float max_width, bool bold);

#endif
