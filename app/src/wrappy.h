#ifndef WRAPPY_H
#define WRAPPY_H

#include "common.h"

#include "options.h"

enum wrappy_exit_code {
    // Normal program termination
    WRAPPY_EXIT_SUCCESS,

    // No connection could be established
    WRAPPY_EXIT_FAILURE,

    // Device was disconnected while running
    WRAPPY_EXIT_DISCONNECTED,
};

enum wrappy_exit_code
wrappy(struct wrappy_options *options);

#endif
