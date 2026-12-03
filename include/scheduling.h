#ifndef SCHEDULING_H
#define SCHEDULING_H

#include <stdbool.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#define SUPERVISOR_PRIORITY (tskIDLE_PRIORITY + 4U)

typedef struct {
    uint32_t high_wait_us;
    bool high_acquired_before_medium_finished;
} InversionResult;

bool run_priority_inversion(bool use_mutex, InversionResult *result);

#endif
