#ifndef SC_PHONE3D_SKIN_H
#define SC_PHONE3D_SKIN_H

#include "common.h"

#include <SDL3/SDL.h>

// Textures of the 3D phone (--phone-3d), painted at runtime

// The color of the back at (u, v), from its top left (0, 0) to its bottom right
// (1, 1) corner
SDL_FColor
sc_phone3d_skin_get_back_color(float u, float v);

// The frosted back of a Samsung Galaxy S26 Ultra in Cobalt Violet, with its
// wordmark, as seen from the back (the whole body size is covered)
SDL_Texture *
sc_phone3d_skin_create_back(SDL_Renderer *renderer, float width_mm,
                            float height_mm);

// The front of a camera lens, in a circle filling the texture
SDL_Texture *
sc_phone3d_skin_create_lens(SDL_Renderer *renderer);

// Reflections on the glass are textures, mapped by the distance d to the middle
// of the reflection, so that they stay smooth: the coordinate x of the texture
// is 0.5 + d / range
#define SC_PHONE3D_BACK_REFLECTION_RANGE 6.f
#define SC_PHONE3D_SCREEN_REFLECTION_RANGE 16.f

// The white reflection on the back glass, or on the screen glass
SDL_Texture *
sc_phone3d_skin_create_reflection(SDL_Renderer *renderer, bool screen);

// The flash, in a circle filling the texture
SDL_Texture *
sc_phone3d_skin_create_flash(SDL_Renderer *renderer);

#endif
