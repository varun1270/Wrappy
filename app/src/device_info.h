#ifndef SC_DEVICE_INFO_H
#define SC_DEVICE_INFO_H

#include "common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Parsers of the output of the commands executed on the device
//
// All the parse functions modify their input, and return an array to be freed
// by free(), whose strings point into the input (which must be kept). They
// return NULL if there is nothing.

struct sc_device_file {
    const char *name;
    bool directory;
    uint64_t size;
    int64_t modified; // in seconds since the epoch
};

// the output of stat for each file, with this format
#define SC_DEVICE_FILE_FORMAT "%F|%s|%Y|%n"

struct sc_device_file *
sc_device_info_parse_files(char *output, size_t *count);

// The directories first, by name or the latest first
void
sc_device_info_sort_files(struct sc_device_file *files, size_t count,
                          bool latest_first);

struct sc_device_app {
    const char *name;
    const char *package;
    bool system;
};

// the output of wrappy --list-apps, sorted by name
struct sc_device_app *
sc_device_info_parse_apps(char *output, size_t *count);

struct sc_device_notification {
    const char *package;
    const char *title; // possibly empty
    const char *text; // possibly empty
    int64_t when; // in milliseconds since the epoch
    uint32_t id; // identifies the notification and its content
};

// the output of dumpsys notification --noredact, the latest first
//
// The notifications without text and those of the system are ignored.
struct sc_device_notification *
sc_device_info_parse_notifications(char *output, size_t *count);

struct sc_device_battery {
    int level; // in percents, -1 if unknown
    bool charging;
};

// the output of dumpsys battery
struct sc_device_battery
sc_device_info_parse_battery(const char *output);

// Write a size for humans, for example "1.4 MB"
void
sc_device_info_format_size(uint64_t size, char *buf, size_t len);

#endif
