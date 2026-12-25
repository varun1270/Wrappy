#include "device_tasks.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "events.h"
#include "util/log.h"

bool
sc_device_tasks_init(struct sc_device_tasks *tasks, const char *serial) {
    tasks->serial = strdup(serial);
    if (!tasks->serial) {
        LOG_OOM();
        return false;
    }
    if (!sc_mutex_init(&tasks->mutex)) {
        goto error_free_serial;
    }
    if (!sc_cond_init(&tasks->cond)) {
        goto error_destroy_mutex;
    }
    if (!sc_intr_init(&tasks->intr)) {
        goto error_destroy_cond;
    }

    sc_vecdeque_init(&tasks->queue);
    tasks->started = false;
    tasks->stopped = false;
    return true;

error_destroy_cond:
    sc_cond_destroy(&tasks->cond);
error_destroy_mutex:
    sc_mutex_destroy(&tasks->mutex);
error_free_serial:
    free(tasks->serial);
    return false;
}

static int
run_device_tasks(void *userdata) {
    struct sc_device_tasks *tasks = userdata;

    for (;;) {
        sc_mutex_lock(&tasks->mutex);
        while (!tasks->stopped && sc_vecdeque_is_empty(&tasks->queue)) {
            sc_cond_wait(&tasks->cond, &tasks->mutex);
        }
        if (tasks->stopped) {
            sc_mutex_unlock(&tasks->mutex);
            return 0;
        }
        struct sc_device_task task = sc_vecdeque_pop(&tasks->queue);
        sc_mutex_unlock(&tasks->mutex);

        task.run(tasks, task.data);

        struct sc_device_task *completed = malloc(sizeof(*completed));
        if (!completed) {
            LOG_OOM();
            task.destroy(task.data);
            continue;
        }
        *completed = task;
        if (!sc_push_event_with_data(SC_EVENT_DEVICE_TASK_DONE, completed)) {
            sc_device_task_complete(completed, true);
        }
    }
}

bool
sc_device_tasks_push(struct sc_device_tasks *tasks,
                     const struct sc_device_task *task) {
    assert(task->run && task->done && task->destroy);

    // most sessions do not need the thread
    if (!tasks->started) {
        if (!sc_thread_create(&tasks->thread, run_device_tasks, "wrappy-tasks",
                              tasks)) {
            LOGE("Could not start the device tasks thread");
            task->destroy(task->data);
            return false;
        }
        tasks->started = true;
    }

    sc_mutex_lock(&tasks->mutex);
    bool ok = !tasks->stopped && sc_vecdeque_push(&tasks->queue, *task);
    if (ok) {
        sc_cond_signal(&tasks->cond);
    }
    sc_mutex_unlock(&tasks->mutex);
    if (!ok) {
        task->destroy(task->data);
    }
    return ok;
}

void
sc_device_tasks_stop(struct sc_device_tasks *tasks) {
    sc_mutex_lock(&tasks->mutex);
    tasks->stopped = true;
    sc_cond_signal(&tasks->cond);
    sc_mutex_unlock(&tasks->mutex);
    sc_intr_interrupt(&tasks->intr);
}

void
sc_device_tasks_destroy(struct sc_device_tasks *tasks) {
    if (tasks->started) {
        sc_thread_join(&tasks->thread, NULL);
    }
    while (!sc_vecdeque_is_empty(&tasks->queue)) {
        struct sc_device_task task = sc_vecdeque_pop(&tasks->queue);
        task.destroy(task.data);
    }
    sc_vecdeque_destroy(&tasks->queue);
    sc_intr_destroy(&tasks->intr);
    sc_cond_destroy(&tasks->cond);
    sc_mutex_destroy(&tasks->mutex);
    free(tasks->serial);
}

void
sc_device_task_complete(void *event_data, bool closing) {
    struct sc_device_task *task = event_data;
    if (!closing) {
        task->done(task->data, task->userdata);
    }
    task->destroy(task->data);
    free(task);
}
