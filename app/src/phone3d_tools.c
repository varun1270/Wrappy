#include "phone3d_tools.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adb/adb.h"
#include "bug_report.h"
#include "compat.h"
#include "events.h"
#include "qr_code.h"
#include "server.h"
#include "text_recognition.h"
#include "util/file.h"
#include "util/log.h"
#include "util/process_intr.h"
#include "util/rand.h"

#define STORAGE "/sdcard/"
#define POLL_INTERVAL 20000 // in milliseconds
#define ALERTS_INTERVAL 5000 // between polls, if the alerts are on
#define MAX_ALERTS 3 // at once

// the entries of the main page
enum {
    MAIN_FILES,
    MAIN_APPS,
    MAIN_NOTIFICATIONS,
    MAIN_TESTS,
    MAIN_PHONES,
    MAIN_REPLAY,
    MAIN_REPORT,
    MAIN_DRAW,
    MAIN_TEXT,
    MAIN_MACROS,
    MAIN_KEYS,
    MAIN_APP_WINDOW,
    MAIN_ALERTS,
    MAIN_PAIR,
    MAIN_BACKGROUND,
};

static const struct {
    int id;
    enum sc_phone3d_icon icon;
    const char *label;
    const char *detail;
} MAIN_ITEMS[] = {
    {MAIN_FILES, SC_PHONE3D_ICON_FILES, "Files",
     "Browse, save to the computer, send"},
    {MAIN_APPS, SC_PHONE3D_ICON_APPS, "Apps", "Search and open on the phone"},
    {MAIN_APP_WINDOW, SC_PHONE3D_ICON_WINDOW, "App window",
     "Open an app in its own window"},
    {MAIN_DRAW, SC_PHONE3D_ICON_DRAW, "Draw",
     "Pen, arrows, boxes and spotlight"},
    {MAIN_TEXT, SC_PHONE3D_ICON_TEXT, "Copy text",
     "Select an area of the screen"},
    {MAIN_REPLAY, SC_PHONE3D_ICON_REPLAY, "Replay",
     "Save the last 30 seconds"},
    {MAIN_ALERTS, SC_PHONE3D_ICON_ALERTS, "Alerts", NULL},
    {MAIN_NOTIFICATIONS, SC_PHONE3D_ICON_NOTIFICATIONS, "Notifications",
     "Read those of the phone here"},
    {MAIN_MACROS, SC_PHONE3D_ICON_MACROS, "Macros",
     "Record what you do and repeat it"},
    {MAIN_KEYS, SC_PHONE3D_ICON_KEYS, "Game keys", "Play with the keyboard"},
    {MAIN_TESTS, SC_PHONE3D_ICON_TESTS, "Test switches",
     "Dark mode, font, language, network"},
    {MAIN_REPORT, SC_PHONE3D_ICON_REPORT, "Bug report",
     "Screenshot, replay, logs and details"},
    {MAIN_PHONES, SC_PHONE3D_ICON_PHONES, "Phones",
     "Open several phones at once"},
    {MAIN_PAIR, SC_PHONE3D_ICON_PAIR, "Pair by QR",
     "Connect a phone over Wi-Fi"},
    {MAIN_BACKGROUND, SC_PHONE3D_ICON_BACKGROUND, "Background",
     "Colors or your own image"},
};

static const struct {
    const char *name;
    const char *tag;
} LANGUAGES[] = {
    {"Language of the phone", ""},
    {"English", "en-US"},
    {"\xE0\xA4\xB9\xE0\xA4\xBF\xE0\xA4\xA8\xE0\xA5\x8D\xE0\xA4\xA6\xE0\xA5\x80 "
     "(Hindi)", "hi-IN"},
    {"\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9 "
     "(Arabic, right to left)", "ar-EG"},
    {"Deutsch (German, long words)", "de-DE"},
    {"Espa\xC3\xB1ol (Spanish)", "es-ES"},
    {"Fran\xC3\xA7""ais (French)", "fr-FR"},
    {"Portugu\xC3\xAAs (Portuguese)", "pt-BR"},
    {"\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E (Japanese)", "ja-JP"},
    {"\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87 (Chinese)", "zh-CN"},
    {"Pseudo-locale (accents)", "en-XA"},
};

// what is executed in the background
enum request_type {
    REQUEST_FILES,
    REQUEST_APPS,
    REQUEST_TESTS,
    REQUEST_NOTIFICATIONS,
    REQUEST_PHONES,
    REQUEST_BATTERY,
    REQUEST_KEYS, // the application in the foreground
    REQUEST_SERVICES, // the phones discovered on the network
    REQUEST_PAIR,
    REQUEST_CONNECT,
};

// the application in the foreground
#define GET_PACKAGE "p=$(dumpsys activity activities | grep -m1 " \
                    "ResumedActivity | grep -o ' [^ ]*/' | tr -d ' /'); "

struct request {
    struct sc_phone3d_tools *tools;
    enum request_type type;
    unsigned id; // to ignore the obsolete answers
    char *command; // for the shell of the device
    char *output; // NULL on error
};

static void
toast(struct sc_phone3d_tools *tools, const char *text) {
    sc_phone3d_ui_show_toast(tools->ui, text);
}

static void
run_command(struct sc_phone3d_tools *tools, enum sc_phone3d_command command) {
    tools->cbs->on_command(command, tools->cbs_userdata);
}

// execute wrappy itself, to list the applications
static char *
get_apps_output(struct sc_device_tasks *tasks) {
    char *path = sc_file_get_executable_path();
    if (!path) {
        return NULL;
    }
    const char *const argv[] = {path, "--list-apps", "-s", tasks->serial, NULL};
    sc_pid pid;
    sc_pipe pout;
    enum sc_process_result r = sc_process_execute_p(argv, &pid, 0, NULL, &pout,
                                                    NULL);
    free(path);
    if (r != SC_PROCESS_SUCCESS) {
        return NULL;
    }
    size_t size = 1 << 20;
    char *buf = malloc(size);
    ssize_t len = -1;
    if (buf) {
        len = sc_pipe_read_all_intr(&tasks->intr, pid, pout, buf, size - 1);
    }
    sc_pipe_close(pout);
    if (len < 0) {
        sc_process_terminate(pid);
        free(buf);
        buf = NULL;
    } else {
        buf[len] = '\0';
    }
    sc_process_wait(pid, true);
    return buf;
}

static void
request_run(struct sc_device_tasks *tasks, void *data) {
    struct request *request = data;
    // the errors are shown in the interface
    unsigned flags = SC_ADB_NO_STDERR | SC_ADB_NO_LOGERR;
    if (request->type == REQUEST_APPS) {
        request->output = get_apps_output(tasks);
    } else if (request->type == REQUEST_PHONES) {
        const char *const args[] = {"devices", "-l", NULL};
        request->output = sc_adb_get_output(&tasks->intr, args, flags);
    } else if (request->type == REQUEST_SERVICES) {
        const char *const args[] = {"mdns", "services", NULL};
        request->output = sc_adb_get_output(&tasks->intr, args, flags);
    } else if (request->type == REQUEST_PAIR
            || request->type == REQUEST_CONNECT) {
        // the command is the address, followed by the password to pair
        bool pair = request->type == REQUEST_PAIR;
        char *password = strchr(request->command, ' ');
        assert(!pair == !password);
        if (password) {
            *password++ = '\0';
        }
        const char *const args[] = {pair ? "pair" : "connect",
                                    request->command, password, NULL};
        request->output = sc_adb_get_output(&tasks->intr, args, flags);
    } else {
        request->output = sc_adb_shell(&tasks->intr, tasks->serial,
                                       request->command, NULL, flags);
    }
}

static void
request_destroy(void *data) {
    struct request *request = data;
    free(request->command);
    free(request->output);
    free(request);
}

static void
request_done(void *data, void *userdata);

// connected by Wrappy Link rather than by adb
static bool
is_link(const struct sc_phone3d_tools *tools) {
    return !strcmp(tools->tasks.serial, SC_LINK_SERIAL);
}

// Take ownership of the command. Return the identifier of the request, 0 on
// error.
static unsigned
push_request(struct sc_phone3d_tools *tools, enum request_type type,
             char *command) {
    if (is_link(tools)) {
        free(command);
        return 0; // there is no shell
    }
    static unsigned last_id;
    struct request *request = malloc(sizeof(*request));
    if (!request) {
        LOG_OOM();
        free(command);
        return 0;
    }
    unsigned id = ++last_id;
    *request = (struct request) {
        .tools = tools,
        .type = type,
        .id = id,
        .command = command,
    };
    struct sc_device_task task = {
        .run = request_run,
        .done = request_done,
        .destroy = request_destroy,
        .data = request,
        .userdata = tools,
    };
    return sc_device_tasks_push(&tools->tasks, &task) ? id : 0;
}

// a request to fill the current page, making the previous ones obsolete
static void
push_page_request(struct sc_phone3d_tools *tools, enum request_type type,
                  char *command) {
    tools->request = push_request(tools, type, command);
}

// Send an input event to the device
static void
push_step(struct sc_phone3d_tools *tools, const struct sc_macro_step *step) {
    struct sc_control_msg msg;
    if (!sc_macro_step_get_msg(step, *tools->frame_size, &msg)) {
        return;
    }
    if (!sc_controller_push_msg(tools->controller, &msg)) {
        LOGW("Could not send an input event");
        sc_control_msg_destroy(&msg);
    }
}

static void
clear_output(struct sc_phone3d_tools *tools) {
    free(tools->files);
    tools->files = NULL;
    tools->file_count = 0;
    free(tools->notifications);
    tools->notifications = NULL;
    tools->notification_count = 0;
    free(tools->output);
    tools->output = NULL;
}

static void
set_message(struct sc_phone3d_tools *tools, const char *message) {
    SDL_strlcpy(tools->ui->list.message, message,
                sizeof(tools->ui->list.message));
}

static void
format_date(int64_t seconds, char *buf, size_t len) {
    SDL_DateTime date;
    if (!SDL_TimeToDateTime(SDL_SECONDS_TO_NS(seconds), &date, true)) {
        *buf = '\0';
        return;
    }
    snprintf(buf, len, "%04d-%02d-%02d %02d:%02d", date.year, date.month,
             date.day, date.hour, date.minute);
}

// --- Files

static void
request_files(struct sc_phone3d_tools *tools) {
    char *quoted = sc_adb_quote(tools->dir);
    char *command;
    if (!quoted || asprintf(&command,
            "cd %s && find . -maxdepth 1 -mindepth 1 ! -name '.*' "
            "-exec stat -L -c '%s' {} + 2>/dev/null; cd %s",
            quoted, SC_DEVICE_FILE_FORMAT, quoted) == -1) {
        free(quoted);
        LOG_OOM();
        return;
    }
    free(quoted);
    push_page_request(tools, REQUEST_FILES, command);
}

static void
show_files(struct sc_phone3d_tools *tools) {
    struct sc_phone3d_list *list = &tools->ui->list;
    char query[sizeof(list->query)];
    memcpy(query, list->query, sizeof(query));

    // the name of the directory
    char title[128] = "Phone storage";
    if (strcmp(tools->dir, STORAGE)) {
        const char *name = tools->dir + strlen(tools->dir) - 1;
        while (name > tools->dir && name[-1] != '/') {
            --name;
        }
        SDL_utf8strlcpy(title, name, sizeof(title));
        title[strcspn(title, "/")] = '\0';
    }
    sc_phone3d_list_reset(list, "Files of the phone", title);
    list->has_back = true;
    list->searchable = true;
    memcpy(list->query, query, sizeof(query));
    list->buttons[0] = "Send file";
    list->buttons[1] = tools->latest_first ? "By name" : "By date";
    list->buttons[2] = "Saved";

    sc_device_info_sort_files(tools->files, tools->file_count,
                              tools->latest_first);
    for (size_t i = 0; i < tools->file_count; ++i) {
        const struct sc_device_file *file = &tools->files[i];
        char date[32];
        format_date(file->modified, date, sizeof(date));
        char size[32] = "Folder";
        if (!file->directory) {
            sc_device_info_format_size(file->size, size, sizeof(size));
        }
        char detail[80];
        snprintf(detail, sizeof(detail), "%s   %s", size, date);
        struct sc_phone3d_list_item *item =
            sc_phone3d_list_add(list, file->name, detail, i);
        if (!item) {
            break;
        }
        item->button = "Save";
    }
    sc_phone3d_list_filter(list);
}

static void
open_directory(struct sc_phone3d_tools *tools, char *dir) {
    if (!dir) {
        LOG_OOM();
        return;
    }
    free(tools->dir);
    tools->dir = dir;
    clear_output(tools);
    tools->ui->list.query[0] = '\0';
    show_files(tools);
    set_message(tools, "Loading...");
    sc_phone3d_ui_open_list(tools->ui);
    request_files(tools);
}

// return false if there is no parent directory
static bool
open_parent_directory(struct sc_phone3d_tools *tools) {
    if (!strcmp(tools->dir, STORAGE)) {
        return false;
    }
    char *dir = strdup(tools->dir);
    if (dir) {
        dir[strlen(dir) - 1] = '\0';
        *(strrchr(dir, '/') + 1) = '\0';
    }
    open_directory(tools, dir);
    return true;
}

// Return a path which does not exist yet in the captures directory
static char *
get_save_path(struct sc_phone3d_tools *tools, const char *name) {
    const char *dir = tools->settings->captures_dir;
    if (!dir || !SDL_CreateDirectory(dir)) {
        return NULL;
    }
    // not all characters are accepted by all systems
    char *safe = strdup(name);
    if (!safe) {
        LOG_OOM();
        return NULL;
    }
    for (char *c = safe; *c; ++c) {
        if (strchr("\\/:*?\"<>|", *c) || (unsigned char) *c < ' ') {
            *c = '_';
        }
    }
    const char *extension = strrchr(safe, '.');
    if (!extension || extension == safe) {
        extension = safe + strlen(safe);
    }
    char *path = NULL;
    for (int i = 0; i < 1000; ++i) {
        char *candidate;
        int r = i ? asprintf(&candidate, "%.*s (%d)%s",
                             (int) (extension - safe), safe, i, extension)
                  : asprintf(&candidate, "%s", safe);
        if (r == -1) {
            LOG_OOM();
            break;
        }
        path = sc_file_build_path(dir, candidate);
        free(candidate);
        if (!path || !SDL_GetPathInfo(path, NULL)) {
            break;
        }
        free(path);
        path = NULL;
    }
    free(safe);
    return path;
}

static void
save_file(struct sc_phone3d_tools *tools, const struct sc_device_file *file) {
    char *target = get_save_path(tools, file->name);
    char *path = NULL;
    if (target && asprintf(&path, "%s%s", tools->dir, file->name) == -1) {
        path = NULL;
    }
    if (!path || !sc_file_pusher_request_to(tools->fp,
                                            SC_FILE_PUSHER_ACTION_PULL_FILE,
                                            path, target)) {
        free(path);
        free(target);
        toast(tools, "Could not save");
    }
}

static void SDLCALL
on_files_chosen(void *userdata, const char *const *files, int filter) {
    (void) userdata;
    (void) filter;
    if (!files) {
        LOGW("Could not choose a file: %s", SDL_GetError());
        return;
    }
    for (; *files; ++files) {
        // possibly called from another thread
        char *path = SDL_strdup(*files);
        if (path && !sc_push_event_with_data(SC_EVENT_PHONE3D_FILE_CHOSEN,
                                             path)) {
            SDL_free(path);
        }
    }
}

char *
sc_phone3d_tools_get_push_target(const struct sc_phone3d_tools *tools) {
    bool shown = tools->ui->panel == SC_PHONE3D_PANEL_LIST
              && tools->page == SC_PHONE3D_PAGE_FILES;
    return shown ? strdup(tools->dir) : NULL;
}

void
sc_phone3d_tools_on_progress(struct sc_phone3d_tools *tools,
                             const struct sc_file_progress *progress) {
    struct sc_phone3d_list *list = &tools->ui->list;
    bool pull = progress->action == SC_FILE_PUSHER_ACTION_PULL_FILE;
    bool install = progress->action == SC_FILE_PUSHER_ACTION_INSTALL_APK;

    if (progress->state == SC_FILE_PROGRESS_RUNNING) {
        char size[80] = "";
        if (progress->total && !install) {
            char done[32];
            char total[32];
            sc_device_info_format_size(progress->done, done, sizeof(done));
            sc_device_info_format_size(progress->total, total, sizeof(total));
            snprintf(size, sizeof(size), "%s of %s   ", done, total);
        }
        char next[32] = "";
        if (progress->pending) {
            snprintf(next, sizeof(next), "+%u   ", progress->pending);
        }
        snprintf(list->progress_text, sizeof(list->progress_text),
                 "%s%s%.80s", next, size, progress->name);
        list->progress = progress->total && !install
                       ? (float) progress->done / progress->total : 0;
        if (tools->ui->panel != SC_PHONE3D_PANEL_LIST && !progress->done) {
            toast(tools, install ? "Installing" : pull ? "Saving file"
                                                       : "Sending file");
        }
        return;
    }

    if (!progress->pending) {
        list->progress = -1;
    }
    switch (progress->state) {
        case SC_FILE_PROGRESS_SUCCESS:
            toast(tools, install ? "App installed" : pull ? "File saved"
                                                          : "File sent");
            if (!pull && !install && tools->page == SC_PHONE3D_PAGE_FILES
                    && tools->ui->panel == SC_PHONE3D_PANEL_LIST) {
                request_files(tools); // to show it
            }
            if (install) {
                // the list is outdated
                free(tools->apps);
                free(tools->apps_output);
                tools->apps = NULL;
                tools->apps_output = NULL;
                tools->app_count = 0;
            }
            break;
        case SC_FILE_PROGRESS_CANCELED:
            toast(tools, "Canceled");
            break;
        default:
            toast(tools, install ? "Install failed" : pull ? "Could not save"
                                                           : "Could not send");
            break;
    }
}

// --- Applications

static const char *
get_app_name(const struct sc_phone3d_tools *tools, const char *package) {
    for (size_t i = 0; i < tools->app_count; ++i) {
        if (!strcmp(tools->apps[i].package, package)) {
            return tools->apps[i].name;
        }
    }
    return package;
}

static void
show_apps(struct sc_phone3d_tools *tools) {
    struct sc_phone3d_list *list = &tools->ui->list;
    for (size_t i = 0; i < tools->app_count; ++i) {
        const struct sc_device_app *app = &tools->apps[i];
        struct sc_phone3d_list_item *item =
            sc_phone3d_list_add(list, app->name, app->package, i);
        if (!item) {
            break;
        }
        item->button = tools->apps_in_window ? "Phone" : "Window";
    }
    sc_phone3d_list_filter(list);
}

static void
start_app(struct sc_phone3d_tools *tools, const char *package) {
    struct sc_control_msg msg;
    msg.type = SC_CONTROL_MSG_TYPE_START_APP;
    msg.start_app.name = strdup(package);
    if (!msg.start_app.name) {
        LOG_OOM();
        return;
    }
    if (!sc_controller_push_msg(tools->controller, &msg)) {
        LOGW("Could not request to start an app");
        free(msg.start_app.name);
    }
}

// Start another instance, which survives this one
//
// If process is not NULL, it is set to be able to write to its input.
static bool
start_wrappy(const char *const args[], SDL_Process **out) {
    char *path = sc_file_get_executable_path();
    if (!path) {
        return false;
    }
    const char *argv[16] = {path};
    unsigned count = 1;
    for (; *args; ++args) {
        assert(count < ARRAY_LEN(argv) - 1);
        argv[count++] = *args;
    }
    argv[count] = NULL;

    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER,
                          SDL_PROCESS_STDIO_INHERITED);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER,
                          SDL_PROCESS_STDIO_INHERITED);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN,
                           true);
    if (out) {
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER,
                              SDL_PROCESS_STDIO_APP);
    }
    SDL_Process *process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    free(path);
    if (!process) {
        LOGW("Could not start another window: %s", SDL_GetError());
        return false;
    }
    if (out) {
        *out = process;
    } else {
        SDL_DestroyProcess(process); // it keeps running
    }
    return true;
}

static void
open_app_window(struct sc_phone3d_tools *tools,
                const struct sc_device_app *app) {
    char *start;
    if (asprintf(&start, "--start-app=%s", app->package) == -1) {
        LOG_OOM();
        return;
    }
    // the sound is already played by this window
    const char *const args[] = {
        "-s", tools->tasks.serial, "--new-display", "--flex-display",
        "--no-audio", "--window-title", app->name, start, NULL,
    };
    toast(tools, start_wrappy(args, NULL) ? "Opening window"
                                         : "Window failed");
    free(start);
}

// --- Notifications

static void
request_notifications(struct sc_phone3d_tools *tools, bool page) {
    char *command = strdup("dumpsys notification --noredact");
    if (!command) {
        LOG_OOM();
        return;
    }
    if (page) {
        push_page_request(tools, REQUEST_NOTIFICATIONS, command);
    } else {
        push_request(tools, REQUEST_NOTIFICATIONS, command);
    }
}

static void
show_notifications(struct sc_phone3d_tools *tools) {
    struct sc_phone3d_list *list = &tools->ui->list;
    sc_phone3d_list_clear_items(list);
    list->buttons[0] = "Refresh";
    list->buttons[1] = tools->alerts ? "Alerts on" : "Alerts off";
    list->buttons[2] = "On phone";
    for (size_t i = 0; i < tools->notification_count; ++i) {
        const struct sc_device_notification *n = &tools->notifications[i];
        const char *app = get_app_name(tools, n->package);
        const char *title = *n->title ? n->title : n->text;
        char detail[256];
        SDL_utf8strlcpy(detail, app, 64);
        if (*n->title && *n->text) {
            SDL_strlcat(detail, ": ", sizeof(detail));
            size_t len = strlen(detail);
            SDL_utf8strlcpy(detail + len, n->text, sizeof(detail) - len);
        }
        if (!sc_phone3d_list_add(list, title, detail, i)) {
            break;
        }
    }
    sc_phone3d_list_filter(list);
}

// Show a notification of the computer, return false if it is not possible
static bool
notify_computer(const char *app, const char *title, const char *text) {
#ifdef __APPLE__
    // the texts are arguments, so they are never interpreted
    const char *const args[] = {
        "/usr/bin/osascript",
        "-e", "on run argv",
        "-e", "display notification (item 3 of argv) "
              "with title (item 1 of argv) subtitle (item 2 of argv)",
        "-e", "end run",
        "--", app, title, text, NULL,
    };
    SDL_Process *process = SDL_CreateProcess(args, false);
    if (!process) {
        LOGW("Could not show a notification: %s", SDL_GetError());
        return false;
    }
    SDL_DestroyProcess(process); // it keeps running
    return true;
#else
    (void) app;
    (void) title;
    (void) text;
    return false;
#endif
}

// show those which have not been seen yet
static void
alert_notifications(struct sc_phone3d_tools *tools,
                    const struct sc_device_notification *list, size_t count) {
    const struct sc_device_notification *latest = NULL;
    bool show = tools->alerts && tools->alerts_primed;
    bool focused =
        SDL_GetWindowFlags(tools->window) & SDL_WINDOW_INPUT_FOCUS;
    int shown = 0;
    for (size_t i = 0; i < count; ++i) {
        bool seen = false;
        unsigned known = MIN(tools->alerts_seen_count,
                             ARRAY_LEN(tools->alerts_seen));
        for (unsigned j = 0; j < known; ++j) {
            seen |= tools->alerts_seen[j] == list[i].id;
        }
        if (seen) {
            continue;
        }
        unsigned at = tools->alerts_seen_count++ % ARRAY_LEN(tools->alerts_seen);
        tools->alerts_seen[at] = list[i].id;
        if (!latest) {
            latest = &list[i];
        }
        // the message in the window is enough if the user is looking at it
        if (show && !focused && shown < MAX_ALERTS) {
            notify_computer(get_app_name(tools, list[i].package),
                            list[i].title, list[i].text);
            ++shown;
        }
    }
    if (latest && show) {
        char text[64];
        snprintf(text, sizeof(text), "New: %.40s",
                 get_app_name(tools, latest->package));
        toast(tools, text);
        if (!focused) {
            SDL_FlashWindow(tools->window, SDL_FLASH_BRIEFLY);
        }
    }
    tools->alerts_primed = true;
}

// --- Tests

static const char *const TEST_NAMES[SC_PHONE3D_TEST_COUNT] = {
    "Dark mode", "Font size", "Display size", "Network speed", "Animations",
    "Show touches", "Layout bounds",
};

#define TEST_LANGUAGE SC_PHONE3D_TEST_COUNT // the item after the settings

static const char *const FONT_SCALES[] = {"0.85", "1.0", "1.15", "1.3", "1.5",
                                          "2.0"};

static const struct {
    const char *name;
    const char *rate; // in bytes per second
} NETWORKS[] = {
    {"Normal", "-1"},
    {"Like 3G (1 Mbit/s)", "125000"},
    {"Very slow (100 kbit/s)", "12500"},
};

static void
request_tests(struct sc_phone3d_tools *tools) {
    char *command = strdup(
        "echo \"0=$(cmd uimode night)\"; "
        "echo \"1=$(settings get system font_scale)\"; "
        "echo \"2=$(wm density | tail -1)\"; "
        "echo \"3=$(settings get global ingress_rate_limit_bytes_per_second)\";"
        "echo \"4=$(settings get global animator_duration_scale)\"; "
        "echo \"5=$(settings get system show_touches)\"; "
        "echo \"6=$(getprop debug.layout)\"; "
        "echo \"d=$(wm density | head -1)\"; "
        GET_PACKAGE "echo \"p=$p\"; "
        "echo \"l=$(cmd locale get-app-locales $p 2>/dev/null)\"");
    if (!command) {
        LOG_OOM();
        return;
    }
    push_page_request(tools, REQUEST_TESTS, command);
}

static void
parse_tests(struct sc_phone3d_tools *tools, char *output) {
    tools->test_language[0] = '\0';
    for (char *line = strtok(output, "\r\n"); line;
            line = strtok(NULL, "\r\n")) {
        if (!line[0] || line[1] != '=') {
            continue;
        }
        const char *value = line + 2;
        if (line[0] >= '0' && line[0] < '0' + SC_PHONE3D_TEST_COUNT) {
            // "Night mode: yes", "Physical density: 480"
            const char *colon = strstr(value, ": ");
            SDL_strlcpy(tools->tests[line[0] - '0'],
                        colon ? colon + 2 : value, sizeof(tools->tests[0]));
        } else if (line[0] == 'd') {
            const char *colon = strstr(value, ": ");
            tools->physical_density = colon ? atoi(colon + 2) : 0;
        } else if (line[0] == 'p') {
            SDL_strlcpy(tools->test_package, value,
                        sizeof(tools->test_package));
        } else if (line[0] == 'l') {
            // "Locales for x for user 0 are [fr-FR]"
            const char *start = strrchr(value, '[');
            if (start) {
                SDL_strlcpy(tools->test_language, start + 1,
                            sizeof(tools->test_language));
                tools->test_language[strcspn(tools->test_language, "]")] = '\0';
            }
        }
    }
    if (!tools->tests_known) {
        memcpy(tools->original_tests, tools->tests, sizeof(tools->tests));
        tools->tests_known = true;
    }
}

// an unset value is printed as "null"
static bool
is_test_on(const char *value) {
    return !strcmp(value, "1") || !strcmp(value, "true")
        || !strcmp(value, "yes");
}

static void
show_tests(struct sc_phone3d_tools *tools) {
    struct sc_phone3d_list *list = &tools->ui->list;
    sc_phone3d_list_clear_items(list);
    list->buttons[0] = "Restore all";
    for (int i = 0; i < SC_PHONE3D_TEST_COUNT; ++i) {
        const char *value = tools->tests[i];
        char detail[64];
        bool marked = false;
        switch (i) {
            case SC_PHONE3D_TEST_FONT:
                snprintf(detail, sizeof(detail), "%d%%",
                         (int) (100 * (atof(value) ? atof(value) : 1) + 0.5));
                marked = strcmp(detail, "100%");
                break;
            case SC_PHONE3D_TEST_DENSITY: {
                int percent = tools->physical_density
                            ? (100 * atoi(value) + tools->physical_density / 2)
                                / tools->physical_density : 100;
                snprintf(detail, sizeof(detail), "%d%%", percent);
                marked = percent != 100;
                break;
            }
            case SC_PHONE3D_TEST_NETWORK:
                snprintf(detail, sizeof(detail), "%s", "Normal");
                for (unsigned j = 1; j < ARRAY_LEN(NETWORKS); ++j) {
                    if (!strcmp(value, NETWORKS[j].rate)) {
                        snprintf(detail, sizeof(detail), "%s",
                                 NETWORKS[j].name);
                        marked = true;
                    }
                }
                break;
            case SC_PHONE3D_TEST_ANIMATIONS: {
                bool off = strcmp(value, "null") && !atof(value);
                snprintf(detail, sizeof(detail), "%s", off ? "Off" : "On");
                marked = off;
                break;
            }
            default:
                marked = is_test_on(value);
                snprintf(detail, sizeof(detail), "%s", marked ? "On" : "Off");
                break;
        }
        struct sc_phone3d_list_item *item =
            sc_phone3d_list_add(list, TEST_NAMES[i], detail, i);
        if (item) {
            item->marked = marked;
        }
    }

    char detail[256];
    const char *language = *tools->test_language ? tools->test_language
                                                 : "Language of the phone";
    snprintf(detail, sizeof(detail), "%s: %s",
             get_app_name(tools, tools->test_package), language);
    struct sc_phone3d_list_item *item =
        sc_phone3d_list_add(list, "Language of the app", detail,
                            TEST_LANGUAGE);
    if (item) {
        item->marked = *tools->test_language;
    }
    sc_phone3d_list_filter(list);
}

// Return the command to apply a value, to be freed by the caller
static char *
get_test_command(const struct sc_phone3d_tools *tools,
                 enum sc_phone3d_test test, const char *value) {
    // the values come from the device: only accept what they may contain
    if (!*value || strspn(value, "abcdefghijklmnopqrstuvwxyz0123456789._-")
                    != strlen(value)) {
        if (test != SC_PHONE3D_TEST_LAYOUT) {
            return NULL;
        }
        value = "false"; // the property is not set
    }
    bool unset = !strcmp(value, "null");
    char *command = NULL;
    int r = 0;
    switch (test) {
        case SC_PHONE3D_TEST_NIGHT:
            r = asprintf(&command, "cmd uimode night %s", value);
            break;
        case SC_PHONE3D_TEST_FONT:
            r = asprintf(&command, "settings %s system font_scale %s",
                         unset ? "delete" : "put", unset ? "" : value);
            break;
        case SC_PHONE3D_TEST_DENSITY:
            r = atoi(value) == tools->physical_density
              ? asprintf(&command, "wm density reset")
              : asprintf(&command, "wm density %s", value);
            break;
        case SC_PHONE3D_TEST_NETWORK:
            r = asprintf(&command, "settings %s global "
                         "ingress_rate_limit_bytes_per_second %s",
                         unset ? "delete" : "put", unset ? "" : value);
            break;
        case SC_PHONE3D_TEST_ANIMATIONS:
            r = asprintf(&command,
                         "for i in window_animation_scale "
                         "transition_animation_scale animator_duration_scale; "
                         "do settings %s global $i %s; done",
                         unset ? "delete" : "put", unset ? "" : value);
            break;
        case SC_PHONE3D_TEST_TOUCHES:
            r = asprintf(&command, "settings %s system show_touches %s",
                         unset ? "delete" : "put", unset ? "" : value);
            break;
        case SC_PHONE3D_TEST_LAYOUT:
            // the second command asks the applications to read it again
            r = asprintf(&command, "setprop debug.layout %s; "
                         "service call activity 1599295570", value);
            break;
        default:
            break;
    }
    if (r == -1) {
        LOG_OOM();
        return NULL;
    }
    return command;
}

// Execute a command changing the tests, then refresh them
static void
apply_test_command(struct sc_phone3d_tools *tools, const char *command) {
    char *full;
    if (asprintf(&full, "%s", command) == -1) {
        LOG_OOM();
        return;
    }
    // its answer is ignored, only the refresh matters
    push_request(tools, REQUEST_TESTS, full);
    request_tests(tools);
}

static void
switch_test(struct sc_phone3d_tools *tools, enum sc_phone3d_test test) {
    const char *value = tools->tests[test];
    char next[32] = "";
    switch (test) {
        case SC_PHONE3D_TEST_FONT: {
            unsigned i = 0;
            float current = atof(value) ? atof(value) : 1;
            while (i < ARRAY_LEN(FONT_SCALES)
                    && atof(FONT_SCALES[i]) < current + 0.01f) {
                ++i;
            }
            SDL_strlcpy(next, FONT_SCALES[i % ARRAY_LEN(FONT_SCALES)],
                        sizeof(next));
            break;
        }
        case SC_PHONE3D_TEST_DENSITY: {
            static const int percents[] = {85, 100, 115, 130};
            if (!tools->physical_density) {
                return;
            }
            unsigned i = 0;
            while (i < ARRAY_LEN(percents)
                    && percents[i] * tools->physical_density / 100
                        <= atoi(value)) {
                ++i;
            }
            snprintf(next, sizeof(next), "%d",
                     percents[i % ARRAY_LEN(percents)]
                        * tools->physical_density / 100);
            break;
        }
        case SC_PHONE3D_TEST_NETWORK: {
            unsigned i = 0;
            for (unsigned j = 0; j < ARRAY_LEN(NETWORKS); ++j) {
                if (!strcmp(value, NETWORKS[j].rate)) {
                    i = j;
                }
            }
            SDL_strlcpy(next, NETWORKS[(i + 1) % ARRAY_LEN(NETWORKS)].rate,
                        sizeof(next));
            break;
        }
        case SC_PHONE3D_TEST_ANIMATIONS: {
            bool off = strcmp(value, "null") && !atof(value);
            SDL_strlcpy(next, off ? "1" : "0", sizeof(next));
            break;
        }
        case SC_PHONE3D_TEST_NIGHT:
            SDL_strlcpy(next, is_test_on(value) ? "no" : "yes", sizeof(next));
            break;
        case SC_PHONE3D_TEST_LAYOUT:
            SDL_strlcpy(next, is_test_on(value) ? "false" : "true",
                        sizeof(next));
            break;
        default:
            SDL_strlcpy(next, is_test_on(value) ? "0" : "1", sizeof(next));
            break;
    }
    char *command = get_test_command(tools, test, next);
    if (command) {
        apply_test_command(tools, command);
        free(command);
    }
}

// set the language of an app (that of the phone if the tag is empty)
static char *
get_language_command(const char *app, const char *tag) {
    char *package = sc_adb_quote(app);
    char *command;
    if (!package || asprintf(&command, "cmd locale set-app-locales %s "
                             "--locales '%s'", package, tag) == -1) {
        LOG_OOM();
        command = NULL;
    }
    free(package);
    return command;
}

static void
restore_tests(struct sc_phone3d_tools *tools) {
    if (!tools->tests_known) {
        return;
    }
    for (int i = 0; i < SC_PHONE3D_TEST_COUNT; ++i) {
        if (!strcmp(tools->tests[i], tools->original_tests[i])) {
            continue;
        }
        char *command = get_test_command(tools, i, tools->original_tests[i]);
        if (command) {
            push_request(tools, REQUEST_TESTS, command);
        }
    }
    for (int i = 0; i < tools->original_language_count; ++i) {
        char *command =
            get_language_command(tools->original_languages[i].package,
                                 tools->original_languages[i].tag);
        if (command) {
            push_request(tools, REQUEST_TESTS, command);
        }
    }
    tools->original_language_count = 0;
    request_tests(tools);
    toast(tools, "Settings restored");
}

static void
set_language(struct sc_phone3d_tools *tools, const char *tag) {
    // remember the language of each app, to restore it
    int i = 0;
    while (i < tools->original_language_count
            && strcmp(tools->original_languages[i].package,
                      tools->test_package)) {
        ++i;
    }
    if (i == SC_PHONE3D_MAX_LANGUAGES) {
        toast(tools, "Restore the others first");
        return;
    }
    if (i == tools->original_language_count) {
        SDL_strlcpy(tools->original_languages[i].package, tools->test_package,
                    sizeof(tools->original_languages[i].package));
        SDL_strlcpy(tools->original_languages[i].tag, tools->test_language,
                    sizeof(tools->original_languages[i].tag));
        ++tools->original_language_count;
    }

    char *command = get_language_command(tools->test_package, tag);
    if (command) {
        apply_test_command(tools, command);
        free(command);
    }
}

// --- Phones

#define PHONES_SAME_INPUT -1

static void
show_phones(struct sc_phone3d_tools *tools, char *output) {
    struct sc_phone3d_list *list = &tools->ui->list;
    sc_phone3d_list_clear_items(list);
    list->buttons[0] = "Refresh";
    list->buttons[1] = "Pair by QR code";
    struct sc_phone3d_list_item *same =
        sc_phone3d_list_add(list, "Same input on all phones",
                            "Those opened from here do the same",
                            PHONES_SAME_INPUT);
    if (same) {
        same->marked = tools->same_input;
        same->button = tools->same_input ? "On" : "Off";
    }
    int id = 0;
    for (char *line = strtok(output, "\r\n"); line;
            line = strtok(NULL, "\r\n")) {
        size_t len = strcspn(line, " \t");
        const char *state = line + len + strspn(line + len, " \t");
        if (!len || !*state || !strncmp(line, "List of", 7)
                || *line == '*') {
            continue;
        }
        line[len] = '\0';
        char model[64] = "Phone";
        const char *name = strstr(state, "model:");
        if (name) {
            SDL_strlcpy(model, name + 6, sizeof(model));
            model[strcspn(model, " ")] = '\0';
            for (char *c = model; *c; ++c) {
                if (*c == '_') {
                    *c = ' '; // replaced by adb
                }
            }
        }
        bool current = !strcmp(line, tools->tasks.serial);
        bool ready = !strncmp(state, "device ", 7);
        // the serial is the detail of the item, used to open it
        struct sc_phone3d_list_item *item =
            sc_phone3d_list_add(list, model, line, id++);
        if (!item) {
            break;
        }
        item->marked = current;
        item->button = current ? "This one" : ready ? "Open" : "Not allowed";
    }
    set_message(tools, "No phone found");
    sc_phone3d_list_filter(list);
}

static void
open_phone(struct sc_phone3d_tools *tools, const char *serial) {
    if (tools->follower_count == SC_PHONE3D_MAX_FOLLOWERS) {
        toast(tools, "Too many phones");
        return;
    }
    const char *const args[] = {"-s", serial, "--phone-3d", "--follow-input",
                                NULL};
    SDL_Process *process;
    bool ok = start_wrappy(args, &process);
    if (ok) {
        tools->followers[tools->follower_count++] = process;
    }
    toast(tools, ok ? "Opening phone" : "Phone failed");
}

// Repeat an input event on the other phones
static void
send_to_followers(struct sc_phone3d_tools *tools,
                  const struct sc_macro_step *step) {
    char *line = sc_macro_step_format(step);
    if (!line) {
        return;
    }
    size_t len = strlen(line);
    line[len] = '\n'; // written at once, the terminating character is unused
    for (int i = 0; i < tools->follower_count; ++i) {
        SDL_IOStream *io = SDL_GetProcessInput(tools->followers[i]);
        size_t written = io ? SDL_WriteIO(io, line, len + 1) : 0;
        if (written == len + 1
                || (io && !written
                    && SDL_GetIOStatus(io) == SDL_IO_STATUS_NOT_READY)) {
            continue; // if it is late, the event is lost
        }
        // this window has been closed
        SDL_DestroyProcess(tools->followers[i]);
        tools->followers[i--] = tools->followers[--tools->follower_count];
    }
    free(line);
}

void
sc_phone3d_tools_follow(struct sc_phone3d_tools *tools, const char *line) {
    struct sc_macro_step step;
    if (sc_macro_step_parse(&step, line)) {
        push_step(tools, &step);
        sc_macro_step_destroy(&step);
    }
}

// --- Pairing
//
// The phone scans a QR code containing a name and a password, then announces a
// service of this name on the network, where it can be paired.

#define PAIR_INTERVAL 1500 // in milliseconds

static Uint32 SDLCALL
on_pair_timer(void *userdata, SDL_TimerID id, Uint32 interval) {
    (void) userdata;
    (void) id;
    bool ok = sc_push_event(SC_EVENT_PHONE3D_PAIR);
    (void) ok; // ignore failure
    return interval;
}

static void
stop_pairing(struct sc_phone3d_tools *tools) {
    if (tools->pair_timer) {
        SDL_RemoveTimer(tools->pair_timer);
        tools->pair_timer = 0;
    }
}

static void
show_pairing(struct sc_phone3d_tools *tools) {
    struct sc_phone3d_list *list = &tools->ui->list;
    static const char *const steps[][2] = {
        {"On the other phone", "Same Wi-Fi network as this computer"},
        {"Settings, Developer options", "Then Wireless debugging"},
        {"Pair device with QR code", "Scan the code above"},
    };
    stop_pairing(tools);
    sc_phone3d_list_reset(list, "Without any cable", "Pair a phone");
    list->has_back = true;

    struct sc_rand rand;
    sc_rand_init(&rand);
    snprintf(tools->pair_name, sizeof(tools->pair_name), "wrappy-%08x",
             (unsigned) sc_rand_u32(&rand));
    snprintf(tools->pair_password, sizeof(tools->pair_password), "%010u",
             (unsigned) sc_rand_u32(&rand));
    tools->pair_host[0] = '\0';
    tools->pair = SC_PHONE3D_PAIR_WAITING;

    char text[SC_QR_CODE_MAX_LENGTH + 1];
    snprintf(text, sizeof(text), "WIFI:T:ADB;S:%s;P:%s;;", tools->pair_name,
             tools->pair_password);
    sc_phone3d_list_set_image(list, sc_qr_code_create(text));
    for (unsigned i = 0; i < ARRAY_LEN(steps); ++i) {
        sc_phone3d_list_add(list, steps[i][0], steps[i][1], i);
    }
    sc_phone3d_list_filter(list);
    tools->pair_timer = SDL_AddTimer(PAIR_INTERVAL, on_pair_timer, NULL);
}

void
sc_phone3d_tools_step_pairing(struct sc_phone3d_tools *tools) {
    if (tools->page != SC_PHONE3D_PAGE_PAIR
            || tools->ui->panel != SC_PHONE3D_PANEL_LIST) {
        stop_pairing(tools);
        return;
    }
    // one request at a time
    if (!tools->request && (tools->pair == SC_PHONE3D_PAIR_WAITING
                            || tools->pair == SC_PHONE3D_PAIR_PAIRED)) {
        push_page_request(tools, REQUEST_SERVICES, NULL);
    }
}

// Search the phone among the services: "name<tab>type<tab>address:port"
static void
find_service(struct sc_phone3d_tools *tools, char *output) {
    bool pairing = tools->pair == SC_PHONE3D_PAIR_WAITING;
    for (char *line = strtok(output, "\r\n"); line;
            line = strtok(NULL, "\r\n")) {
        char name[128];
        char type[64];
        char address[64];
        if (sscanf(line, "%127s %63s %63s", name, type, address) != 3) {
            continue;
        }
        const char *port = strrchr(address, ':');
        if (!port) {
            continue;
        }
        size_t host_len = port - address;
        if (pairing) {
            if (strcmp(name, tools->pair_name)
                    || !strstr(type, "_adb-tls-pairing")) {
                continue;
            }
            SDL_strlcpy(tools->pair_host, address, host_len + 1);
        } else if (!strstr(type, "_adb-tls-connect")
                || strlen(tools->pair_host) != host_len
                || strncmp(address, tools->pair_host, host_len)) {
            continue;
        }

        char *command;
        int r = pairing ? asprintf(&command, "%s %s", address,
                                   tools->pair_password)
                        : asprintf(&command, "%s", address);
        if (r == -1) {
            LOG_OOM();
            return;
        }
        tools->pair = pairing ? SC_PHONE3D_PAIR_PAIRING
                              : SC_PHONE3D_PAIR_CONNECTING;
        toast(tools, pairing ? "Pairing" : "Connecting");
        push_page_request(tools, pairing ? REQUEST_PAIR : REQUEST_CONNECT,
                          command);
        return;
    }
}

static void
on_pairing_result(struct sc_phone3d_tools *tools, enum request_type type,
                  const char *output) {
    if (type == REQUEST_PAIR) {
        if (output && strstr(output, "Successfully paired")) {
            tools->pair = SC_PHONE3D_PAIR_PAIRED;
            toast(tools, "Paired");
        } else {
            toast(tools, "Pairing failed: scan again");
            show_pairing(tools); // another code
        }
        return;
    }
    // even if adb has already connected to it by itself
    if (output && strstr(output, "connected to")) {
        toast(tools, "Phone connected");
        sc_phone3d_tools_open(tools, SC_PHONE3D_PAGE_PHONES);
    } else {
        tools->pair = SC_PHONE3D_PAIR_PAIRED; // try again
    }
}

// --- Modes

static void
stop_macro(struct sc_phone3d_tools *tools);

static void
set_mode(struct sc_phone3d_tools *tools, enum sc_phone3d_mode mode) {
    enum sc_phone3d_mode old = tools->mode;
    if (old == SC_PHONE3D_MODE_RECORD || old == SC_PHONE3D_MODE_PLAY) {
        stop_macro(tools);
    }
    if (tools->dragging) {
        sc_annotations_end(&tools->annotations);
        tools->dragging = false;
    }
    if (old == SC_PHONE3D_MODE_DRAW) {
        sc_annotations_clear(&tools->annotations);
    }
    tools->key_placed = false;
    tools->mode = mode;
    tools->ui->keys = mode == SC_PHONE3D_MODE_KEYS || tools->keys_on
                    ? &tools->keys : NULL;
    if (mode == SC_PHONE3D_MODE_NONE) {
        sc_phone3d_ui_close_bar(tools->ui);
    }
}

// the buttons of the bar to draw, after those of the tools
enum {
    DRAW_UNDO = SC_ANNOTATION_TOOL_COUNT,
    DRAW_CLEAR,
    DRAW_DONE,
};

static void
start_drawing(struct sc_phone3d_tools *tools) {
    set_mode(tools, SC_PHONE3D_MODE_DRAW);
    struct sc_phone3d_bar *bar = sc_phone3d_ui_open_bar(tools->ui, "");
    for (int i = 0; i < SC_ANNOTATION_TOOL_COUNT; ++i) {
        bar->buttons[i] = sc_annotation_tool_names[i];
    }
    bar->second_row = SC_ANNOTATION_TOOL_COUNT;
    bar->buttons[DRAW_UNDO] = "Undo";
    bar->buttons[DRAW_CLEAR] = "Clear";
    bar->buttons[DRAW_DONE] = "Done";
    bar->selected = 1 << tools->pen;
    bar->color = tools->color;
}

static void
start_text_selection(struct sc_phone3d_tools *tools) {
    set_mode(tools, SC_PHONE3D_MODE_TEXT);
    struct sc_phone3d_bar *bar =
        sc_phone3d_ui_open_bar(tools->ui, "Drag over the text");
    bar->buttons[0] = "All";
    bar->buttons[1] = "Cancel";
}

struct recognition {
    SDL_Surface *image;
    char *text;
};

static void
recognition_run(struct sc_device_tasks *tasks, void *data) {
    (void) tasks;
    struct recognition *recognition = data;
    recognition->text = sc_text_recognition_run(recognition->image);
}

static void
recognition_done(void *data, void *userdata) {
    struct recognition *recognition = data;
    struct sc_phone3d_tools *tools = userdata;
    const char *text = recognition->text;
    if (text && *text && !SDL_SetClipboardText(text)) {
        LOGW("Could not copy the text: %s", SDL_GetError());
        text = NULL;
    }
    toast(tools, !text ? "Could not read the text"
                       : *text ? "Text copied" : "No text found");
}

static void
recognition_destroy(void *data) {
    struct recognition *recognition = data;
    SDL_DestroySurface(recognition->image);
    free(recognition->text);
    free(recognition);
}

void
sc_phone3d_tools_copy_text(struct sc_phone3d_tools *tools, SDL_Surface *image) {
    if (!image) {
        toast(tools, "Could not read the text");
        return;
    }

    const SDL_FPoint *p = tools->selection;
    int x0 = CLAMP(MIN(p[0].x, p[1].x), 0, 1) * image->w;
    int y0 = CLAMP(MIN(p[0].y, p[1].y), 0, 1) * image->h;
    int x1 = CLAMP(MAX(p[0].x, p[1].x), 0, 1) * image->w;
    int y1 = CLAMP(MAX(p[0].y, p[1].y), 0, 1) * image->h;
    SDL_Rect rect = {x0, y0, x1 - x0, y1 - y0};
    if (rect.w < 8 || rect.h < 8) {
        // just a click: the whole screen
        rect = (SDL_Rect) {0, 0, image->w, image->h};
    }

    struct recognition *recognition = calloc(1, sizeof(*recognition));
    SDL_Surface *area = SDL_CreateSurface(rect.w, rect.h,
                                          SDL_PIXELFORMAT_RGBA32);
    if (!recognition || !area
            || !SDL_SetSurfaceBlendMode(image, SDL_BLENDMODE_NONE)
            || !SDL_BlitSurface(image, &rect, area, NULL)) {
        LOGW("Could not read the text");
        free(recognition);
        SDL_DestroySurface(area);
        SDL_DestroySurface(image);
        return;
    }
    SDL_DestroySurface(image);
    recognition->image = area;
    struct sc_device_task task = {
        .run = recognition_run,
        .done = recognition_done,
        .destroy = recognition_destroy,
        .data = recognition,
        .userdata = tools,
    };
    sc_device_tasks_push(&tools->tasks, &task);
}

static void
select_text(struct sc_phone3d_tools *tools) {
    // the selection must not be visible on the image
    set_mode(tools, SC_PHONE3D_MODE_NONE);
    run_command(tools, SC_PHONE3D_COMMAND_COPY_TEXT);
}

// --- Macros

#define MACRO_EXTENSION ".macro"
#define MACRO_REPEAT_DELAY 700 // in milliseconds

static char *
get_data_dir(const struct sc_phone3d_tools *tools, const char *name) {
    char *dir = tools->settings->dir
              ? sc_file_build_path(tools->settings->dir, name) : NULL;
    if (dir && !SDL_CreateDirectory(dir)) {
        LOGW("Could not create %s: %s", dir, SDL_GetError());
        free(dir);
        dir = NULL;
    }
    return dir;
}

char *
sc_phone3d_tools_get_macros_dir(const struct sc_phone3d_tools *tools) {
    return get_data_dir(tools, "macros");
}

static int
compare_names(const void *a, const void *b) {
    return -strcmp(*(char *const *) a, *(char *const *) b);
}

static void
show_macros(struct sc_phone3d_tools *tools) {
    struct sc_phone3d_list *list = &tools->ui->list;
    sc_phone3d_list_reset(list, "Of this computer", "Macros");
    list->has_back = true;
    list->buttons[0] = "Record";
    list->buttons[1] = "Folder";
    SDL_free(tools->macro_names);
    tools->macro_names = NULL;
    tools->macro_count = 0;
    char *dir = sc_phone3d_tools_get_macros_dir(tools);
    if (dir) {
        tools->macro_names = SDL_GlobDirectory(dir, "*" MACRO_EXTENSION, 0,
                                               &tools->macro_count);
        free(dir);
    }
    if (!tools->macro_names) {
        tools->macro_count = 0;
    }
    if (tools->macro_count) {
        // the latest first
        qsort(tools->macro_names, tools->macro_count, sizeof(char *),
              compare_names);
    }
    for (int i = 0; i < tools->macro_count; ++i) {
        char label[128];
        SDL_utf8strlcpy(label, tools->macro_names[i], sizeof(label));
        char *extension = strstr(label, MACRO_EXTENSION);
        if (extension) {
            *extension = '\0';
        }
        struct sc_phone3d_list_item *item =
            sc_phone3d_list_add(list, label, "Click to play", i);
        if (item) {
            item->button = "Loop";
        }
    }
    set_message(tools, "Record what you do on the phone");
    sc_phone3d_list_filter(list);
}

static void
start_recording_macro(struct sc_phone3d_tools *tools) {
    set_mode(tools, SC_PHONE3D_MODE_RECORD);
    sc_macro_destroy(&tools->macro);
    tools->macro_started = 0;
    struct sc_phone3d_bar *bar =
        sc_phone3d_ui_open_bar(tools->ui, "Recording a macro");
    bar->buttons[0] = "Save";
    bar->buttons[1] = "Cancel";
}

static void
save_macro(struct sc_phone3d_tools *tools) {
    bool empty = !tools->macro.count;
    char *path = NULL;
    char *dir = empty ? NULL : sc_phone3d_tools_get_macros_dir(tools);
    SDL_Time now;
    SDL_DateTime date;
    if (dir && SDL_GetCurrentTime(&now)
            && SDL_TimeToDateTime(now, &date, true)) {
        char name[80];
        snprintf(name, sizeof(name),
                 "Macro %04d-%02d-%02d %02d.%02d.%02d" MACRO_EXTENSION,
                 date.year, date.month, date.day, date.hour, date.minute,
                 date.second);
        path = sc_file_build_path(dir, name);
    }
    bool ok = path && sc_macro_save(&tools->macro, path);
    free(path);
    free(dir);
    set_mode(tools, SC_PHONE3D_MODE_NONE);
    toast(tools, ok ? "Macro saved" : empty ? "Nothing was recorded"
                                            : "Could not save");
    if (ok) {
        sc_phone3d_tools_open(tools, SC_PHONE3D_PAGE_MACROS);
    }
}

static Uint32 SDLCALL
on_macro_timer(void *userdata, SDL_TimerID id, Uint32 interval) {
    (void) userdata;
    (void) id;
    (void) interval;
    bool ok = sc_push_event(SC_EVENT_PHONE3D_MACRO);
    (void) ok; // ignore failure
    return 0;
}

static void
play_macro(struct sc_phone3d_tools *tools, int index, bool repeat) {
    if (index >= tools->macro_count) {
        return;
    }
    const char *name = tools->macro_names[index];
    char *dir = sc_phone3d_tools_get_macros_dir(tools);
    char *path = dir ? sc_file_build_path(dir, name) : NULL;
    free(dir);
    set_mode(tools, SC_PHONE3D_MODE_NONE);
    sc_macro_destroy(&tools->macro);
    bool ok = path && sc_macro_load(&tools->macro, path);
    free(path);
    if (!ok || !tools->macro.count) {
        toast(tools, "This macro is not valid");
        return;
    }

    tools->mode = SC_PHONE3D_MODE_PLAY;
    tools->macro_repeat = repeat;
    tools->macro_next = 0;
    tools->macro_started = SDL_GetTicks();
    struct sc_phone3d_bar *bar =
        sc_phone3d_ui_open_bar(tools->ui, repeat ? "Playing in a loop"
                                                 : "Playing a macro");
    bar->buttons[0] = "Stop";
    sc_phone3d_tools_step_macro(tools);
}

void
sc_phone3d_tools_step_macro(struct sc_phone3d_tools *tools) {
    if (tools->mode != SC_PHONE3D_MODE_PLAY) {
        return; // stopped since
    }
    const struct sc_macro *macro = &tools->macro;
    uint64_t elapsed = SDL_GetTicks() - tools->macro_started;
    while (tools->macro_next < macro->count
            && macro->steps[tools->macro_next].time <= elapsed) {
        push_step(tools, &macro->steps[tools->macro_next++]);
    }

    uint32_t delay;
    if (tools->macro_next < macro->count) {
        delay = macro->steps[tools->macro_next].time - elapsed;
    } else if (tools->macro_repeat) {
        tools->macro_next = 0;
        tools->macro_started = SDL_GetTicks() + MACRO_REPEAT_DELAY;
        delay = MACRO_REPEAT_DELAY;
    } else {
        set_mode(tools, SC_PHONE3D_MODE_NONE);
        toast(tools, "Macro done");
        return;
    }
    if (tools->macro_timer) {
        SDL_RemoveTimer(tools->macro_timer);
    }
    tools->macro_timer = SDL_AddTimer(MAX(1, delay), on_macro_timer, NULL);
}

static void
stop_macro(struct sc_phone3d_tools *tools) {
    if (tools->macro_timer) {
        SDL_RemoveTimer(tools->macro_timer);
        tools->macro_timer = 0;
    }
    if (tools->mode == SC_PHONE3D_MODE_PLAY) {
        // nothing must stay pressed
        for (size_t i = 0; i < tools->macro_next; ++i) {
            struct sc_macro_step release;
            if (sc_macro_get_release(&tools->macro, i, tools->macro_next,
                                     &release)) {
                push_step(tools, &release); // it does not own anything
            }
        }
    }
}

// All the messages sent to the device
static void
on_control_msg(const struct sc_control_msg *msg, void *userdata) {
    struct sc_phone3d_tools *tools = userdata;
    bool record = tools->mode == SC_PHONE3D_MODE_RECORD;
    bool follow = tools->same_input && tools->follower_count;
    if (!record && !follow) {
        return;
    }
    uint64_t now = SDL_GetTicks();
    uint32_t time = 0;
    if (record && tools->macro_started) {
        time = now - tools->macro_started;
    }
    struct sc_macro_step step;
    if (!sc_macro_step_init(&step, time, msg)) {
        return;
    }
    if (follow) {
        send_to_followers(tools, &step);
    }
    if (record) {
        if (!tools->macro_started) {
            tools->macro_started = now; // it starts now
        }
        sc_macro_push(&tools->macro, &step);
    } else {
        sc_macro_step_destroy(&step);
    }
}

// --- Game keys

static char *
get_keys_path(const struct sc_phone3d_tools *tools) {
    char *dir = *tools->keys_package ? get_data_dir(tools, "game-keys") : NULL;
    char name[140];
    snprintf(name, sizeof(name), "%s.txt", tools->keys_package);
    char *path = dir ? sc_file_build_path(dir, name) : NULL;
    free(dir);
    return path;
}

static void
touch_game_key(enum sc_game_keys_action action, int pointer, float x, float y,
               void *userdata) {
    struct sc_phone3d_tools *tools = userdata;
    struct sc_size size = *tools->frame_size;
    struct sc_control_msg msg = {
        .type = SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT,
        .inject_touch_event = {
            .action = action == SC_GAME_KEYS_DOWN ? AMOTION_EVENT_ACTION_DOWN
                    : action == SC_GAME_KEYS_MOVE ? AMOTION_EVENT_ACTION_MOVE
                    : AMOTION_EVENT_ACTION_UP,
            .pointer_id = 1000 + pointer,
            .position = {
                .screen_size = size,
                .point = {
                    .x = MIN(x * size.width, size.width - 1),
                    .y = MIN(y * size.height, size.height - 1),
                },
            },
            .pressure = action == SC_GAME_KEYS_UP ? 0 : 1,
        },
    };
    if (!sc_controller_push_msg(tools->controller, &msg)) {
        LOGW("Could not request 'inject touch event'");
    }
}

static float
get_frame_ratio(const struct sc_phone3d_tools *tools) {
    struct sc_size size = *tools->frame_size;
    return size.width && size.height ? (float) size.width / size.height : 1;
}

static void
release_game_keys(struct sc_phone3d_tools *tools) {
    sc_game_keys_release(&tools->keys, get_frame_ratio(tools), touch_game_key,
                         tools);
}

static void
save_game_keys(const struct sc_phone3d_tools *tools) {
    char *path = get_keys_path(tools);
    if (path) {
        sc_game_keys_save(&tools->keys, path);
        free(path);
    }
}

static void
show_game_keys(struct sc_phone3d_tools *tools) {
    struct sc_phone3d_list *list = &tools->ui->list;
    sc_phone3d_list_clear_items(list);
    SDL_utf8strlcpy(list->title, get_app_name(tools, tools->keys_package),
                    sizeof(list->title));
    list->buttons[0] = tools->keys_on ? "Turn off" : "Turn on";
    list->buttons[1] = "Add keys";
    for (int i = 0; i < tools->keys.count; ++i) {
        const struct sc_game_key *key = &tools->keys.keys[i];
        bool stick = key->scancode == SDL_SCANCODE_UNKNOWN;
        struct sc_phone3d_list_item *item =
            sc_phone3d_list_add(list, sc_game_keys_get_name(key),
                                stick ? "Stick to move" : "Touches the screen",
                                i);
        if (item) {
            item->button = "Remove";
        }
    }
    set_message(tools, "No key for this app yet");
    sc_phone3d_list_filter(list);
}

static void
load_game_keys(struct sc_phone3d_tools *tools, char *package) {
    package[strcspn(package, " \r\n")] = '\0';
    // it is used as a file name
    if (strspn(package, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                        "0123456789._") != strlen(package)) {
        *package = '\0';
    }
    if (*package && strcmp(package, tools->keys_package)) {
        release_game_keys(tools);
        SDL_strlcpy(tools->keys_package, package, sizeof(tools->keys_package));
        char *path = get_keys_path(tools);
        if (path) {
            sc_game_keys_load(&tools->keys, path);
            free(path);
        }
    }
    show_game_keys(tools);
}

static void
place_game_keys(struct sc_phone3d_tools *tools) {
    release_game_keys(tools);
    set_mode(tools, SC_PHONE3D_MODE_KEYS);
    struct sc_phone3d_bar *bar =
        sc_phone3d_ui_open_bar(tools->ui, "Click where it taps");
    bar->buttons[0] = "Key";
    bar->buttons[1] = "WASD";
    bar->buttons[2] = "Done";
    bar->selected = tools->keys_stick ? 2 : 1;
}

static void
add_game_key(struct sc_phone3d_tools *tools, SDL_Scancode scancode) {
    if (!sc_game_keys_add(&tools->keys, scancode, tools->key_point.x,
                          tools->key_point.y)) {
        toast(tools, "Too many keys");
    }
    save_game_keys(tools);
    tools->key_placed = false;
    SDL_strlcpy(tools->ui->bar.title, "Click where it taps",
                sizeof(tools->ui->bar.title));
}

bool
sc_phone3d_tools_handle_key(struct sc_phone3d_tools *tools,
                            const SDL_Event *event) {
    if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        release_game_keys(tools);
        return false;
    }
    if (event->type == SDL_EVENT_TEXT_INPUT) {
        return tools->key_consumed;
    }

    const SDL_KeyboardEvent *key = &event->key;
    bool down = event->type == SDL_EVENT_KEY_DOWN;
    bool consumed = false;
    if (tools->mode == SC_PHONE3D_MODE_KEYS) {
        consumed = true;
        if (down && !key->repeat && key->scancode == SDL_SCANCODE_ESCAPE) {
            if (tools->key_placed) {
                tools->key_placed = false;
                SDL_strlcpy(tools->ui->bar.title, "Click where it taps",
                            sizeof(tools->ui->bar.title));
            } else {
                set_mode(tools, SC_PHONE3D_MODE_NONE);
            }
        } else if (down && !key->repeat && tools->key_placed
                && key->scancode != SDL_SCANCODE_UNKNOWN) {
            add_game_key(tools, key->scancode);
        }
    } else if (tools->mode == SC_PHONE3D_MODE_DRAW
            || tools->mode == SC_PHONE3D_MODE_TEXT) {
        if (key->scancode == SDL_SCANCODE_ESCAPE) {
            consumed = true;
            if (down) {
                set_mode(tools, SC_PHONE3D_MODE_NONE);
            }
        }
    } else if (tools->keys_on) {
        consumed = sc_game_keys_handle(&tools->keys, key->scancode, down,
                                       get_frame_ratio(tools), touch_game_key,
                                       tools);
    }
    if (down) {
        tools->key_consumed = consumed;
    }
    return consumed;
}

bool
sc_phone3d_tools_uses_pointer(const struct sc_phone3d_tools *tools) {
    return tools->mode == SC_PHONE3D_MODE_DRAW
        || tools->mode == SC_PHONE3D_MODE_TEXT
        || tools->mode == SC_PHONE3D_MODE_KEYS;
}

void
sc_phone3d_tools_point(struct sc_phone3d_tools *tools,
                       enum sc_phone3d_pointer type, SDL_FPoint frame,
                       SDL_FPoint content) {
    bool keys = tools->mode == SC_PHONE3D_MODE_KEYS;
    bool text = tools->mode == SC_PHONE3D_MODE_TEXT;
    if (type == SC_PHONE3D_POINTER_DOWN) {
        if (keys) {
            tools->key_point = frame;
            if (tools->keys_stick) {
                add_game_key(tools, SDL_SCANCODE_UNKNOWN);
            } else {
                tools->key_placed = true;
                SDL_strlcpy(tools->ui->bar.title, "Now press the key",
                            sizeof(tools->ui->bar.title));
            }
            return;
        }
        tools->selection[0] = content;
        tools->selection[1] = content;
        tools->dragging =
            sc_annotations_begin(&tools->annotations,
                                 text ? SC_ANNOTATION_SELECTION : tools->pen,
                                 tools->color, frame);
        return;
    }
    if (!tools->dragging) {
        return;
    }
    sc_annotations_move(&tools->annotations, frame);
    tools->selection[1] = content;
    if (type == SC_PHONE3D_POINTER_UP) {
        if (text) {
            // remove the selection
            sc_annotations_clear(&tools->annotations);
            tools->dragging = false;
            select_text(tools);
        } else {
            sc_annotations_end(&tools->annotations);
            tools->dragging = false;
        }
    }
}

static void
run_bar_button(struct sc_phone3d_tools *tools, int index) {
    struct sc_phone3d_bar *bar = &tools->ui->bar;
    switch (tools->mode) {
        case SC_PHONE3D_MODE_DRAW:
            if (index < SC_ANNOTATION_TOOL_COUNT) {
                tools->pen = index;
                bar->selected = 1 << index;
            } else if (index == DRAW_UNDO) {
                sc_annotations_undo(&tools->annotations);
            } else if (index == DRAW_CLEAR) {
                sc_annotations_clear(&tools->annotations);
            } else {
                set_mode(tools, SC_PHONE3D_MODE_NONE);
            }
            break;
        case SC_PHONE3D_MODE_TEXT:
            if (index == 0) {
                memset(tools->selection, 0, sizeof(tools->selection));
                select_text(tools);
            } else {
                set_mode(tools, SC_PHONE3D_MODE_NONE);
            }
            break;
        case SC_PHONE3D_MODE_KEYS:
            if (index < 2) {
                tools->keys_stick = index == 1;
                bar->selected = 1 << index;
                tools->key_placed = false;
                SDL_strlcpy(bar->title, tools->keys_stick
                                            ? "Click on the stick"
                                            : "Click where it taps",
                            sizeof(bar->title));
            } else {
                set_mode(tools, SC_PHONE3D_MODE_NONE);
                sc_phone3d_tools_open(tools, SC_PHONE3D_PAGE_KEYS);
            }
            break;
        case SC_PHONE3D_MODE_RECORD:
            if (index == 0) {
                save_macro(tools);
            } else {
                set_mode(tools, SC_PHONE3D_MODE_NONE);
            }
            break;
        case SC_PHONE3D_MODE_PLAY:
            set_mode(tools, SC_PHONE3D_MODE_NONE);
            break;
        default:
            break;
    }
}

// --- Bug report

struct report {
    char *dir;
    bool success;
};

static void
report_run(struct sc_device_tasks *tasks, void *data) {
    struct report *report = data;
    report->success = sc_bug_report_collect(tasks, report->dir);
}

static void
report_done(void *data, void *userdata) {
    struct report *report = data;
    struct sc_phone3d_tools *tools = userdata;
    toast(tools, report->success ? "Bug report saved" : "Report incomplete");
}

static void
report_destroy(void *data) {
    struct report *report = data;
    free(report->dir);
    free(report);
}

void
sc_phone3d_tools_complete_report(struct sc_phone3d_tools *tools,
                                 const char *dir) {
    struct report *report = malloc(sizeof(*report));
    char *copy = strdup(dir);
    if (!report || !copy) {
        LOG_OOM();
        free(report);
        free(copy);
        return;
    }
    report->dir = copy;
    report->success = false;
    struct sc_device_task task = {
        .run = report_run,
        .done = report_done,
        .destroy = report_destroy,
        .data = report,
        .userdata = tools,
    };
    toast(tools, "Collecting the logs");
    sc_device_tasks_push(&tools->tasks, &task);
}

// --- Common

static void
show_main(struct sc_phone3d_tools *tools) {
    struct sc_phone3d_list *list = &tools->ui->list;
    sc_phone3d_list_reset(list, "What to do", "Tools");
    list->tiles = true;
    for (unsigned i = 0; i < ARRAY_LEN(MAIN_ITEMS); ++i) {
        int id = MAIN_ITEMS[i].id;
        const char *detail = MAIN_ITEMS[i].detail;
        if (is_link(tools) && id != MAIN_DRAW && id != MAIN_TEXT
                && id != MAIN_REPLAY && id != MAIN_MACROS && id != MAIN_KEYS
                && id != MAIN_BACKGROUND) {
            continue; // done by Wrappy Link, or only possible with adb
        }
        if (id == MAIN_ALERTS) {
            detail = tools->alerts ? "On: also when you use other apps"
                                   : "New notifications on this computer";
        }
        struct sc_phone3d_list_item *item =
            sc_phone3d_list_add(list, MAIN_ITEMS[i].label, detail, id);
        if (!item) {
            break;
        }
        item->icon = MAIN_ITEMS[i].icon;
        item->marked = (id == MAIN_ALERTS && tools->alerts)
                    || (id == MAIN_KEYS && tools->keys_on)
                    || (id == MAIN_PHONES && tools->same_input);
    }
    sc_phone3d_list_filter(list);
}

void
sc_phone3d_tools_open(struct sc_phone3d_tools *tools,
                      enum sc_phone3d_page page) {
    struct sc_phone3d_list *list = &tools->ui->list;
    tools->page = page;
    tools->request = 0;
    clear_output(tools);
    switch (page) {
        case SC_PHONE3D_PAGE_MAIN:
            show_main(tools);
            break;
        case SC_PHONE3D_PAGE_FILES: {
            char *dir = strdup(tools->dir ? tools->dir : STORAGE);
            open_directory(tools, dir);
            return;
        }
        case SC_PHONE3D_PAGE_APPS:
            sc_phone3d_list_reset(list, "Apps of the phone",
                                  tools->apps_in_window ? "Open in a window"
                                                        : "Apps");
            list->has_back = true;
            list->searchable = true;
            if (tools->apps) {
                show_apps(tools);
            } else {
                push_page_request(tools, REQUEST_APPS, NULL);
            }
            break;
        case SC_PHONE3D_PAGE_NOTIFICATIONS:
            sc_phone3d_list_reset(list, "Of the phone", "Notifications");
            list->has_back = true;
            request_notifications(tools, true);
            break;
        case SC_PHONE3D_PAGE_TESTS:
            sc_phone3d_list_reset(list, "Try your app with",
                                  "Test switches");
            list->has_back = true;
            request_tests(tools);
            break;
        case SC_PHONE3D_PAGE_LANGUAGES:
            sc_phone3d_list_reset(list, "Language of the app",
                                  get_app_name(tools, tools->test_package));
            list->has_back = true;
            for (unsigned i = 0; i < ARRAY_LEN(LANGUAGES); ++i) {
                struct sc_phone3d_list_item *item =
                    sc_phone3d_list_add(list, LANGUAGES[i].name,
                                        LANGUAGES[i].tag, i);
                if (item) {
                    item->marked =
                        !strcmp(LANGUAGES[i].tag, tools->test_language);
                }
            }
            sc_phone3d_list_filter(list);
            break;
        case SC_PHONE3D_PAGE_PHONES:
            sc_phone3d_list_reset(list, "Connected to this computer",
                                  "Phones");
            list->has_back = true;
            push_page_request(tools, REQUEST_PHONES, NULL);
            break;
        case SC_PHONE3D_PAGE_PAIR:
            show_pairing(tools);
            break;
        case SC_PHONE3D_PAGE_MACROS:
            show_macros(tools);
            break;
        case SC_PHONE3D_PAGE_KEYS: {
            sc_phone3d_list_reset(list, "Game keys", "Game keys");
            list->has_back = true;
            if (is_link(tools)) {
                // the application is unknown, share the keys between them
                char package[] = SC_LINK_SERIAL;
                load_game_keys(tools, package);
                break;
            }
            char *command = strdup(GET_PACKAGE "echo \"$p\"");
            if (command) {
                push_page_request(tools, REQUEST_KEYS, command);
            }
            break;
        }
    }
    if (tools->request) {
        set_message(tools, "Loading...");
    }
    sc_phone3d_ui_open_list(tools->ui);
}

static void
request_done(void *data, void *userdata) {
    struct request *request = data;
    struct sc_phone3d_tools *tools = userdata;
    char *output = request->output;
    request->output = NULL; // taken

    // those which may be received at any time
    if (request->type == REQUEST_BATTERY) {
        if (output) {
            tools->battery = sc_device_info_parse_battery(output);
            tools->ui->battery_level = tools->battery.level;
            tools->ui->battery_charging = tools->battery.charging;
        }
        tools->ui->connection = output ? tools->connection : "No reply";
        free(output);
        return;
    }
    if (request->type == REQUEST_APPS && output) {
        free(tools->apps);
        free(tools->apps_output);
        tools->apps_output = output;
        tools->apps = sc_device_info_parse_apps(output, &tools->app_count);
        output = NULL;
    }
    if (request->id != tools->request) {
        if (request->type == REQUEST_NOTIFICATIONS && output) {
            size_t count;
            struct sc_device_notification *list =
                sc_device_info_parse_notifications(output, &count);
            alert_notifications(tools, list, count);
            free(list);
        }
        free(output);
        return;
    }

    tools->request = 0;
    if (tools->page == SC_PHONE3D_PAGE_PAIR) {
        if (request->type != REQUEST_SERVICES) {
            on_pairing_result(tools, request->type, output);
        } else if (output) {
            find_service(tools, output);
        }
        free(output);
        return;
    }
    if (!output && request->type != REQUEST_APPS) {
        sc_phone3d_list_clear_items(&tools->ui->list);
        set_message(tools, "The phone did not answer");
        return;
    }

    clear_output(tools);
    switch (request->type) {
        case REQUEST_FILES:
            tools->output = output;
            tools->files =
                sc_device_info_parse_files(output, &tools->file_count);
            show_files(tools);
            set_message(tools, "Empty folder");
            break;
        case REQUEST_APPS:
            show_apps(tools);
            set_message(tools, "Could not list the apps");
            break;
        case REQUEST_NOTIFICATIONS:
            tools->output = output;
            tools->notifications = sc_device_info_parse_notifications(
                output, &tools->notification_count);
            alert_notifications(tools, tools->notifications,
                                tools->notification_count);
            show_notifications(tools);
            set_message(tools, "No notification");
            break;
        case REQUEST_TESTS:
            parse_tests(tools, output);
            free(output);
            show_tests(tools);
            break;
        case REQUEST_PHONES:
            show_phones(tools, output);
            free(output);
            break;
        case REQUEST_KEYS:
            load_game_keys(tools, output);
            free(output);
            break;
        default:
            free(output);
            break;
    }
}

static void
go_back(struct sc_phone3d_tools *tools) {
    if (tools->page == SC_PHONE3D_PAGE_FILES && open_parent_directory(tools)) {
        return;
    }
    sc_phone3d_tools_open(tools, tools->page == SC_PHONE3D_PAGE_LANGUAGES
                                    ? SC_PHONE3D_PAGE_TESTS
                                    : tools->page == SC_PHONE3D_PAGE_PAIR
                                    ? SC_PHONE3D_PAGE_PHONES
                                    : SC_PHONE3D_PAGE_MAIN);
}

static Uint32 SDLCALL
on_poll_timer(void *userdata, SDL_TimerID id, Uint32 interval) {
    (void) userdata;
    (void) id;
    bool ok = sc_push_event(SC_EVENT_PHONE3D_POLL);
    (void) ok; // ignore failure
    return interval;
}

static void
toggle_alerts(struct sc_phone3d_tools *tools) {
    tools->alerts = !tools->alerts;
    tools->alerts_primed = false; // do not show those already there
    if (tools->alerts) {
        if (!tools->apps) {
            push_request(tools, REQUEST_APPS, NULL); // for their names
        }
        request_notifications(tools, false);
    }
    SDL_RemoveTimer(tools->poll_timer);
    tools->poll_timer =
        SDL_AddTimer(tools->alerts ? ALERTS_INTERVAL : POLL_INTERVAL,
                     on_poll_timer, NULL);
    toast(tools, tools->alerts ? "Alerts on" : "Alerts off");
}

static void
run_item(struct sc_phone3d_tools *tools, int index, bool button) {
    const struct sc_phone3d_list *list = &tools->ui->list;
    if (index < 0 || index >= list->count) {
        return; // the list has changed
    }
    int id = list->items[index].id;
    switch (tools->page) {
        case SC_PHONE3D_PAGE_MAIN: {
            if (id == MAIN_REPLAY || id == MAIN_REPORT) {
                sc_phone3d_ui_close_panel(tools->ui);
                run_command(tools, id == MAIN_REPLAY
                                    ? SC_PHONE3D_COMMAND_SAVE_REPLAY
                                    : SC_PHONE3D_COMMAND_BUG_REPORT);
                break;
            }
            if (id == MAIN_DRAW) {
                start_drawing(tools);
                break;
            }
            if (id == MAIN_TEXT) {
                if (sc_text_recognition_is_available()) {
                    start_text_selection(tools);
                } else {
                    toast(tools, "Only on macOS for now");
                }
                break;
            }
            if (id == MAIN_ALERTS) {
                toggle_alerts(tools);
                show_main(tools);
                break;
            }
            if (id == MAIN_BACKGROUND) {
                sc_phone3d_ui_open_showcase(tools->ui);
                break;
            }
            tools->apps_in_window = id == MAIN_APP_WINDOW;
            static const enum sc_phone3d_page pages[] = {
                [MAIN_FILES] = SC_PHONE3D_PAGE_FILES,
                [MAIN_APP_WINDOW] = SC_PHONE3D_PAGE_APPS,
                [MAIN_PAIR] = SC_PHONE3D_PAGE_PAIR,
                [MAIN_APPS] = SC_PHONE3D_PAGE_APPS,
                [MAIN_NOTIFICATIONS] = SC_PHONE3D_PAGE_NOTIFICATIONS,
                [MAIN_TESTS] = SC_PHONE3D_PAGE_TESTS,
                [MAIN_PHONES] = SC_PHONE3D_PAGE_PHONES,
                [MAIN_MACROS] = SC_PHONE3D_PAGE_MACROS,
                [MAIN_KEYS] = SC_PHONE3D_PAGE_KEYS,
            };
            sc_phone3d_tools_open(tools, pages[id]);
            break;
        }
        case SC_PHONE3D_PAGE_FILES: {
            if ((size_t) id >= tools->file_count) {
                return;
            }
            const struct sc_device_file *file = &tools->files[id];
            if (button || !file->directory) {
                save_file(tools, file);
            } else {
                char *dir;
                if (asprintf(&dir, "%s%s/", tools->dir, file->name) == -1) {
                    dir = NULL;
                }
                open_directory(tools, dir);
            }
            break;
        }
        case SC_PHONE3D_PAGE_APPS:
            if ((size_t) id >= tools->app_count) {
                return;
            }
            if (button != tools->apps_in_window) {
                open_app_window(tools, &tools->apps[id]);
            } else {
                start_app(tools, tools->apps[id].package);
                sc_phone3d_ui_close_panel(tools->ui);
            }
            break;
        case SC_PHONE3D_PAGE_NOTIFICATIONS:
            if ((size_t) id < tools->notification_count) {
                start_app(tools, tools->notifications[id].package);
                sc_phone3d_ui_close_panel(tools->ui);
            }
            break;
        case SC_PHONE3D_PAGE_TESTS:
            if (id == TEST_LANGUAGE) {
                sc_phone3d_tools_open(tools, SC_PHONE3D_PAGE_LANGUAGES);
            } else {
                switch_test(tools, id);
            }
            break;
        case SC_PHONE3D_PAGE_LANGUAGES:
            sc_phone3d_tools_open(tools, SC_PHONE3D_PAGE_TESTS);
            set_language(tools, LANGUAGES[id].tag);
            break;
        case SC_PHONE3D_PAGE_PAIR:
            break; // only explanations
        case SC_PHONE3D_PAGE_MACROS:
            play_macro(tools, id, button);
            break;
        case SC_PHONE3D_PAGE_KEYS:
            if (button && id < tools->keys.count) {
                release_game_keys(tools);
                sc_game_keys_remove(&tools->keys, id);
                save_game_keys(tools);
                show_game_keys(tools);
            }
            break;
        case SC_PHONE3D_PAGE_PHONES: {
            if (id == PHONES_SAME_INPUT) {
                tools->same_input = !tools->same_input;
                list->items[index].marked = tools->same_input;
                list->items[index].button = tools->same_input ? "On" : "Off";
                break;
            }
            const char *serial = list->items[index].detail;
            if (strcmp(serial, tools->tasks.serial)) {
                open_phone(tools, serial);
            }
            break;
        }
    }
}

static void
run_button(struct sc_phone3d_tools *tools, int index) {
    switch (tools->page) {
        case SC_PHONE3D_PAGE_FILES:
            if (index == 0) {
                SDL_ShowOpenFileDialog(on_files_chosen, NULL, tools->window,
                                       NULL, 0, NULL, true);
            } else if (index == 2) {
                run_command(tools, SC_PHONE3D_COMMAND_OPEN_CAPTURES);
            } else {
                tools->latest_first = !tools->latest_first;
                show_files(tools);
                sc_phone3d_ui_open_list(tools->ui);
            }
            break;
        case SC_PHONE3D_PAGE_NOTIFICATIONS:
            if (index == 0) {
                request_notifications(tools, true);
            } else if (index == 1) {
                toggle_alerts(tools);
                tools->ui->list.buttons[1] = tools->alerts ? "Alerts on"
                                                           : "Alerts off";
            } else {
                struct sc_control_msg msg;
                msg.type = SC_CONTROL_MSG_TYPE_EXPAND_NOTIFICATION_PANEL;
                if (!sc_controller_push_msg(tools->controller, &msg)) {
                    LOGW("Could not request 'expand notification panel'");
                }
                sc_phone3d_ui_close_panel(tools->ui);
            }
            break;
        case SC_PHONE3D_PAGE_TESTS:
            restore_tests(tools);
            break;
        case SC_PHONE3D_PAGE_PHONES:
            if (index == 0) {
                push_page_request(tools, REQUEST_PHONES, NULL);
            } else {
                sc_phone3d_tools_open(tools, SC_PHONE3D_PAGE_PAIR);
            }
            break;
        case SC_PHONE3D_PAGE_MACROS:
            if (index == 0) {
                start_recording_macro(tools);
            } else {
                run_command(tools, SC_PHONE3D_COMMAND_OPEN_MACROS);
            }
            break;
        case SC_PHONE3D_PAGE_KEYS:
            if (!*tools->keys_package) {
                break; // not known yet
            }
            if (index == 1) {
                place_game_keys(tools);
                break;
            }
            release_game_keys(tools);
            tools->keys_on = !tools->keys_on;
            tools->ui->keys = tools->keys_on ? &tools->keys : NULL;
            show_game_keys(tools);
            if (tools->keys_on) {
                sc_phone3d_ui_close_panel(tools->ui); // ready to play
            }
            toast(tools, tools->keys_on ? "Game keys on" : "Game keys off");
            break;
        default:
            break;
    }
}

bool
sc_phone3d_tools_run_action(struct sc_phone3d_tools *tools,
                            struct sc_phone3d_action action) {
    switch (action.type) {
        case SC_PHONE3D_ACTION_OPEN_TOOLS:
            sc_phone3d_tools_open(tools, SC_PHONE3D_PAGE_MAIN);
            return true;
        case SC_PHONE3D_ACTION_LIST_ITEM:
            run_item(tools, action.index, false);
            return true;
        case SC_PHONE3D_ACTION_LIST_ITEM_BUTTON:
            run_item(tools, action.index, true);
            return true;
        case SC_PHONE3D_ACTION_LIST_BUTTON:
            run_button(tools, action.index);
            return true;
        case SC_PHONE3D_ACTION_LIST_BACK:
            go_back(tools);
            return true;
        case SC_PHONE3D_ACTION_LIST_CANCEL:
            sc_file_pusher_cancel(tools->fp);
            tools->ui->list.progress = -1;
            return true;
        case SC_PHONE3D_ACTION_BAR_BUTTON:
            run_bar_button(tools, action.index);
            return true;
        case SC_PHONE3D_ACTION_BAR_COLOR:
            tools->color = action.index;
            tools->ui->bar.color = action.index;
            return true;
        default:
            return false;
    }
}

void
sc_phone3d_tools_poll(struct sc_phone3d_tools *tools) {
    if (is_link(tools)) {
        tools->ui->connection = tools->connection;
        return;
    }
    char *command = strdup("dumpsys battery");
    if (command) {
        push_request(tools, REQUEST_BATTERY, command);
    }
    if (tools->alerts) {
        request_notifications(tools, false);
    }
}

bool
sc_phone3d_tools_init(struct sc_phone3d_tools *tools, struct sc_phone3d_ui *ui,
                      const struct sc_phone3d_settings *settings,
                      struct sc_controller *controller,
                      struct sc_file_pusher *fp, const char *serial,
                      SDL_Window *window, const struct sc_size *frame_size,
                      const struct sc_phone3d_tools_callbacks *cbs,
                      void *cbs_userdata) {
    assert(controller && fp);
    memset(tools, 0, sizeof(*tools));
    if (!sc_device_tasks_init(&tools->tasks, serial)) {
        return false;
    }
    tools->cbs = cbs;
    tools->cbs_userdata = cbs_userdata;
    tools->ui = ui;
    tools->settings = settings;
    tools->controller = controller;
    tools->fp = fp;
    tools->window = window;
    tools->frame_size = frame_size;
    tools->battery.level = -1;
    tools->connection = is_link(tools) ? "Link"
                      : strchr(serial, ':') || strstr(serial, "._adb-tls")
                      ? "Wi-Fi"
                      : strncmp(serial, "emulator-", 9) ? "USB" : "Emulator";
    sc_annotations_init(&tools->annotations);
    sc_macro_init(&tools->macro);
    sc_game_keys_init(&tools->keys);
    controller->observer = on_control_msg;
    controller->observer_userdata = tools;
    fp->report_progress = true;
    sc_phone3d_tools_poll(tools);
    tools->poll_timer = SDL_AddTimer(POLL_INTERVAL, on_poll_timer, NULL);
    return true;
}

void
sc_phone3d_tools_stop(struct sc_phone3d_tools *tools) {
    SDL_RemoveTimer(tools->poll_timer);
    stop_pairing(tools);
    tools->controller->observer = NULL;
    if (tools->macro_timer) {
        SDL_RemoveTimer(tools->macro_timer);
        tools->macro_timer = 0;
    }
    sc_device_tasks_stop(&tools->tasks);
}

void
sc_phone3d_tools_destroy(struct sc_phone3d_tools *tools) {
    sc_device_tasks_destroy(&tools->tasks);
    clear_output(tools);
    free(tools->dir);
    free(tools->apps);
    free(tools->apps_output);
    SDL_free(tools->macro_names);
    sc_macro_destroy(&tools->macro);
    sc_annotations_destroy(&tools->annotations);
    for (int i = 0; i < tools->follower_count; ++i) {
        SDL_DestroyProcess(tools->followers[i]); // they keep running
    }
}
