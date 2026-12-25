#ifndef SC_PHONE3D_SKIN_H
#define SC_PHONE3D_SKIN_H

#include "common.h"

#include <SDL3/SDL.h>

#include "phone3d_model.h"

// Textures of the 3D phone (--phone-3d), painted at runtime

// The places of the parts painted on the back, in millimeters from its left and
// top edges

// the camera bar of the Pixel, a pill
#define SC_PHONE3D_BAR_TOP 25.1f
#define SC_PHONE3D_BAR_HALF_WIDTH 32.6f
#define SC_PHONE3D_BAR_HALF_HEIGHT 11.20f

// the flat top of the camera plateau of the iPhone
#define SC_PHONE3D_PLATEAU_LEFT 35.93f
#define SC_PHONE3D_PLATEAU_TOP 23.88f
#define SC_PHONE3D_PLATEAU_HALF_WIDTH 31.02f
#define SC_PHONE3D_PLATEAU_HALF_HEIGHT 18.99f
#define SC_PHONE3D_PLATEAU_RADIUS 14.f

// The color of the back at (u, v), from its top left (0, 0) to its bottom right
// (1, 1) corner
SDL_FColor
sc_phone3d_skin_get_back_color(const struct sc_phone3d_model *model, float u,
                               float v);

// The frosted back of the phone, with its maker mark, as seen from the back
// (the whole body size is covered)
SDL_Texture *
sc_phone3d_skin_create_back(SDL_Renderer *renderer,
                            const struct sc_phone3d_model *model);

// how much darker the metal is at the bottom than in the middle of the phone
#define SC_PHONE3D_METAL_FALLOFF 0.10f

// The lettering and fittings beneath a shared round camera cover.
SDL_Texture *
sc_phone3d_skin_create_camera_plate(SDL_Renderer *renderer,
                                   const struct sc_phone3d_model *model);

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
sc_phone3d_skin_create_flash(SDL_Renderer *renderer,
                             const struct sc_phone3d_model *model);

// the width of the texture below, for a flash of width 1
#define SC_PHONE3D_FLASH_LIGHT_RANGE 2.6f

// The light of the flash: its lens, and what it lights around it
SDL_Texture *
sc_phone3d_skin_create_flash_light(SDL_Renderer *renderer);

#endif
