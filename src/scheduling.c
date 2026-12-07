#include "scheduling.h"

#include "hardware/timer.h"
#include "semphr.h"

enum { LOW, MEDIUM, HIGH, WORKER_COUNT };

typedef struct {
    SemaphoreHandle_t lock;
    TaskHandle_t supervisor;
    TaskHandle_t workers[WORKER_COUNT];
    bool low_acquired;
    bool high_acquired;
    bool medium_finished;
    InversionResult result;
} InversionRun;

static void work_for_us(uint32_t duration)
{
    uint32_t start = time_us_32();
    while (time_us_32() - start < duration) {
    }
}

static void finish_worker(InversionRun *run)
{
    xTaskNotifyGive(run->supervisor);
    vTaskSuspend(NULL);
}
/// @brief The low task function, attempts to acquire the lock and busy waits for a while before releasing it, 
/// if lock is a mutex than it will be able to inherit the priority of the high task and finish faster
/// @param parameter Run struct
static void low_task(void *parameter)
{
    InversionRun *run = parameter;
    run->low_acquired = xSemaphoreTake(run->lock, 0) == pdTRUE;
    xTaskNotifyGive(run->workers[MEDIUM]); // Take semaphore/mutexhen notify medium task to start
    if (run->low_acquired) {
        work_for_us(30000U);
        xSemaphoreGive(run->lock);
    }
    finish_worker(run);
}
/// @brief Medium priority task, waits for the low priority to take the lock, then busy waits.
/// @param parameter Run struct
static void medium_task(void *parameter)
{
    InversionRun *run = parameter;
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY); // Wait for low task to acquire the lock
    xTaskNotifyGive(run->workers[HIGH]); // Notify high task to start, works with mutex to decrease priority inversion issues
    work_for_us(120000U);
    run->medium_finished = true;
    finish_worker(run);
}
/// @brief High priority task function, attempts to acquire the lock and measures how long it takes
/// @param parameter Current Run struct
static void high_task(void *parameter)
{
    InversionRun *run = parameter;
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    vTaskDelay(pdMS_TO_TICKS(20));

    uint32_t start = time_us_32();
    run->high_acquired = xSemaphoreTake(run->lock, pdMS_TO_TICKS(500)) == pdTRUE;
    if (run->high_acquired) {
        run->result.high_wait_us = time_us_32() - start;
        run->result.high_acquired_before_medium_finished = !run->medium_finished;
        xSemaphoreGive(run->lock);
    }
    finish_worker(run);
}
/// @brief Runs a priority inversion test using either a binary semaphore or a mutex
/// @param use_mutex Use a mutex if true, otherwise use a binary semaphore
/// @param result Pointer to the InversionResult struct where the result will be stored
/// @return  Function returns true if the test was able to run to completion
bool run_priority_inversion(bool use_mutex, InversionResult *result)
{
    static const TaskFunction_t functions[] = {low_task, medium_task, high_task};
    static const char *const names[] = {"low", "medium", "high"};
    InversionRun run = {
        .lock = use_mutex ? xSemaphoreCreateMutex() : xSemaphoreCreateBinary(),
        .supervisor = xTaskGetCurrentTaskHandle(),
    };
    if (run.lock == NULL) {
        return false;
    }

    bool complete = use_mutex || xSemaphoreGive(run.lock) == pdTRUE;
    for (int i = 0; complete && i < WORKER_COUNT; ++i) {
        complete = xTaskCreate(functions[i], names[i], configMINIMAL_STACK_SIZE,
                               &run, tskIDLE_PRIORITY + 1U + i,
                               &run.workers[i]) == pdPASS;
    }
    for (int i = 0; complete && i < WORKER_COUNT; ++i) {
        complete = ulTaskNotifyTake(pdFALSE, pdMS_TO_TICKS(1000)) != 0;
    }
    for (int i = 0; i < WORKER_COUNT; ++i) {
        if (run.workers[i] != NULL) {
            vTaskDelete(run.workers[i]);
        }
    }
    vSemaphoreDelete(run.lock);
    *result = run.result;
    return complete && run.low_acquired && run.high_acquired;
}
