#include "bug_report.h"

#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "adb/adb.h"
#include "util/file.h"
#include "util/log.h"

// the application in the foreground
#define PACKAGE "p=$(dumpsys activity activities | grep -m1 ResumedActivity" \
                " | grep -o ' [^ ]*/' | tr -d ' /'); "

static bool
write_file(const char *dir, const char *name, const char *content, size_t len) {
    char *path = sc_file_build_path(dir, name);
    if (!path) {
        return false;
    }
    bool ok = SDL_SaveFile(path, content, len);
    if (!ok) {
        LOGW("Could not write %s: %s", path, SDL_GetError());
    }
    free(path);
    return ok;
}

bool
sc_bug_report_collect(struct sc_device_tasks *tasks, const char *dir) {
    static const struct {
        const char *file;
        const char *command;
        const char *if_empty;
    } parts[] = {
        {"device.txt",
         "echo \"Phone: $(getprop ro.product.manufacturer)"
         " $(getprop ro.product.model)\"; "
         "echo \"Android: $(getprop ro.build.version.release)"
         " (API $(getprop ro.build.version.sdk))\"; "
         "echo \"Build: $(getprop ro.build.display.id)\"; "
         "echo \"Date: $(date)\"; "
         "echo \"Language: $(getprop persist.sys.locale)\"; "
         "echo \"Screen: $(wm size | tail -1), $(wm density | tail -1)\"; "
         "echo \"Font scale: $(settings get system font_scale)\"; "
         "echo \"$(cmd uimode night)\"; "
         "echo \"Battery: $(dumpsys battery | grep -m1 level)\"; "
         "echo \"$(grep MemAvailable /proc/meminfo)\"; "
         "echo \"Storage: $(df -h /data | tail -1)\"; "
         PACKAGE "echo; echo \"App: $p\"; "
         "dumpsys package $p | grep -m3 -E 'versionName|versionCode|"
         "lastUpdateTime'; "
         "dumpsys activity activities | grep -m1 ResumedActivity",
         "Not available\n"},
        {"app.txt",
         PACKAGE "echo \"== Memory of $p\"; dumpsys meminfo $p | head -60; "
         "echo \"== Last exits\"; "
         "dumpsys activity exit-info $p | head -80; "
         "echo \"== Slow images\"; dumpsys gfxinfo $p | head -30",
         "Not available\n"},
        {"crashes.txt", "logcat -b crash -d -v threadtime -t 2000",
         "No crash in the logs of the phone.\n"},
        {"log.txt", "logcat -d -v threadtime -t 8000",
         "The phone did not give any log. Some phones disable them by default: "
         "look for\n\"Logger buffer sizes\" and \"Log level\" in the developer "
         "options.\n"},
    };

    bool ok = true;
    for (unsigned i = 0; i < ARRAY_LEN(parts); ++i) {
        if (sc_intr_is_interrupted(&tasks->intr)) {
            return false;
        }
        size_t len = 0;
        // a command may fail without preventing the others
        char *output = sc_adb_shell(&tasks->intr, tasks->serial,
                                    parts[i].command, &len,
                                    SC_ADB_NO_STDERR | SC_ADB_NO_LOGERR);
        const char *content = output;
        if (!output || !len) {
            content = parts[i].if_empty;
            len = strlen(content);
        }
        ok &= write_file(dir, parts[i].file, content, len);
        free(output);
    }

    static const char readme[] =
        "# Bug report\n\n"
        "What happened:\n\n"
        "What was expected:\n\n"
        "Steps:\n\n"
        "1. \n\n"
        "| File           | Content                                    |\n"
        "| -------------- | ------------------------------------------ |\n"
        "| screenshot.png | The screen                                 |\n"
        "| replay         | The last 30 seconds                        |\n"
        "| device.txt     | The phone, and the version of the app      |\n"
        "| app.txt        | Memory, last exits and slowness of the app |\n"
        "| crashes.txt    | The crashes                                |\n"
        "| log.txt        | The logs of all apps                       |\n\n"
        "Before sending it: the images and the logs may contain personal "
        "data.\n";
    return write_file(dir, "report.md", readme, strlen(readme)) && ok;
}
