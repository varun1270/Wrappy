#include "file_pusher.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "adb/adb.h"
#include "compat.h"
#include "control_msg.h"
#include "controller.h"
#include "events.h"
#include "util/file.h"
#include "server.h"
#include "util/log.h"
#include "util/str.h"
#include "util/tick.h"

#define DEFAULT_PUSH_TARGET "/sdcard/Download/"

static void
sc_file_pusher_request_destroy(struct sc_file_pusher_request *req) {
    free(req->file);
    free(req->target);
}

bool
sc_file_pusher_init(struct sc_file_pusher *fp, struct sc_controller *controller,
                    const char *serial, const char *push_target) {
    assert(controller);
    assert(serial);

    sc_vecdeque_init(&fp->queue);

    bool ok = sc_mutex_init(&fp->mutex);
    if (!ok) {
        return false;
    }

    ok = sc_cond_init(&fp->event_cond);
    if (!ok) {
        sc_mutex_destroy(&fp->mutex);
        return false;
    }

    ok = sc_intr_init(&fp->intr);
    if (!ok) {
        sc_cond_destroy(&fp->event_cond);
        sc_mutex_destroy(&fp->mutex);
        return false;
    }

    fp->serial = strdup(serial);
    if (!fp->serial) {
        LOG_OOM();
        sc_intr_destroy(&fp->intr);
        sc_cond_destroy(&fp->event_cond);
        sc_mutex_destroy(&fp->mutex);
        return false;
    }

    // lazy initialization
    fp->initialized = false;

    fp->stopped = false;

    fp->push_target = push_target ? push_target : DEFAULT_PUSH_TARGET;
    fp->controller = controller;
    fp->report_progress = false;
    fp->canceled = false;

    return true;
}

void
sc_file_pusher_destroy(struct sc_file_pusher *fp) {
    sc_cond_destroy(&fp->event_cond);
    sc_mutex_destroy(&fp->mutex);
    sc_intr_destroy(&fp->intr);
    free(fp->serial);

    while (!sc_vecdeque_is_empty(&fp->queue)) {
        struct sc_file_pusher_request *req = sc_vecdeque_popref(&fp->queue);
        assert(req);
        sc_file_pusher_request_destroy(req);
    }
    sc_vecdeque_destroy(&fp->queue);
}

bool
sc_file_pusher_request(struct sc_file_pusher *fp,
                       enum sc_file_pusher_action action, char *file) {
    return sc_file_pusher_request_to(fp, action, file, NULL);
}

bool
sc_file_pusher_request_to(struct sc_file_pusher *fp,
                          enum sc_file_pusher_action action, char *file,
                          char *target) {
    if (!strcmp(fp->serial, SC_LINK_SERIAL)) {
        // Wrappy Link reads this output, and sends the file by itself
        if (action == SC_FILE_PUSHER_ACTION_PULL_FILE) {
            return false;
        }
        printf("link-file:%s\n", file);
        fflush(stdout);
        free(file);
        free(target);
        return true;
    }

    // start file_pusher if it's used for the first time
    if (!fp->initialized) {
        if (!sc_file_pusher_start(fp)) {
            return false;
        }
        fp->initialized = true;
    }

    LOGI("Request to %s %s",
         action == SC_FILE_PUSHER_ACTION_INSTALL_APK
            ? "install" : action == SC_FILE_PUSHER_ACTION_PUSH_FILE
            ? "push" : "pull", file);
    struct sc_file_pusher_request req = {
        .action = action,
        .file = file,
        .target = target,
    };

    sc_mutex_lock(&fp->mutex);
    bool was_empty = sc_vecdeque_is_empty(&fp->queue);
    bool res = sc_vecdeque_push(&fp->queue, req);
    if (!res) {
        LOG_OOM();
        sc_mutex_unlock(&fp->mutex);
        return false;
    }

    if (was_empty) {
        sc_cond_signal(&fp->event_cond);
    }
    sc_mutex_unlock(&fp->mutex);

    return true;
}

static bool
request_scan_file(struct sc_file_pusher *fp, const char *path) {
    struct sc_control_msg msg;
    msg.type = SC_CONTROL_MSG_TYPE_SCAN_FILE;
    msg.scan_file.path = strdup(path);
    if (!msg.scan_file.path) {
        LOG_OOM();
        return false;
    }

    if (!sc_controller_push_msg(fp->controller, &msg)) {
        LOGW("Could not request 'scan file'");
        free(msg.scan_file.path);
        return false;
    }

    return true;
}

static const char *
get_file_name(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; ++p) {
        if ((*p == '/' || *p == SC_PATH_SEPARATOR) && p[1]) {
            name = p + 1;
        }
    }
    return name;
}

static void
report_progress(struct sc_file_pusher *fp,
                const struct sc_file_pusher_request *req,
                enum sc_file_progress_state state, uint64_t done,
                uint64_t total) {
    if (!fp->report_progress) {
        return;
    }
    struct sc_file_progress *progress = malloc(sizeof(*progress));
    if (!progress) {
        LOG_OOM();
        return;
    }
    progress->action = req->action;
    progress->state = state;
    progress->done = done;
    progress->total = total;
    SDL_utf8strlcpy(progress->name, get_file_name(req->file),
                    sizeof(progress->name));
    sc_mutex_lock(&fp->mutex);
    progress->pending = sc_vecdeque_size(&fp->queue);
    sc_mutex_unlock(&fp->mutex);
    if (!sc_push_event_with_data(SC_EVENT_FILE_PROGRESS, progress)) {
        free(progress);
    }
}

// the size of a regular file, 0 if unknown
static uint64_t
get_local_size(const char *path) {
    SDL_PathInfo info;
    bool ok = SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE;
    return ok ? info.size : 0;
}

static uint64_t
get_device_size(struct sc_file_pusher *fp, const char *path) {
    char *quoted = sc_adb_quote(path);
    if (!quoted) {
        return 0;
    }
    uint64_t size = 0;
    char *command;
    if (asprintf(&command, "test -f %s && stat -L -c %%s -- %s", quoted, quoted)
            != -1) {
        char *out = sc_adb_shell(&fp->intr, fp->serial, command, NULL,
                                 SC_ADB_SILENT & ~SC_ADB_NO_STDOUT);
        size = out ? strtoull(out, NULL, 10) : 0;
        free(out);
        free(command);
    }
    free(quoted);
    return size;
}

static bool
is_canceled(struct sc_file_pusher *fp) {
    sc_mutex_lock(&fp->mutex);
    bool canceled = fp->canceled || fp->stopped;
    sc_mutex_unlock(&fp->mutex);
    return canceled;
}

// Execute adb while watching the size of the file being written
static bool
transfer(struct sc_file_pusher *fp, const struct sc_file_pusher_request *req,
         const char *const argv[], const char *destination, uint64_t total) {
    sc_pid pid = sc_adb_execute(argv, SC_ADB_NO_STDOUT);
    if (pid == SC_PROCESS_NONE) {
        return false;
    }

    struct sc_process_observer observer;
    if (!sc_process_observer_init(&observer, pid, NULL, NULL)) {
        sc_process_terminate(pid);
        sc_process_wait(pid, true);
        return false;
    }

    bool terminated = false;
    while (!sc_process_observer_timedwait(&observer,
                                          sc_tick_now() + SC_TICK_FROM_MS(400))) {
        if (is_canceled(fp)) {
            if (!terminated) {
                sc_process_terminate(pid);
                terminated = true;
            }
            continue;
        }
        if (total && fp->report_progress) {
            uint64_t done = req->action == SC_FILE_PUSHER_ACTION_PULL_FILE
                          ? get_local_size(destination)
                          : get_device_size(fp, destination);
            report_progress(fp, req, SC_FILE_PROGRESS_RUNNING,
                            MIN(done, total), total);
        }
    }
    sc_process_observer_join(&observer);
    sc_process_observer_destroy(&observer);
    sc_exit_code exit_code = sc_process_wait(pid, true);
    return !exit_code && !terminated;
}

static bool
push_file(struct sc_file_pusher *fp, const struct sc_file_pusher_request *req,
          uint64_t total) {
    const char *target = req->target ? req->target : fp->push_target;
    LOGI("Pushing %s...", req->file);
    const char *const argv[] = {sc_adb_get_executable(), "-s", fp->serial,
                                "push", req->file, target, NULL};
    // if the target is not a directory, the size is just not found
    char *destination = sc_str_concat(target, get_file_name(req->file));
    bool ok = destination && transfer(fp, req, argv, destination, total);
    free(destination);
    if (ok) {
        LOGI("%s successfully pushed to %s", req->file, target);
        request_scan_file(fp, target); // any error already logged
    } else {
        LOGE("Failed to push %s to %s", req->file, target);
    }
    return ok;
}

static bool
pull_file(struct sc_file_pusher *fp, const struct sc_file_pusher_request *req,
          uint64_t total) {
    assert(req->target);
    LOGI("Pulling %s...", req->file);
    const char *const argv[] = {sc_adb_get_executable(), "-s", fp->serial,
                                "pull", "-a", req->file, req->target, NULL};
    bool ok = transfer(fp, req, argv, req->target, total);
    if (ok) {
        LOGI("%s successfully pulled to %s", req->file, req->target);
    } else {
        LOGE("Failed to pull %s to %s", req->file, req->target);
        SDL_PathInfo info;
        if (SDL_GetPathInfo(req->target, &info)
                && info.type == SDL_PATHTYPE_FILE) {
            // it did not exist before: do not keep an incomplete file
            SDL_RemovePath(req->target);
        }
    }
    return ok;
}

static int
run_file_pusher(void *data) {
    struct sc_file_pusher *fp = data;

    for (;;) {
        sc_mutex_lock(&fp->mutex);
        while (!fp->stopped && sc_vecdeque_is_empty(&fp->queue)) {
            sc_cond_wait(&fp->event_cond, &fp->mutex);
        }
        if (fp->stopped) {
            // stop immediately, do not process further events
            sc_mutex_unlock(&fp->mutex);
            break;
        }

        assert(!sc_vecdeque_is_empty(&fp->queue));
        struct sc_file_pusher_request req = sc_vecdeque_pop(&fp->queue);
        fp->canceled = false;
        sc_mutex_unlock(&fp->mutex);

        uint64_t total = req.action == SC_FILE_PUSHER_ACTION_PULL_FILE
                       ? get_device_size(fp, req.file)
                       : get_local_size(req.file);
        report_progress(fp, &req, SC_FILE_PROGRESS_RUNNING, 0, total);

        bool ok;
        if (req.action == SC_FILE_PUSHER_ACTION_INSTALL_APK) {
            LOGI("Installing %s...", req.file);
            ok = sc_adb_install(&fp->intr, fp->serial, req.file, 0);
            if (ok) {
                LOGI("%s successfully installed", req.file);
            } else {
                LOGE("Failed to install %s", req.file);
            }
        } else if (req.action == SC_FILE_PUSHER_ACTION_PUSH_FILE) {
            ok = push_file(fp, &req, total);
        } else {
            ok = pull_file(fp, &req, total);
        }

        report_progress(fp, &req,
                        ok ? SC_FILE_PROGRESS_SUCCESS
                           : is_canceled(fp) ? SC_FILE_PROGRESS_CANCELED
                                             : SC_FILE_PROGRESS_FAILED,
                        total, total);
        sc_file_pusher_request_destroy(&req);
    }
    return 0;
}

void
sc_file_pusher_cancel(struct sc_file_pusher *fp) {
    sc_mutex_lock(&fp->mutex);
    fp->canceled = true;
    while (!sc_vecdeque_is_empty(&fp->queue)) {
        struct sc_file_pusher_request req = sc_vecdeque_pop(&fp->queue);
        sc_file_pusher_request_destroy(&req);
    }
    sc_mutex_unlock(&fp->mutex);
}

bool
sc_file_pusher_start(struct sc_file_pusher *fp) {
    LOGD("Starting file_pusher thread");

    bool ok = sc_thread_create(&fp->thread, run_file_pusher, "wrappy-file", fp);
    if (!ok) {
        LOGE("Could not start file_pusher thread");
        return false;
    }

    return true;
}

void
sc_file_pusher_stop(struct sc_file_pusher *fp) {
    if (fp->initialized) {
        sc_mutex_lock(&fp->mutex);
        fp->stopped = true;
        sc_cond_signal(&fp->event_cond);
        sc_intr_interrupt(&fp->intr);
        sc_mutex_unlock(&fp->mutex);
    }
}

void
sc_file_pusher_join(struct sc_file_pusher *fp) {
    if (fp->initialized) {
        sc_thread_join(&fp->thread, NULL);
    }
}
