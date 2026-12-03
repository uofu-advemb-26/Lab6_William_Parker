#include <inttypes.h>
#include <stdio.h>

#include "pico/stdlib.h"
#include "scheduling.h"

/// @brief Supervisor task function, runs all the tests
/// @param parameter Pointer to theany parameters
static void supervisor(void *parameter)
{
    (void)parameter;
    for (unsigned int i = 0; i < 2U; ++i) {
        InversionResult result;
        const char *name = i == 0 ? "Binary semaphore" : "Mutex";
        if (run_priority_inversion(i != 0, &result)) {
            printf("%s: high waited %" PRIu32 " us, acquired %s medium finished\n",
                   name, result.high_wait_us,
                   result.high_acquired_before_medium_finished ? "before" : "after");
        } else {
            printf("%s: experiment failed\n", name);
        }
    }
    vTaskDelete(NULL);
}
/// @brief main
/// @param  
/// @return 
int main(void)
{
    stdio_init_all();
    if (xTaskCreate(supervisor, "supervisor", 2U * configMINIMAL_STACK_SIZE,
                    NULL, SUPERVISOR_PRIORITY, NULL) == pdPASS) {
        vTaskStartScheduler();
    }
    panic("RTOS exploded");
}
