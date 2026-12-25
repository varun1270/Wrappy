#ifndef SC_ANNOTATIONS_H
#define SC_ANNOTATIONS_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

#include "coords.h"

// What the user draws over the screen of the device
//
// The points are normalized: (0, 0) is the top left corner of the video frame,
// and (1, 1) the bottom right one.

enum sc_annotation_tool {
    SC_ANNOTATION_PEN,
    SC_ANNOTATION_ARROW,
    SC_ANNOTATION_BOX,
    SC_ANNOTATION_SPOTLIGHT, // everything else is darkened
    SC_ANNOTATION_TOOL_COUNT,
    // not a tool: the area being selected
    SC_ANNOTATION_SELECTION = SC_ANNOTATION_TOOL_COUNT,
};

extern const char *const sc_annotation_tool_names[SC_ANNOTATION_TOOL_COUNT];

#define SC_ANNOTATION_COLORS 5
extern const float sc_annotation_colors[SC_ANNOTATION_COLORS][3];

struct sc_annotation {
    enum sc_annotation_tool tool;
    int color; // index in sc_annotation_colors
    // all the points of the pen, or the two ends for the others
    SDL_FPoint *points;
    int count;
    int cap;
};

struct sc_annotations {
    struct sc_annotation *items;
    int count;
    int cap;
    bool drawing; // the last item is being drawn

    SDL_Texture *target; // the frame with the annotations
};

void
sc_annotations_init(struct sc_annotations *annotations);

// Must be called before destroying the renderer
void
sc_annotations_destroy(struct sc_annotations *annotations);

bool
sc_annotations_begin(struct sc_annotations *annotations,
                     enum sc_annotation_tool tool, int color, SDL_FPoint p);

void
sc_annotations_move(struct sc_annotations *annotations, SDL_FPoint p);

void
sc_annotations_end(struct sc_annotations *annotations);

// Remove the last one
void
sc_annotations_undo(struct sc_annotations *annotations);

void
sc_annotations_clear(struct sc_annotations *annotations);

// Return a texture (owned by the annotations) of the size of the frame,
// containing the frame and what is drawn over it, or the original texture if
// there is nothing to draw
SDL_Texture *
sc_annotations_compose(struct sc_annotations *annotations,
                       SDL_Renderer *renderer, SDL_Texture *texture,
                       struct sc_size frame_size);

#endif
