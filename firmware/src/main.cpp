#include <Arduino.h>
#include <FreeRTOS.h>
#include <task.h>

// I2C includes
#include <PCF8574.h>
#include <Wire.h>

#include "b3_controls.h"
#include "b3_keyboards.h"
#include "b3_drawbars.h"
#include "b3_analog.h"


/*
 * ===========================================================================
 *  RASPBERRY PI <-> ARDUINO DUE : BOOT, HANDSHAKE AND COMMAND FLOW
 * ===========================================================================
 *
 *  Link      : USB serial, 115200 baud (Pi side: /dev/b3_motherboard)
 *  Due -> Pi : MIDI messages, bridged to an ALSA MIDI port by ttymidi
 *  Pi -> Due : raw sync byte, then newline-terminated text commands
 *
 *  Raspberry Pi                            Arduino Due
 *  (runb3.sh, b3_up_controller.py)         (this firmware)
 *  ------------------------------          ---------------------------
 *
 *  1) BOOT AND HANDSHAKE
 *
 *                                          power-up or reset
 *                                          setup():
 *                                          - Serial.begin(), discard any
 *                                            leftover RX data
 *                                          - init panel, keyboards, drawbars
 *                                          - poll RX, blinking the built-in
 *                                            LED, until the sync byte arrives
 *
 *  sync byte 'X' (no newline) ------->     byte == RPI_SYNC_CHAR ?
 *  (sent by wait_for_handshake_ack()         no : byte discarded, keep waiting
 *   in b3_lib.sh, called by runb3.sh)
 *                                            yes: init_midi_queue()
 *                                                 queue the initial states
 *                                                 (controls, then drawbars)
 *                                                 queue handshake ACK (last)
 *                                                 create the RTOS tasks
 *                                                 vTaskStartScheduler()
 *
 *                                          midi_sender_task then transmits the
 *                                          queue content, in order:
 *
 *  <---------------------------------      initial-state MIDI messages
 *  <---------------------------------      ACK = CC, channel 15,
 *                                                controller 102, value 127
 *
 *  runb3 waits for the ACK on the ALSA port
 *  (5 s timeout, otherwise it aborts), then
 *  ramps the master volume up.
 *
 *  2) NORMAL OPERATION
 *
 *  <---------------------------------      MIDI messages: notes, CC (drawbars,
 *                                          Leslie, expression pedal, overdrive,
 *                                          vibrato/chorus, percussion) and
 *                                          program changes, all queued and sent
 *                                          by midi_sender_task, the only task
 *                                          that writes to Serial.
 *
 *  "U..."/"L..." + '\n' ---------->        rpi_command_task (sole RX reader,
 *  (drawbar preset request, e.g. "UA")     polls every 20 ms) assembles a line
 *                                          then send_user_requested_preset()
 *
 *  3) SHUTDOWN
 *
 *  "S" + '\n' -------------------->        b3_shutdown():
 *                                          all LEDs off, except Overdrive LED
 *                                          (power is still applied)
 *  No ACK. The Pi then halts itself
 *  (sudo shutdown -h now).
 *
 *  4) SOFT RESET
 *
 *  "R" + '\n' -------------------->        b3_reset():
 *  clear the ACK flag, wait up to 5 s      - all LEDs off
 *                                          - Overdrive LED blinks twice
 *                                            (blocking, about 1 s)
 *                                          - queue the handshake ACK
 *
 *  <---------------------------------      ACK = CC, channel 15,
 *                                                controller 102, value 127
 *
 *  ACK received                            - vTaskDelay(500 ms): lets
 *                                            midi_sender_task send the ACK
 *                                          - NVIC_SystemReset()
 *
 *  sleep 1 s (the Due reboots)             setup() runs again (see 1)
 *
 *  sync byte 'X'  ------------------->     back to step 1). It must arrive
 *                                          after the RX flush at the start
 *                                          of setup(): hence the 1 s sleep.
 *
 *  GUI: reset_bank_selection()             The ACK of this new boot is
 *                                          received, but nobody waits for it.
 *
 *  PROTOCOL CONSTANTS (must match on both sides)
 *
 *  Sync byte        'X'     RPI_SYNC_CHAR here / SYNC_BYTE on the Pi
 *  Reset command    "R"     REMOTE_RESET_CMD / RESET_CMD
 *  Shutdown command "S"     REMOTE_SHUTDOWN_CMD / SHUTDOWN_CMD
 *  Preset commands  "U..." or "L..." (first character 'U' or 'L')
 *  Line format      terminated by NEW_LINE ('\n'), at most
 *                   RPI_CMD_BUFFER_SIZE - 1 = 31 characters
 *  Handshake ACK    MIDI CC, channel 15 (0-based), controller 102,
 *                   value 127 (HANDSHAKE_ACK_* in b3_common.h and
 *                   in runb3.sh / b3_up_controller.py)
 * ===========================================================================
 */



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

    // Wait for the synchronization byte from the Raspberry PI before starting
    // the tasks and sending the initial states, to avoid sending them before
    // the RPI is ready to receive them. Any other byte is discarded and the
    // wait goes on: a stray byte must not leave the firmware idle forever.
    // The built-in LED blinks slowly while waiting, so that the "waiting for
    // sync" state is visible on the board.
    #ifdef DEBUG
        Serial.println("Waiting for synchronization signal from Raspberry PI...");
    #endif

    bool synced = false;
    bool led_on = false;

    while (!synced) {

        if (Serial.available() > 0) {

            char id = Serial.read(); // The synchronization byte is expected to be "X"

            #ifdef DEBUG
                Serial.print("Byte received while waiting for sync: 0x");
                Serial.println((uint8_t)id, HEX);
            #endif

            synced = (id == RPI_SYNC_CHAR);
        }
        else {
            led_on = !led_on;
            ovc_pcf8574.write(OVERDRIVE_LED, led_on ? ON : OFF);
            delay(DELAY_100_MS * 5);   // 500 ms
        }
    }

    ovc_pcf8574.write(OVERDRIVE_LED, OFF);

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
    //
    // =================================================================================================================
    analog_lock_enabled = true;   // from now on, ADC reads are serialized between tasks
    vTaskStartScheduler();

    while (1);
}


void loop() {
    // Empty loop function (FreeRTOS handles tasks)
}
