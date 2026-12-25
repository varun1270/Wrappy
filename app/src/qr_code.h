#ifndef SC_QR_CODE_H
#define SC_QR_CODE_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

// The longest text accepted, in bytes
#define SC_QR_CODE_MAX_LENGTH 106

// Create the image of a QR code, one pixel per module, with its margins
//
// Return NULL on error, for example if the text is too long.
SDL_Surface *
sc_qr_code_create(const char *text);

#endif
