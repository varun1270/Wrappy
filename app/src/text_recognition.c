#include "text_recognition.h"

// the systems other than macOS, see text_recognition.m

bool
sc_text_recognition_is_available(void) {
    return false;
}

char *
sc_text_recognition_run(const SDL_Surface *image) {
    (void) image;
    return NULL;
}
