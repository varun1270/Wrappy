#ifndef SC_FILE_PUSHER_H
#define SC_FILE_PUSHER_H

#include "common.h"

#include <stdbool.h>
#include <stdint.h>

#include "util/intr.h"
#include "util/thread.h"
#include "util/vecdeque.h"

struct sc_controller;

enum sc_file_pusher_action {
    SC_FILE_PUSHER_ACTION_INSTALL_APK,
    SC_FILE_PUSHER_ACTION_PUSH_FILE,
    SC_FILE_PUSHER_ACTION_PULL_FILE,
};

struct sc_file_pusher_request {
    enum sc_file_pusher_action action;
    char *file;
    char *target; // the destination, NULL for the default one
};

enum sc_file_progress_state {
    SC_FILE_PROGRESS_RUNNING,
    SC_FILE_PROGRESS_SUCCESS,
    SC_FILE_PROGRESS_FAILED,
    SC_FILE_PROGRESS_CANCELED,
};

// What happens to a file, sent as an SC_EVENT_FILE_PROGRESS event (the data
// must be freed by free())
struct sc_file_progress {
    enum sc_file_pusher_action action;
    enum sc_file_progress_state state;
    char name[128]; // of the file, possibly truncated
    uint64_t done; // in bytes
    uint64_t total; // 0 if unknown
    unsigned pending; // the number of next files
};

struct sc_file_pusher_request_queue SC_VECDEQUE(struct sc_file_pusher_request);

struct sc_file_pusher {
    struct sc_controller *controller; // used to send SCAN_FILE requests
    char *serial;
    const char *push_target;
    sc_thread thread;
    sc_mutex mutex;
    sc_cond event_cond;
    bool stopped;
    bool initialized;
    struct sc_file_pusher_request_queue queue;

    struct sc_intr intr;

    // send SC_EVENT_FILE_PROGRESS events (to be set before any request)
    bool report_progress;
    bool canceled; // the current request, protected by the mutex
};

bool
sc_file_pusher_init(struct sc_file_pusher *fp, struct sc_controller *controller,
                    const char *serial, const char *push_target);

void
sc_file_pusher_destroy(struct sc_file_pusher *fp);

bool
sc_file_pusher_start(struct sc_file_pusher *fp);

void
sc_file_pusher_stop(struct sc_file_pusher *fp);

void
sc_file_pusher_join(struct sc_file_pusher *fp);

// take ownership of file, and will free() it
bool
sc_file_pusher_request(struct sc_file_pusher *fp,
                       enum sc_file_pusher_action action, char *file);

// The same, to a specific destination: a directory of the device ending by '/'
// to push, or the path of a new local file to pull
//
// take ownership of file and target on success
bool
sc_file_pusher_request_to(struct sc_file_pusher *fp,
                          enum sc_file_pusher_action action, char *file,
                          char *target);

// Stop the current transfer, and forget the next ones
void
sc_file_pusher_cancel(struct sc_file_pusher *fp);

#endif
