#ifndef SC_DEVICE_TASKS_H
#define SC_DEVICE_TASKS_H

#include "common.h"

#include <stdbool.h>

#include "util/intr.h"
#include "util/thread.h"
#include "util/vecdeque.h"

// Requests to the device which take time (typically, adb commands), executed
// one after the other in a separate thread

struct sc_device_tasks;

struct sc_device_task {
    // called from the thread of the tasks
    void (*run)(struct sc_device_tasks *tasks, void *data);
    // called from the main thread once the task is complete
    void (*done)(void *data, void *userdata);
    // called in all cases, even if the task is never executed
    void (*destroy)(void *data);
    void *data;
    void *userdata; // of done()
};

struct sc_device_task_queue SC_VECDEQUE(struct sc_device_task);

struct sc_device_tasks {
    char *serial;
    struct sc_intr intr; // to be used by the tasks

    sc_thread thread;
    bool started;
    sc_mutex mutex;
    sc_cond cond;
    bool stopped;
    struct sc_device_task_queue queue;
};

bool
sc_device_tasks_init(struct sc_device_tasks *tasks, const char *serial);

// Interrupt the current task, and ignore the next ones
void
sc_device_tasks_stop(struct sc_device_tasks *tasks);

// Wait for the end of the thread, then release the resources
void
sc_device_tasks_destroy(struct sc_device_tasks *tasks);

// The data are always destroyed, even on error
bool
sc_device_tasks_push(struct sc_device_tasks *tasks,
                     const struct sc_device_task *task);

// To be called for the data of each SC_EVENT_DEVICE_TASK_DONE event: call
// done(), except if the interface is being closed
void
sc_device_task_complete(void *event_data, bool closing);

#endif
