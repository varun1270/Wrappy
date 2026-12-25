#ifndef SC_MACRO_H
#define SC_MACRO_H

#include "common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "control_msg.h"
#include "coords.h"

// Sequences of input events, to be recorded and executed again, possibly on
// another device
//
// Each step is written as a line of text. The positions are relative to the
// size of the screen, so they may be used whatever its definition.

struct sc_macro_step {
    uint32_t time; // in milliseconds, since the first one
    // the positions are relative to a screen of SC_MACRO_UNITS * SC_MACRO_UNITS
    struct sc_control_msg msg;
};

#define SC_MACRO_UNITS 20000

struct sc_macro {
    struct sc_macro_step *steps;
    size_t count;
    size_t cap;
};

// Return false if this kind of message is not an input event (or on error)
bool
sc_macro_step_init(struct sc_macro_step *step, uint32_t time,
                   const struct sc_control_msg *msg);

void
sc_macro_step_destroy(struct sc_macro_step *step);

// Return a line without '\n', to be freed by free(), or NULL on error
char *
sc_macro_step_format(const struct sc_macro_step *step);

bool
sc_macro_step_parse(struct sc_macro_step *step, const char *line);

// Create the message for a screen of this size (to be destroyed by the caller)
bool
sc_macro_step_get_msg(const struct sc_macro_step *step, struct sc_size size,
                      struct sc_control_msg *msg);

void
sc_macro_init(struct sc_macro *macro);

void
sc_macro_destroy(struct sc_macro *macro);

// Take ownership of the step, even on error
bool
sc_macro_push(struct sc_macro *macro, struct sc_macro_step *step);

// Load a macro in an initialized (and empty) struct
bool
sc_macro_load(struct sc_macro *macro, const char *path);

bool
sc_macro_save(const struct sc_macro *macro, const char *path);

// Is something still pressed once this step has been executed, and never
// released until the step "end" (excluded)?
//
// If so, write the message releasing it.
bool
sc_macro_get_release(const struct sc_macro *macro, size_t index, size_t end,
                     struct sc_macro_step *release);

#endif
