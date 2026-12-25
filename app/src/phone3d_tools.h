#ifndef SC_PHONE3D_TOOLS_H
#define SC_PHONE3D_TOOLS_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>

#include "annotations.h"
#include "controller.h"
#include "coords.h"
#include "device_info.h"
#include "device_tasks.h"
#include "file_pusher.h"
#include "game_keys.h"
#include "macro.h"
#include "phone3d_settings.h"
#include "phone3d_ui.h"

// The tools of the 3D phone: they fill the list of the interface, and act on
// the device in the background
//
// All the functions must be called from the main thread.

enum sc_phone3d_page {
    SC_PHONE3D_PAGE_MAIN,
    SC_PHONE3D_PAGE_FILES,
    SC_PHONE3D_PAGE_APPS,
    SC_PHONE3D_PAGE_TESTS,
    SC_PHONE3D_PAGE_LANGUAGES,
    SC_PHONE3D_PAGE_NOTIFICATIONS,
    SC_PHONE3D_PAGE_PHONES,
    SC_PHONE3D_PAGE_PAIR,
    SC_PHONE3D_PAGE_MACROS,
    SC_PHONE3D_PAGE_KEYS,
};

// what the bar is for
enum sc_phone3d_mode {
    SC_PHONE3D_MODE_NONE,
    SC_PHONE3D_MODE_DRAW,
    SC_PHONE3D_MODE_TEXT, // select an area to copy its text
    SC_PHONE3D_MODE_KEYS, // place the keys
    SC_PHONE3D_MODE_RECORD, // record a macro
    SC_PHONE3D_MODE_PLAY, // execute it
};

enum sc_phone3d_pointer {
    SC_PHONE3D_POINTER_DOWN,
    SC_PHONE3D_POINTER_MOVE,
    SC_PHONE3D_POINTER_UP,
};

enum sc_phone3d_pair {
    SC_PHONE3D_PAIR_WAITING, // for the other phone to scan the code
    SC_PHONE3D_PAIR_PAIRING,
    SC_PHONE3D_PAIR_PAIRED, // waiting for it to accept connections
    SC_PHONE3D_PAIR_CONNECTING,
};

#define SC_PHONE3D_MAX_FOLLOWERS 8
// the apps whose language can be changed before restoring them
#define SC_PHONE3D_MAX_LANGUAGES 16

// the settings of the device changed by the tests, as strings
enum sc_phone3d_test {
    SC_PHONE3D_TEST_NIGHT,
    SC_PHONE3D_TEST_FONT,
    SC_PHONE3D_TEST_DENSITY,
    SC_PHONE3D_TEST_NETWORK,
    SC_PHONE3D_TEST_ANIMATIONS,
    SC_PHONE3D_TEST_TOUCHES,
    SC_PHONE3D_TEST_LAYOUT,
    SC_PHONE3D_TEST_COUNT,
};

// what the tools ask to the window
enum sc_phone3d_command {
    SC_PHONE3D_COMMAND_OPEN_CAPTURES,
    SC_PHONE3D_COMMAND_SAVE_REPLAY,
    SC_PHONE3D_COMMAND_BUG_REPORT,
    SC_PHONE3D_COMMAND_OPEN_MACROS, // their directory
    SC_PHONE3D_COMMAND_COPY_TEXT, // see sc_phone3d_tools_copy_text()
};

struct sc_phone3d_tools_callbacks {
    void (*on_command)(enum sc_phone3d_command command, void *userdata);
};

struct sc_phone3d_tools {
    const struct sc_phone3d_tools_callbacks *cbs;
    void *cbs_userdata;

    struct sc_phone3d_ui *ui;
    const struct sc_phone3d_settings *settings;
    struct sc_controller *controller;
    struct sc_file_pusher *fp;
    struct sc_device_tasks tasks;
    SDL_Window *window; // for the dialogs

    enum sc_phone3d_page page;
    unsigned request; // identifies the last request filling the page

    // the output of the last request, the strings of the arrays point into it
    char *output;

    char *dir; // the directory shown, ending by '/'
    bool latest_first;
    struct sc_device_file *files;
    size_t file_count;

    char *apps_output; // kept for the whole session
    struct sc_device_app *apps;
    size_t app_count;
    bool apps_in_window; // open them there unless their button is clicked

    char tests[SC_PHONE3D_TEST_COUNT][32];
    char original_tests[SC_PHONE3D_TEST_COUNT][32]; // to restore them
    struct {
        char package[128];
        char tag[32];
    } original_languages[SC_PHONE3D_MAX_LANGUAGES]; // of the changed apps
    int original_language_count;
    bool tests_known;
    int physical_density;
    char test_package[128]; // the application in the foreground
    char test_language[32];

    struct sc_device_notification *notifications;
    size_t notification_count;
    bool alerts; // show the new notifications
    bool alerts_primed; // the existing ones are known
    uint32_t alerts_seen[64];
    unsigned alerts_seen_count;

    const struct sc_size *frame_size; // of the video, owned by the caller

    enum sc_phone3d_mode mode;
    bool dragging; // over the screen, in this mode

    struct sc_annotations annotations;
    enum sc_annotation_tool pen;
    int color;

    SDL_FPoint selection[2]; // in content coordinates

    struct sc_macro macro; // being recorded or executed
    char **macro_names; // the files, sorted
    int macro_count;
    uint64_t macro_started; // 0 if nothing is recorded yet
    size_t macro_next; // the next step to execute
    bool macro_repeat;
    SDL_TimerID macro_timer;

    struct sc_game_keys keys;
    char keys_package[128]; // the application they are for
    bool keys_on;
    bool keys_stick; // place the stick rather than a key
    bool key_placed; // waiting for its key
    SDL_FPoint key_point;
    bool key_consumed; // also ignore the text it produces

    // the windows of the other phones, repeating the input of this one
    SDL_Process *followers[SC_PHONE3D_MAX_FOLLOWERS];
    int follower_count;
    bool same_input;

    enum sc_phone3d_pair pair;
    char pair_name[32];
    char pair_password[16];
    char pair_host[64]; // the address of the phone, without the port
    SDL_TimerID pair_timer;

    struct sc_device_battery battery;
    const char *connection; // how the device is connected, static string
    SDL_TimerID poll_timer;
};

// The controller and the file pusher must not be NULL
bool
sc_phone3d_tools_init(struct sc_phone3d_tools *tools, struct sc_phone3d_ui *ui,
                      const struct sc_phone3d_settings *settings,
                      struct sc_controller *controller,
                      struct sc_file_pusher *fp, const char *serial,
                      SDL_Window *window, const struct sc_size *frame_size,
                      const struct sc_phone3d_tools_callbacks *cbs,
                      void *cbs_userdata);

// Interrupt the requests in progress
void
sc_phone3d_tools_stop(struct sc_phone3d_tools *tools);

void
sc_phone3d_tools_destroy(struct sc_phone3d_tools *tools);

void
sc_phone3d_tools_open(struct sc_phone3d_tools *tools,
                      enum sc_phone3d_page page);

// Are the clicks on the screen for the tools rather than for the device?
bool
sc_phone3d_tools_uses_pointer(const struct sc_phone3d_tools *tools);

// The point is given in normalized coordinates of the video frame, and of the
// content (the same once rotated as displayed)
void
sc_phone3d_tools_point(struct sc_phone3d_tools *tools,
                       enum sc_phone3d_pointer type, SDL_FPoint frame,
                       SDL_FPoint content);

// Return true if the event is for the tools (including the loss of the focus)
bool
sc_phone3d_tools_handle_key(struct sc_phone3d_tools *tools,
                            const SDL_Event *event);

// Copy the text of the selected area of this image of the content (the tools
// take ownership of it)
void
sc_phone3d_tools_copy_text(struct sc_phone3d_tools *tools, SDL_Surface *image);

// To be called for each SC_EVENT_PHONE3D_MACRO
void
sc_phone3d_tools_step_macro(struct sc_phone3d_tools *tools);

// To be called for each SC_EVENT_PHONE3D_PAIR
void
sc_phone3d_tools_step_pairing(struct sc_phone3d_tools *tools);

// Repeat an input event of another window (a line of a macro)
void
sc_phone3d_tools_follow(struct sc_phone3d_tools *tools, const char *line);

// The directory of the macros, to be freed by free(), or NULL on error
char *
sc_phone3d_tools_get_macros_dir(const struct sc_phone3d_tools *tools);

// Return false if the action is not for the tools
bool
sc_phone3d_tools_run_action(struct sc_phone3d_tools *tools,
                            struct sc_phone3d_action action);

// Return the directory of the device where the files must be sent, to be freed
// by free(), or NULL for the default one
char *
sc_phone3d_tools_get_push_target(const struct sc_phone3d_tools *tools);

// To be called for each SC_EVENT_FILE_PROGRESS
void
sc_phone3d_tools_on_progress(struct sc_phone3d_tools *tools,
                             const struct sc_file_progress *progress);

// Complete a bug report, in a directory already containing the images
void
sc_phone3d_tools_complete_report(struct sc_phone3d_tools *tools,
                                 const char *dir);

// To be called for each SC_EVENT_PHONE3D_POLL
void
sc_phone3d_tools_poll(struct sc_phone3d_tools *tools);

#endif
