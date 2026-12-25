#ifndef SC_PHONE3D_CAPTURE_H
#define SC_PHONE3D_CAPTURE_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

// Files written by the screenshot and record buttons of the 3D phone

// Return the path of a new file in dir (created if necessary), named after the
// current date, or NULL on error
//
// The extension is NULL for a directory (which is not created).
//
// The result must be freed by the caller using free().
char *
sc_phone3d_capture_get_path(const char *dir, const char *prefix,
                            const char *extension);

// Convert the pixels of a RGBA32 image from premultiplied to straight alpha
void
sc_phone3d_capture_unpremultiply(SDL_Surface *image);

// Write the image as a PNG file, and optionally copy it to the clipboard
bool
sc_phone3d_capture_save(SDL_Surface *image, const char *path, bool clipboard);

#endif
