#include <inttypes.h>
#include <stdio.h>

#include "pico/stdlib.h"
#include "scheduling.h"
#include "unity.h"

#define LOW_PRIORITY  (tskIDLE_PRIORITY + 1U)
#define HIGH_PRIORITY (tskIDLE_PRIORITY + 3U)

typedef struct {
    uint32_t first_us;
    uint32_t second_us;
    uint32_t head_start_us;
} WorkerTimes;

void setUp(void) {}
void tearDown(void) {}

static void busy_busy(void *parameter)
{
    (void)parameter;
    for (;;) {
    }
}

static void busy_yield(void *parameter)
{
    (void)parameter;
    for (;;) {
        taskYIELD();
    }
}

static uint64_t runtime_us(TaskHandle_t task)
{
    TaskStatus_t info;
    vTaskGetInfo(task, &info, pdFALSE, eInvalid);
    return info.ulRunTimeCounter;
}

static WorkerTimes measure_workers(TaskFunction_t first_work, UBaseType_t first_priority,
                                   TaskFunction_t second_work, UBaseType_t second_priority,
                                   bool staggered)
{
    TaskHandle_t first;
    TaskHandle_t second;
    BaseType_t created = xTaskCreate(first_work, "first", configMINIMAL_STACK_SIZE,
                                     NULL, first_priority, &first);
    TEST_ASSERT_EQUAL(pdPASS, created);

    uint64_t first_baseline = 0;
    if (staggered) {
        vTaskDelay(pdMS_TO_TICKS(20));
        first_baseline = runtime_us(first);
    }
    created = xTaskCreate(second_work, "second", configMINIMAL_STACK_SIZE,
                          NULL, second_priority, &second);
    if (created != pdPASS) {
        vTaskDelete(first);
        TEST_FAIL_MESSAGE("Could not create second worker");
    }

    vTaskDelay(pdMS_TO_TICKS(100));
    WorkerTimes times = {
        .first_us = (uint32_t)(runtime_us(first) - first_baseline),
        .second_us = (uint32_t)runtime_us(second),
        .head_start_us = (uint32_t)first_baseline,
    };
    vTaskDelete(first);
    vTaskDelete(second);

    printf("CPU time in us: first=%" PRIu32 ", second=%" PRIu32
           ", first alone=%" PRIu32 "\n", times.first_us, times.second_us,
           times.head_start_us);
    TEST_ASSERT_UINT32_WITHIN(20000, 100000, times.first_us + times.second_us);
    return times;
}

static void test_binary_semaphore_priority_inversion(void)
{
    InversionResult result;
    TEST_ASSERT_TRUE(run_priority_inversion(false, &result));
    printf("Binary semaphore high wait in microseconds: %" PRIu32 "\n", result.high_wait_us);
    TEST_ASSERT_FALSE(result.high_acquired_before_medium_finished);
    TEST_ASSERT_UINT32_WITHIN(25000, 130000, result.high_wait_us);
}

static void test_mutex_priority_inheritance(void)
{
    InversionResult result;
    TEST_ASSERT_TRUE(run_priority_inversion(true, &result));
    printf("Mutex high wait in us: %" PRIu32 "\n", result.high_wait_us);
    TEST_ASSERT_TRUE(result.high_acquired_before_medium_finished);
    TEST_ASSERT_UINT32_WITHIN(10000, 30000, result.high_wait_us);
}

static void test_equal_priority_both_busy(void)
{
    WorkerTimes times = measure_workers(busy_busy, LOW_PRIORITY,
                                        busy_busy, LOW_PRIORITY, false);
    TEST_ASSERT_UINT32_WITHIN(15000, 50000, times.first_us);
    TEST_ASSERT_UINT32_WITHIN(15000, 50000, times.second_us);
}

static void test_equal_priority_both_yield(void)
{
    WorkerTimes times = measure_workers(busy_yield, LOW_PRIORITY,
                                        busy_yield, LOW_PRIORITY, false);
    TEST_ASSERT_UINT32_WITHIN(15000, 50000, times.first_us);
    TEST_ASSERT_UINT32_WITHIN(15000, 50000, times.second_us);
}

static void test_equal_priority_busy_and_yield(void)
{
    WorkerTimes times = measure_workers(busy_busy, LOW_PRIORITY,
                                        busy_yield, LOW_PRIORITY, false);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(3U * times.second_us, times.first_us);
}

static void test_different_priority_busy_high_starts_first(void)
{
    WorkerTimes times = measure_workers(busy_busy, HIGH_PRIORITY,
                                        busy_busy, LOW_PRIORITY, true);
    TEST_ASSERT_UINT32_WITHIN(4000, 20000, times.head_start_us);
    TEST_ASSERT_UINT32_WITHIN(1000, 0, times.second_us);
}

static void test_different_priority_busy_low_starts_first(void)
{
    WorkerTimes times = measure_workers(busy_busy, LOW_PRIORITY,
                                        busy_busy, HIGH_PRIORITY, true);
    TEST_ASSERT_UINT32_WITHIN(4000, 20000, times.head_start_us);
    TEST_ASSERT_UINT32_WITHIN(1000, 0, times.first_us);
}

static void test_different_priority_both_yield(void)
{
    WorkerTimes times = measure_workers(busy_yield, HIGH_PRIORITY,
                                        busy_yield, LOW_PRIORITY, false);
    TEST_ASSERT_UINT32_WITHIN(1000, 0, times.second_us);
}

static void supervisor(void *parameter)
{
    (void)parameter;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000)); // Waits for the python/unity to hook together.
        UNITY_BEGIN();
        RUN_TEST(test_binary_semaphore_priority_inversion);
        RUN_TEST(test_mutex_priority_inheritance);
        RUN_TEST(test_equal_priority_both_busy);
        RUN_TEST(test_equal_priority_both_yield);
        RUN_TEST(test_equal_priority_busy_and_yield);
        RUN_TEST(test_different_priority_busy_high_starts_first);
        RUN_TEST(test_different_priority_busy_low_starts_first);
        RUN_TEST(test_different_priority_both_yield);
        UNITY_END();
    }
}

int main(void)
{
    stdio_init_all();
    if (xTaskCreate(supervisor, "tests", 2U * configMINIMAL_STACK_SIZE,
                    NULL, SUPERVISOR_PRIORITY, NULL) == pdPASS) {
        vTaskStartScheduler();
    }
    panic("Unity/RTOS exploded");
}
