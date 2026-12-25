#ifndef SC_BUG_REPORT_H
#define SC_BUG_REPORT_H

#include "common.h"

#include <stdbool.h>

#include "device_tasks.h"

// Write the details and the logs of the device in an existing directory
//
// It executes several adb commands, so it must be called from a device task.
bool
sc_bug_report_collect(struct sc_device_tasks *tasks, const char *dir);

#endif
