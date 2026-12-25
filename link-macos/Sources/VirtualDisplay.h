#ifndef WRAPPY_LINK_VIRTUAL_DISPLAY_H
#define WRAPPY_LINK_VIRTUAL_DISPLAY_H

#include <CoreGraphics/CoreGraphics.h>
#include <stdbool.h>
#include <stdint.h>

// A monitor which exists only for macOS
//
// It uses classes of CoreGraphics which are not documented by Apple: they are
// looked up when it runs, so that the application still works without them.
//
// The monitor disappears when it is destroyed, or when the application exits.

struct link_display;

bool
link_display_available(void);

// The monitor appears once it has a size, of at most max_pixels on each side.
// The serial number identifies the monitor: macOS keeps its position for it.
//
// Return NULL on error
struct link_display *
link_display_create(const char *name, uint32_t serial, uint32_t max_pixels,
                    CGSize millimeters);

// Can be called again, to rotate or resize it: its windows stay on it.
//
// The size is in points. If retina, there are two pixels per point.
bool
link_display_set_size(struct link_display *display, uint32_t width,
                      uint32_t height, double refresh_rate, bool retina);

CGDirectDisplayID
link_display_get_id(struct link_display *display);

void
link_display_destroy(struct link_display *display);

#endif
