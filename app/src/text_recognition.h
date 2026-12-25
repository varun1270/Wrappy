#ifndef SC_TEXT_RECOGNITION_H
#define SC_TEXT_RECOGNITION_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

// Recognize the text of an image, with what the system provides (only macOS for
// now)

bool
sc_text_recognition_is_available(void);

// Return the lines from top to bottom, separated by '\n', to be freed by
// free(), or NULL on error. The string is empty if there is no text.
//
// It may take a second, so it should not be called from the main thread. The
// image must be in RGBA32.
char *
sc_text_recognition_run(const SDL_Surface *image);

#endif
