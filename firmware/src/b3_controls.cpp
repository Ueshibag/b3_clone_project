#include "b3_controls.h"
#include "b3_drawbars.h"
#include "b3_analog.h"
#include <Arduino.h>
#include <Wire.h>
#include <FreeRTOS.h>
#include <task.h>
#include <string.h>

/*************************************************************************
Here you can find the handling of the control panel switches :
 - Overdrive, Vibrato Upper, Vibrato Lower and Vibrato-Chorus,
 - Perc. on/off, Perc. Volume, Perc. Delay and Perc. Harmonic,
 - Leslie speed control, Expression pedal

Detection of state/level changes on (the ON/OFF state of switches marked
 with * is signaled by a LED.):

 Vibrato-Chorus switches group :
 - overdrive *
 - vibrato upper *
 - vibrato lower *
 - vibrato-chorus toggle switch

 Leslie :
 - stop
 - slow
 - fast

 Percussion switches group :
 - percussion on/off *
 - percussion volume *
 - percussion delay *
 - percussion harmonic *

 Expression pedal
 ______________________________________________________________________________

 IMPORTANT NOTE read from setbfree default.pgm file !!!
 # Note that by default the program-number is in the range 1..128.
 # The first program (display-number: "1") is loaded by sending a
 # MIDI patch-change to activate program "0". This can be changed by setting
 # pgm.controller.offset=0 in the configuration.

 Therefore, default.cfg should contain the following:
 ## MIDI controller program number offset
 ## The value of this parameter should be equal to the number of the
 ## lowest program number on your MIDI controller. Some use 0 others 1.
 ##
 pgm.controller.offset=0
 ______________________________________________________________________________
*/

void b3_shutdown(void) {

    // First, switch off all LEDs
    ovc_pcf8574.write(OVERDRIVE_LED, OFF);
    ovc_pcf8574.write(VIBRATO_UPPER_LED, OFF);
    ovc_pcf8574.write(VIBRATO_LOWER_LED, OFF);
    prc_pcf8574.write(PERC_ON_OFF_LED, OFF);
    prc_pcf8574.write(PERC_VOLUME_LED, OFF);
    prc_pcf8574.write(PERC_DELAY_LED, OFF);
    prc_pcf8574.write(PERC_HARM_LED, OFF);

    // Keep this LED on to indicate that power is still applied to the organ
    ovc_pcf8574.write(OVERDRIVE_LED, ON);
}

void b3_reset(void) {

    // First, switch off all LEDs
    ovc_pcf8574.write(OVERDRIVE_LED, OFF);
    ovc_pcf8574.write(VIBRATO_UPPER_LED, OFF);
    ovc_pcf8574.write(VIBRATO_LOWER_LED, OFF);
    prc_pcf8574.write(PERC_ON_OFF_LED, OFF);
    prc_pcf8574.write(PERC_VOLUME_LED, OFF);
    prc_pcf8574.write(PERC_DELAY_LED, OFF);
    prc_pcf8574.write(PERC_HARM_LED, OFF);

    toggle_control_panel_leds(1, 0); // The Overdrive LED blinks
 
    // Send handshake ack to RPI before resetting
    send_handshake_ack();

    // Wait for a short duration to ensure the message is sent before reset
    vTaskDelay(pdMS_TO_TICKS(500));

    NVIC_SystemReset();
}


void overdrive_vibrato_chorus_percussion_task(void *pvParameters) {

    while (1) {

        // One I2C transaction per chip per scan (was up to 4 separate
        // read() transactions per chip below, one per switch). The
        // individual switch states are then decoded locally from these
        // two bytes with no further I2C traffic.
        byte ovc_byte = ovc_pcf8574.read8();
        byte prc_byte = prc_pcf8574.read8();

        // Overdrive / Vibrato / Chorus -- OVC switches use array offset 0
        on_control_change(ovc_byte, OVERDRIVE_SWITCH, 0, set_overdrive);
        on_control_change(ovc_byte, VIBRATO_UPPER_SWITCH, 0, set_vibrato_upper);
        on_control_change(ovc_byte, VIBRATO_LOWER_SWITCH, 0, set_vibrato_lower);
        on_vibrato_chorus_change(ovc_byte, VIBRATO_CHORUS_SWITCH, set_vibrato_chorus);

        // Percussion -- PRC switches use array offset 3 (see on_control_change())
        on_control_change(prc_byte, PERC_ON_OFF_SWITCH, 3, set_percussion);
        on_control_change(prc_byte, PERC_VOLUME_SWITCH, 3, set_percussion_volume);
        on_control_change(prc_byte, PERC_DELAY_SWITCH, 3, set_percussion_delay);
        on_control_change(prc_byte, PERC_HARM_SEL_SWITCH, 3, set_percussion_harmonic);

        vTaskDelay(100 / portTICK_PERIOD_MS);
    }
}

// rpi_command_task is the SOLE reader of the Serial RX stream. Both the
// shutdown command and the drawbars preset commands sent by the Raspberry
// PI arrive as short lines on the same Serial link, so a single task must
// own RX entirely: having two tasks independently call Serial.available()/
// read() on the same stream is a race condition -- one task can "steal"
// bytes that belong to a line the other task is assembling, leaving it
// stuck waiting for a newline that already went by.
//
// Lines are assembled character by character into a small static buffer
// rather than via Serial.readStringUntil(), which would block the calling
// task for up to Serial.setTimeout() (5000 ms) if a partial line without a
// trailing newline is ever received. This task never blocks on Serial I/O.
constexpr uint8_t RPI_CMD_BUFFER_SIZE = 32;

void rpi_command_task(void *pvParameters) {

    static char line_buf[RPI_CMD_BUFFER_SIZE];
    static uint8_t line_len = 0;

    while (1) {

        while (Serial.available() > 0) {

            char c = (char)Serial.read();

            if (c == NEW_LINE) {
                line_buf[line_len] = '\0';

                if (strcmp(line_buf, REMOTE_SHUTDOWN_CMD) == 0) {
                    b3_shutdown();
                } else  if (strcmp(line_buf, REMOTE_RESET_CMD) == 0) {
                    b3_reset();
                } else if (line_len > 0 && (line_buf[0] == 'U' || line_buf[0] == 'L')) {
                    send_user_requested_preset(String(line_buf));
                }
                // else: unrecognized/empty line -- silently ignored (resync
                // on next newline), matching the existing behaviour for
                // malformed input.
                line_len = 0;
            }
            else if (line_len < RPI_CMD_BUFFER_SIZE - 1) {
                line_buf[line_len++] = c;
            }
            else {
                // Line too long for the buffer (malformed/garbled input):
                // discard it instead of overflowing, and resync on the
                // next newline.
                line_len = 0;
            }
        }

        vTaskDelay(20 / portTICK_PERIOD_MS);
    }
}

void leslie_task(void *pvParameters) {

    while (1) {
        on_leslie_change();
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
}

void expression_pedal_task(void *pvParameters) {

    while (1) {
        on_expression_pedal_change();
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
}

void setup_panel_ctrl_pins(void) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif

    // Analog inputs
    pinMode(LESLIE, INPUT);
    pinMode(EXPR_PEDAL, INPUT);

    Wire.begin(); // Initialize I2C

    // Initialize the OVC PCF8574 and report status on Raspberry PI display
    if (ovc_pcf8574.begin(0x00)) {
        #ifdef DEBUG
            Serial.println("OVC PCF8574 initialized successfully.");
        #endif
        // TODO: Send PASS status to RPI
    } else {
        #ifdef DEBUG
            Serial.println("OVC PCF8574 initialization failed.");
        #endif
        // TODO: send FAIL status to RPI
        while (1);
    }

    // Initialize the PRC PCF8574 and report status on Raspberry PI display
    if (prc_pcf8574.begin(0x00)) {
        #ifdef DEBUG
            Serial.println("PRC PCF8574 initialized successfully.");
        #endif
        // TODO: Send PASS status to RPI
    } else {
        #ifdef DEBUG
            Serial.println("PRC PCF8574 initialization failed.");
        #endif
        // TODO: send FAIL status to RPI
        while (1);
    }

    ovc_pcf8574.write8(0x0F); // P0-P3 as inputs (1), P4-P7 as outputs (0)
    prc_pcf8574.write8(0x0F);

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void set_controls_initial_state(void) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif

    set_overdrive(OFF);
    set_vibrato_upper(OFF);
    set_vibrato_lower(OFF);
    set_vibrato_chorus(C3); // C3 is a commonly used setting on the B3 organ

    set_percussion(OFF);
    set_percussion_volume(NORMAL);
    set_percussion_delay(SLOW);
    set_percussion_harmonic(SECOND);

    on_leslie_change();
    on_expression_pedal_change();

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void on_control_change(byte expander_byte, uint8_t i2c_switch_pin, uint8_t array_offset, void (*set_b3_control)(bool)) {

    // We have 7 switches to manage
    constexpr int8_t ARRAY_SIZE = 7;

    static bool s_old[ARRAY_SIZE];
    static bool s_new[ARRAY_SIZE];
    static bool s_on[ARRAY_SIZE];

    static bool initialized = false;

    if (!initialized) {
        for (int i = 0; i < ARRAY_SIZE; ++i) {
            s_old[i] = LOW;
            s_new[i] = LOW;
            s_on[i] = false;
        }
        initialized = true;
    }

    uint8_t idx = i2c_switch_pin + array_offset;

    // Decode the switch's bit locally from the byte the caller already
    // read in one I2C transaction -- no I2C access happens here anymore.
    s_new[idx] = (expander_byte >> i2c_switch_pin) & 0x01;

    if (s_new[idx] != s_old[idx]) {
        if (s_new[idx] == LOW) {
            s_on[idx] = !s_on[idx];
            set_b3_control(s_on[idx]);
        }
        s_old[idx] = s_new[idx];
    }
}

void on_vibrato_chorus_change(byte expander_byte, uint8_t i2c_switch_pin, void (*set_vibrato_chorus)(uint8_t)) {

    static uint8_t s_old = 0;
    static uint8_t s_val = 0;

    static bool initialized = false;

    if (!initialized) {
        s_old = LOW;
        s_val  = C3;  // C3 is frequently used by Hammond organ players
        initialized = true;
    }

    uint8_t s_new = (expander_byte >> i2c_switch_pin) & 0x01;

    if (s_new != s_old) {
        if (s_new == LOW) {
            if (s_val < C3) {
                s_val += 22; // Increment by 22 to move to the next position in the V/C sequence
            } else {
                s_val = V1; // Reset to V1 after reaching C3
            }
            #ifdef DEBUG
                Serial.print("Vibrato-Chorus switch changed, new value: ");
                Serial.println(s_val);
            #endif
            set_vibrato_chorus(s_val);
        }
        s_old = s_new;
    }
}

void set_overdrive(bool on) {
    #ifdef DEBUG
        LOG_ENTER();
    #endif
    ovc_pcf8574.write(OVERDRIVE_LED, on);
    if (on) {
        send_control_change(UPPER_MIDI_CHNL, OVERDRIVE_CTRL, OVERDRIVE_ON);
        send_control_change(LOWER_MIDI_CHNL, OVERDRIVE_CTRL, OVERDRIVE_ON);
        send_control_change(PEDAL_MIDI_CHNL, OVERDRIVE_CTRL, OVERDRIVE_ON);
    } else {
        send_control_change(UPPER_MIDI_CHNL, OVERDRIVE_CTRL, OVERDRIVE_OFF);
        send_control_change(LOWER_MIDI_CHNL, OVERDRIVE_CTRL, OVERDRIVE_OFF);
        send_control_change(PEDAL_MIDI_CHNL, OVERDRIVE_CTRL, OVERDRIVE_OFF);
    }
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void set_vibrato_upper(bool on) {
    #ifdef DEBUG
        LOG_ENTER();
    #endif
    ovc_pcf8574.write(VIBRATO_UPPER_LED, on);
    on ? send_control_change(UPPER_MIDI_CHNL, VIBRATO_UPPER_CTRL, VIBRATO_UPPER_ON) : send_control_change(UPPER_MIDI_CHNL, VIBRATO_UPPER_CTRL, VIBRATO_UPPER_OFF);
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void set_vibrato_lower(bool on) {
    #ifdef DEBUG
        LOG_ENTER();
    #endif
    ovc_pcf8574.write(VIBRATO_LOWER_LED, on);
    on ? send_control_change(UPPER_MIDI_CHNL, VIBRATO_LOWER_CTRL, VIBRATO_LOWER_ON) : send_control_change(UPPER_MIDI_CHNL, VIBRATO_LOWER_CTRL, VIBRATO_LOWER_OFF);
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void set_vibrato_chorus(u_int8_t vc) {
    #ifdef DEBUG
        LOG_ENTER();
    #endif
    switch (vc) {
        case V1:
            send_control_change(UPPER_MIDI_CHNL, VIBRATO_CHORUS_CTRL, V1);
            break;
        case V2:
            send_control_change(UPPER_MIDI_CHNL, VIBRATO_CHORUS_CTRL, V2);
            break;
        case V3:
            send_control_change(UPPER_MIDI_CHNL, VIBRATO_CHORUS_CTRL, V3);
            break;
        case C1:
            send_control_change(UPPER_MIDI_CHNL, VIBRATO_CHORUS_CTRL, C1);
            break;
        case C2:
            send_control_change(UPPER_MIDI_CHNL, VIBRATO_CHORUS_CTRL, C2);
            break;
        case C3:
            send_control_change(UPPER_MIDI_CHNL, VIBRATO_CHORUS_CTRL, C3);
            break;
    }
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

bool percussion_on = false; // Global state of the percussion, updated by set_percussion()
uint8_t perc_volume = NORMAL; // Global state of the percussion volume

void set_percussion(bool on) {
    #ifdef DEBUG
        LOG_ENTER();
    #endif
    // The LED state does indicate user's action on the switch, but the actual
    // percussion state depends on the selected Upper bank.
    prc_pcf8574.write(PERC_ON_OFF_LED, on);
    percussion_on = on; // Update the global state of the percussion

    if (on && reg_up_b) {
        send_control_change(UPPER_MIDI_CHNL, PERC_ENABLE_CTRL, PERC_ON); // Enable percussion
    } else {
        send_control_change(UPPER_MIDI_CHNL, PERC_ENABLE_CTRL, PERC_OFF); // Disable percussion
    }
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void set_percussion_volume(bool soft) {
    #ifdef DEBUG
        LOG_ENTER();
    #endif
    prc_pcf8574.write(PERC_VOLUME_LED, soft);
    soft ? perc_volume = SOFT : perc_volume = NORMAL; // Update the global state of the percussion volume
    soft ? send_control_change(UPPER_MIDI_CHNL, PERC_VOLUME_CTRL, VOLUME_SOFT) : send_control_change(UPPER_MIDI_CHNL, PERC_VOLUME_CTRL, VOLUME_NORMAL);
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void set_percussion_delay(bool fast) {
    #ifdef DEBUG
        LOG_ENTER();
    #endif
    prc_pcf8574.write(PERC_DELAY_LED, fast);
    fast ? send_control_change(UPPER_MIDI_CHNL, PERC_DELAY_CTRL, DELAY_FAST) : send_control_change(UPPER_MIDI_CHNL, PERC_DELAY_CTRL , DELAY_SLOW);
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void set_percussion_harmonic(bool third) {
    #ifdef DEBUG
        LOG_ENTER();
    #endif
    prc_pcf8574.write(PERC_HARM_LED, third);
    third ? send_control_change(UPPER_MIDI_CHNL, PERC_HARM_CTRL, HARMONIC_THIRD) : send_control_change(UPPER_MIDI_CHNL, PERC_HARM_CTRL, HARMONIC_SECOND);
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void on_leslie_change() {
    #ifdef DEBUG
        LOG_ENTER();
    #endif
    static byte leslie_old = CTRL_INIT;
    static byte leslie_new = CTRL_INIT;

    int anlgMeasure = analog_read_safe(LESLIE);
    leslie_new = get_leslie_position(anlgMeasure);

    if (leslie_new != leslie_old) {
        send_control_change(UPPER_MIDI_CHNL, LESLIE_CTRL, leslie_new);
        send_control_change(LOWER_MIDI_CHNL, LESLIE_CTRL, leslie_new);
        send_control_change(PEDAL_MIDI_CHNL, LESLIE_CTRL, leslie_new);
        leslie_old = leslie_new;
    }
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

byte get_leslie_position(int anlgMeasure) {

    if (anlgMeasure >= 0 && anlgMeasure < 50)
        return LESLIE_SLOW;

    else if (anlgMeasure > 990 && anlgMeasure < 1030)
        return LESLIE_FAST;

    return LESLIE_STOP;
}

void on_expression_pedal_change() {
    #ifdef DEBUG
        LOG_ENTER();
    #endif

    // Expression pedal hysteresis: with 128 MIDI levels mapped onto a
    // 10-bit ADC range, each level is only ~8 ADC counts wide -- far too
    // narrow a band to widen individually like the drawbars/Leslie
    // hysteresis above (the dead zone would be wider than the band
    // itself). Instead, the dead zone is applied directly to the raw
    // reading: a new MIDI value is only computed and sent once the raw
    // reading has moved more than HYST_MARGIN counts away from the last
    // ACCEPTED raw reading. Small jitter around a settled pedal position
    // is therefore ignored, regardless of which MIDI level it happens to
    // straddle.
    const int HYST_MARGIN = 6;  // ADC counts (~3/4 of one MIDI level)

    static int anlg_ref = -1;  // last accepted raw reading, -1 = none yet
    static byte expr_pedal_old = 0;

    int anlgMeasure = analog_read_safe(EXPR_PEDAL);

    if (anlg_ref >= 0 && abs(anlgMeasure - anlg_ref) <= HYST_MARGIN) {
        #ifdef DEBUG
            LOG_EXIT();
        #endif
        return;  // within the dead band around the last accepted reading
    }

    anlg_ref = anlgMeasure;
    byte expr_pedal_new = get_expr_pedal_position(anlgMeasure);

    if (expr_pedal_new != expr_pedal_old) {

        // "setBfree -d" reads that controller #7 maps to swellpedal1 on Upper,
        // Lower and Pedal channels.
        send_control_change(UPPER_MIDI_CHNL, EXPR_PEDAL_CTRL, expr_pedal_new);

        expr_pedal_old = expr_pedal_new;
    }
    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

byte get_expr_pedal_position(int anlgMeasure) {

    byte position = anlgMeasure / 8;
    return position;
}

void toggle_control_panel_leds(int nb_toggles, int led_idx) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif 

    const int8_t NB_LEDS = 7;

    for (int tgl = 0; tgl < 2 * nb_toggles; tgl++) {

        if (led_idx == -1) {

            for (int led = 0; led < NB_LEDS; led++) { // toggle ALL LEDs
                switch (led)
                {
                case 0:
                    tgl % 2 ? ovc_pcf8574.write(OVERDRIVE_LED, OFF) : ovc_pcf8574.write(OVERDRIVE_LED, ON);
                    break;
                
                case 1:
                    tgl % 2 ? ovc_pcf8574.write(VIBRATO_UPPER_LED, OFF) : ovc_pcf8574.write(VIBRATO_UPPER_LED, ON);
                    break;
                
                case 2:
                    tgl % 2 ? ovc_pcf8574.write(VIBRATO_LOWER_LED, OFF) : ovc_pcf8574.write(VIBRATO_LOWER_LED, ON);
                    break;

                case 3:
                    tgl % 2 ? prc_pcf8574.write(PERC_ON_OFF_LED, OFF) : prc_pcf8574.write(PERC_ON_OFF_LED, ON);
                    break;
                
                case 4:
                    tgl % 2 ? prc_pcf8574.write(PERC_VOLUME_LED, OFF) : prc_pcf8574.write(PERC_VOLUME_LED, ON);
                    break;
                
                case 5:
                    tgl % 2 ? prc_pcf8574.write(PERC_DELAY_LED, OFF) : prc_pcf8574.write(PERC_DELAY_LED, ON);
                    break;

                case 6:
                    tgl % 2 ? prc_pcf8574.write(PERC_HARM_LED, OFF) : prc_pcf8574.write(PERC_HARM_LED, ON);
                    break;

                    default:
                    break;
                }
            }
        }
        else {
            switch (led_idx)
            {
            case 0:
                tgl % 2 ? ovc_pcf8574.write(OVERDRIVE_LED, OFF) : ovc_pcf8574.write(OVERDRIVE_LED, ON);
                break;
            
            case 1:
                tgl % 2 ? ovc_pcf8574.write(VIBRATO_UPPER_LED, OFF) : ovc_pcf8574.write(VIBRATO_UPPER_LED, ON);
                break;
            
            case 2:
                tgl % 2 ? ovc_pcf8574.write(VIBRATO_LOWER_LED, OFF) : ovc_pcf8574.write(VIBRATO_LOWER_LED, ON);
                break;

            case 3:
                tgl % 2 ? prc_pcf8574.write(PERC_ON_OFF_LED, OFF) : prc_pcf8574.write(PERC_ON_OFF_LED, ON);
                break;
            
            case 4:
                tgl % 2 ? prc_pcf8574.write(PERC_VOLUME_LED, OFF) : prc_pcf8574.write(PERC_VOLUME_LED, ON);
                break;
            
            case 5:
                tgl % 2 ? prc_pcf8574.write(PERC_DELAY_LED, OFF) : prc_pcf8574.write(PERC_DELAY_LED, ON);
                break;

            case 6:
                tgl % 2 ? prc_pcf8574.write(PERC_HARM_LED, OFF) : prc_pcf8574.write(PERC_HARM_LED, ON);
                break;

            default:
                break;
            }
        }

        delay(DELAY_100_MS * 5);
    }

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}
