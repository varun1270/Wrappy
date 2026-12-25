#include "device_info.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL_stdinc.h>

#include "util/log.h"

// Return the current line (without its end), and move to the next one
static char *
next_line(char **cursor) {
    char *line = *cursor;
    if (!*line) {
        return NULL;
    }
    char *end = strchr(line, '\n');
    if (end) {
        *cursor = end + 1;
        *end = '\0';
        if (end > line && end[-1] == '\r') {
            end[-1] = '\0';
        }
    } else {
        *cursor = line + strlen(line);
    }
    return line;
}

// Return the array with room for one more item, or NULL on error (then the
// array is freed)
static void *
grow(void *array, size_t count, size_t item_size) {
    if (count && (count & (count - 1))) {
        return array; // the capacity is the next power of 2
    }
    void *grown = realloc(array, (count ? 2 * count : 1) * item_size);
    if (!grown) {
        LOG_OOM();
        free(array);
    }
    return grown;
}

struct sc_device_file *
sc_device_info_parse_files(char *output, size_t *count) {
    struct sc_device_file *files = NULL;
    size_t n = 0;
    char *line;
    while ((line = next_line(&output))) {
        char *size = strchr(line, '|');
        char *modified = size ? strchr(size + 1, '|') : NULL;
        char *name = modified ? strchr(modified + 1, '|') : NULL;
        if (!name) {
            continue; // an error message, or a name containing a new line
        }
        *size++ = *modified++ = *name++ = '\0';
        if (!strncmp(name, "./", 2)) {
            name += 2;
        }
        if (!*name) {
            continue;
        }
        files = grow(files, n, sizeof(*files));
        if (!files) {
            n = 0;
            break;
        }
        files[n++] = (struct sc_device_file) {
            .name = name,
            .directory = !strcmp(line, "directory"),
            .size = strtoull(size, NULL, 10),
            .modified = strtoll(modified, NULL, 10),
        };
    }
    *count = n;
    return files;
}

static int
compare_file_names(const void *a, const void *b) {
    const struct sc_device_file *fa = a;
    const struct sc_device_file *fb = b;
    if (fa->directory != fb->directory) {
        return fa->directory ? -1 : 1;
    }
    int r = SDL_strcasecmp(fa->name, fb->name);
    return r ? r : strcmp(fa->name, fb->name);
}

static int
compare_file_dates(const void *a, const void *b) {
    const struct sc_device_file *fa = a;
    const struct sc_device_file *fb = b;
    if (fa->directory != fb->directory) {
        return fa->directory ? -1 : 1;
    }
    if (fa->modified != fb->modified) {
        return fa->modified > fb->modified ? -1 : 1;
    }
    return compare_file_names(a, b);
}

void
sc_device_info_sort_files(struct sc_device_file *files, size_t count,
                          bool latest_first) {
    if (count) {
        qsort(files, count, sizeof(*files),
              latest_first ? compare_file_dates : compare_file_names);
    }
}

static int
compare_apps(const void *a, const void *b) {
    const struct sc_device_app *aa = a;
    const struct sc_device_app *ab = b;
    int r = SDL_strcasecmp(aa->name, ab->name);
    return r ? r : strcmp(aa->package, ab->package);
}

static void
trim_end(char *s) {
    size_t len = strlen(s);
    while (len && s[len - 1] == ' ') {
        s[--len] = '\0';
    }
}

struct sc_device_app *
sc_device_info_parse_apps(char *output, size_t *count) {
    struct sc_device_app *apps = NULL;
    size_t n = 0;
    char *line;
    while ((line = next_line(&output))) {
        if (strncmp(line, " - ", 3) && strncmp(line, " * ", 3)) {
            continue;
        }
        char *name = line + 3;
        // the package is on the next line if the name is long
        char *package = strrchr(name, ' ');
        if (!strncmp(output, "    ", 4)) {
            char *next = next_line(&output);
            package = strrchr(next, ' ');
        } else if (!package) {
            continue;
        } else {
            *package = '\0';
        }
        ++package;
        trim_end(name);
        if (!*name || !*package) {
            continue;
        }
        apps = grow(apps, n, sizeof(*apps));
        if (!apps) {
            n = 0;
            break;
        }
        apps[n++] = (struct sc_device_app) {
            .name = name,
            .package = package,
            .system = line[1] == '*',
        };
    }
    if (n) {
        qsort(apps, n, sizeof(*apps), compare_apps);
    }
    *count = n;
    return apps;
}

static int
compare_notifications(const void *a, const void *b) {
    const struct sc_device_notification *na = a;
    const struct sc_device_notification *nb = b;
    return na->when == nb->when ? 0 : na->when > nb->when ? -1 : 1;
}

// the value of a line like "android.title=String (Hello)"
static const char *
get_extra(char *line, const char *key) {
    size_t len = strlen(key);
    if (strncmp(line, key, len) || line[len] != '=') {
        return NULL;
    }
    char *start = strstr(line, " (");
    if (!start) {
        return NULL; // null
    }
    char *end = strrchr(start, ')');
    if (end) {
        *end = '\0';
    }
    return start + 2;
}

static uint32_t
hash(uint32_t h, const char *s) {
    for (; *s; ++s) {
        h = (h ^ (unsigned char) *s) * 16777619;
    }
    return h;
}

struct sc_device_notification *
sc_device_info_parse_notifications(char *output, size_t *count) {
    struct sc_device_notification *list = NULL;
    size_t n = 0;
    struct sc_device_notification current = {0};
    for (;;) {
        char *line = next_line(&output);
        char *s = line ? line + strspn(line, " ") : NULL;
        bool record = s && !strncmp(s, "NotificationRecord(", 19);
        // the records are followed by other sections, not indented
        if (!line || record || (*line && *line != ' ')) {
            if (current.package && (current.title || current.text)
                    && strcmp(current.package, "android")) {
                current.title = current.title ? current.title : "";
                current.text = current.text ? current.text : "";
                current.id = hash(hash(hash(2166136261u, current.package),
                                       current.title), current.text);
                bool known = false; // the same may be listed several times
                for (size_t i = 0; i < n; ++i) {
                    known |= list[i].id == current.id;
                }
                if (!known) {
                    list = grow(list, n, sizeof(*list));
                    if (!list) {
                        n = 0;
                        break;
                    }
                    list[n++] = current;
                }
            }
            memset(&current, 0, sizeof(current));
        }
        if (!line) {
            break;
        }
        if (record) {
            char *package = strstr(s, "pkg=");
            if (package) {
                current.package = package + 4;
                package[4 + strcspn(package + 4, " ")] = '\0';
            }
        } else if (current.package) {
            const char *value;
            if (!strncmp(s, "when=", 5) && !current.when) {
                current.when = strtoll(s + 5, NULL, 10);
            } else if ((value = get_extra(s, "android.title"))) {
                current.title = value;
            } else if ((value = get_extra(s, "android.text"))) {
                current.text = value;
            }
        }
    }
    if (n) {
        qsort(list, n, sizeof(*list), compare_notifications);
    }
    *count = n;
    return list;
}

struct sc_device_battery
sc_device_info_parse_battery(const char *output) {
    struct sc_device_battery battery = {.level = -1, .charging = false};
    const char *level = strstr(output, "\n  level: ");
    if (level) {
        battery.level = atoi(level + 10);
    }
    battery.charging = strstr(output, " powered: true");
    return battery;
}

void
sc_device_info_format_size(uint64_t size, char *buf, size_t len) {
    static const char *const units[] = {"KB", "MB", "GB", "TB"};
    if (size < 1000) {
        snprintf(buf, len, "%u bytes", (unsigned) size);
        return;
    }
    double value = size / 1000.;
    unsigned unit = 0;
    while (value >= 999.5 && unit < ARRAY_LEN(units) - 1) {
        value /= 1000;
        ++unit;
    }
    snprintf(buf, len, value < 9.95 ? "%.1f %s" : "%.0f %s", value,
             units[unit]);
}
