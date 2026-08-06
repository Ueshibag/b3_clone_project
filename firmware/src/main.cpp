#include <Arduino.h>
#include <FreeRTOS.h>
#include <task.h>

// I2C includes
#include <PCF8574.h>
#include <Wire.h>

#include "b3_controls.h"
#include "b3_keyboards.h"
#include "b3_drawbars.h"

/*
Both Overdrive/Vibrato/Chorus and Percussion boards house toggle switches and
LEDs which are not directly connected to Arduino Due IOs, but are under control
of remote 8-bit I/O expanders for I2C-bus (PCF8574).
See https://www.nxp.com/docs/en/data-sheet/PCF8574_PCF8574A.pdf
*/

PCF8574 ovc_pcf8574(OVC_PCF8574_ADDR);
PCF8574 prc_pcf8574(PRC_PCF8574_ADDR);

void setup() {

    Serial.begin(115200);

    // Discard any in and out leftover data
    while (Serial.available())
    {
        Serial.read();
    }   
    Serial.flush();

    pinMode(LED_BUILTIN, OUTPUT);
    digitalWrite(LED_BUILTIN, LOW);

    setup_panel_ctrl_pins();

    setup_keyboards_ctrl_pins();
    init_keyboards();

    setup_drawbars_ctrl_pins();
    init_drawbars();

    set_arduino_unused_pins();

    // Wait for synchronization signal from Raspberry PI before starting the tasks and sending initial
    // states to avoid sending them before the RPI is ready to receive them
    #ifdef DEBUG
        Serial.println("Waiting for synchronization signal from Raspberry PI...");
    #endif

    while (!Serial.available()) {
        delay(DELAY_100_MS);
    }
    
    char id = Serial.read(); // Read the synchronization signal (expected to be "X")
    #ifdef DEBUG
        Serial.print("Sync byte received: 0x");
        Serial.println((uint8_t)id, HEX);
    #endif
    if (id == RPI_SYNC_CHAR) {

        toggle_control_panel_leds(1, OVERDRIVE_LED);
        toggle_registration_leds(2);

        // Unified MIDI output queue: must exist before any task that might call
        // queue_midi_message() (i.e. before xTaskCreate() below, and before
        // set_controls_initial_state()/send_drawbars_initial_position() which
        // also enqueue MIDI messages).
        init_midi_queue();

        set_controls_initial_state();
        send_drawbars_initial_position();

        // Tells runb3 (via aseqdump on the ALSA MIDI port bridged by
        // ttymidi) that every initial-state MIDI message above has been
        // queued and will be transmitted, in order, before this one --
        // see send_handshake_ack() in b3_common.h/.cpp for why this is
        // a MIDI message rather than a plain Serial byte.
        send_handshake_ack();

        // ==========================================  Create the RTOS tasks  ==============================================
        //
        //                      function                            name          stack   parameter   priority   task
        //
        // midi_sender_task is the SOLE consumer of the unified MIDI queue and the only
        // task allowed to call Serial.write() for MIDI data. It is given the highest
        // priority among application tasks so the queue never backs up: it does nothing
        // until a message is queued (blocks on xQueueReceive), so it does not starve the
        // other tasks in practice.
        xTaskCreate(midi_sender_task,                             "MidiOut",      192,    NULL,         3,      NULL);

        xTaskCreate(keyboards_scanning_task,                      "Keyboards",    128,    NULL,         4,      NULL);
        xTaskCreate(expression_pedal_task,                        "ExprPedal",    128,    NULL,         3,      NULL);
        xTaskCreate(drawbars_scanning_task,                       "Drawbars",     128,    NULL,         2,      NULL);
        xTaskCreate(overdrive_vibrato_chorus_percussion_task,     "CtrlPanel",    128,    NULL,         1,      NULL);
        xTaskCreate(leslie_task,                                  "Leslie",       128,    NULL,         1,      NULL);
        xTaskCreate(rpi_command_task,                             "RPI_Cmd",      128,    NULL,         0,      NULL);
        //xTaskCreate(keep_alive_task,                              "KeepAlive",    128,    NULL,         0,      NULL);
        //
        // =================================================================================================================
        vTaskStartScheduler();

        while (1);
    }
}


void loop() {
    // Empty loop function (FreeRTOS handles tasks)
}
