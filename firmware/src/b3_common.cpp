#include "b3_common.h"
#include <Arduino.h>
#include <FreeRTOS.h>
#include <task.h>
#include <string.h>  // memcpy


// Unified MIDI output queue (see b3_common.h). NULL until init_midi_queue().
QueueHandle_t midi_queue_g = NULL;

void init_midi_queue(void) {
    midi_queue_g = xQueueCreate(MIDI_QUEUE_LENGTH, sizeof(MidiMessage));
    #ifdef DEBUG
        if (midi_queue_g == NULL) {
            Serial.println(F("FATAL: failed to create MIDI queue"));
        }
    #endif
}

bool queue_midi_message(const byte* data, uint8_t len) {

    if (midi_queue_g == NULL || len == 0 || len > MIDI_MSG_MAX_LEN)
        return false;

    MidiMessage msg;
    msg.len = len;
    memcpy(msg.data, data, len);

    // Non-blocking send (timeout = 0): never let a producer task stall
    // (keyboard/control/drawbars scanning) because the consumer is behind.
    // Worth knowing in DEBUG builds if messages are being dropped, since
    // that points to the consumer task being starved (priority too low)
    // or the queue being undersized.
    BaseType_t queued = xQueueSend(midi_queue_g, &msg, 0);

    #ifdef DEBUG
        if (queued != pdTRUE) {
            Serial.println(F("WARNING: MIDI queue full, message dropped"));
        }
    #endif

    return queued == pdTRUE;
}

void midi_sender_task(void *pvParameters) {

    MidiMessage msg;

    while (1) {
        // Blocks indefinitely until a message is available: this task is
        // purely reactive and costs ~0 CPU when idle.
        if (xQueueReceive(midi_queue_g, &msg, portMAX_DELAY) == pdTRUE) {
            Serial.write(msg.data, msg.len);
        }
    }
}

void logEnter(const char* func) {
    Serial.print(F("Entering: "));
    Serial.println(func);
}

void logExit(const char* func) {
    Serial.print(F("Exiting:  "));
    Serial.println(func);
}

void toggle_builtin_led(uint8_t nb_toggles, uint32_t duration = DELAY_100_MS) {
    
    for (int i = 0; i < nb_toggles; i++) {
        digitalWrite(LED_BUILTIN, HIGH);
        delay(duration);
        digitalWrite(LED_BUILTIN, LOW);
        delay(duration);
    }
}

void set_arduino_unused_pins(void) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif

    pinMode(18, INPUT_PULLUP);
    pinMode(17, INPUT_PULLUP);
    pinMode(53, INPUT_PULLUP);
    pinMode(52, INPUT_PULLUP);    
    pinMode(45, INPUT_PULLUP);    
    pinMode(43, INPUT_PULLUP);
    pinMode(42, INPUT_PULLUP);
    pinMode(40, INPUT_PULLUP);
    pinMode(38, INPUT_PULLUP);
    pinMode(36, INPUT_PULLUP);
    pinMode(34, INPUT_PULLUP);
    pinMode(32, INPUT_PULLUP);
    pinMode(31, INPUT_PULLUP);
    pinMode(30, INPUT_PULLUP);
    pinMode(29, INPUT_PULLUP);
    pinMode(28, INPUT_PULLUP);
    pinMode(27, INPUT_PULLUP);
    pinMode(26, INPUT_PULLUP);
    pinMode(25, INPUT_PULLUP);
    pinMode(24, INPUT_PULLUP);
    pinMode(23, INPUT_PULLUP);
    pinMode(22, INPUT_PULLUP);

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void keep_alive_task(void *pvParameters) {
    while (1) {
        send_control_change(KEEPALIVE_USB_CHANNEL, KEEPALIVE_USB_CONTROLLER, KEEPALIVE_USB_VALUE);
        vTaskDelay(KEEPALIVE_USB_INTERVAL / portTICK_PERIOD_MS);
    }
}

void send_program_change(byte channel, byte program) {
    byte bytes[2];
    bytes[0] = 0xC0 | channel;
    bytes[1] = program;
    queue_midi_message(bytes, 2);
}

void send_control_change(byte channel, byte control, byte value) {
    byte bytes[3];
    bytes[0] = 0xB0 | channel;
    bytes[1] = control;
    bytes[2] = value;
    queue_midi_message(bytes, 3);
}

void send_handshake_ack(void) {
    send_control_change(HANDSHAKE_ACK_CHANNEL, HANDSHAKE_ACK_CONTROLLER, HANDSHAKE_ACK_VALUE);
}

int min_6(int a, int b, int c, int d, int e, int f) {
    int m = a;
    if (b < m) m = b;
    if (c < m) m = c;
    if (d < m) m = d;
    if (e < m) m = e;
    if (f < m) m = f;
    return m;
}

int max_6(int a, int b, int c, int d, int e, int f) {
    int m = a;
    if (b > m) m = b;
    if (c > m) m = c;
    if (d > m) m = d;
    if (e > m) m = e;
    if (f > m) m = f;
    return m;
}
