#ifndef B3_ANALOG_H
#define B3_ANALOG_H
#include <Arduino.h>

// Set to true just before vTaskStartScheduler(). Before that, only setup()
// runs, so no locking is needed (and FreeRTOS calls are not yet allowed).
extern volatile bool analog_lock_enabled;

// Atomic (w.r.t. other tasks) ADC read: the Due's analogRead() is not
// re-entrant, so concurrent tasks could corrupt each other's conversions.
int analog_read_safe(uint8_t pin);
#endif
