#include "b3_analog.h"
#include <FreeRTOS.h>
#include <task.h>

volatile bool analog_lock_enabled = false;

int analog_read_safe(uint8_t pin) {
    if (!analog_lock_enabled) {
        analogRead(pin);            // discarded: lets sample-and-hold settle
        return analogRead(pin);
    }
    vTaskSuspendAll();              // no task switch during the 2 conversions
    analogRead(pin);                // discarded
    int value = analogRead(pin);
    xTaskResumeAll();
    return value;
}
