// ===========================================================================
// b3_controls.h
// includes other project header files
// ===========================================================================
#ifndef B3_CONTROLS_H
#define B3_CONTROLS_H

#include <PCF8574.h>
#include <Arduino.h>
#include "b3_common.h"

// Overdrive/Vibrato/Chorus PCF8574 I2C address map
const uint8_t OVC_PCF8574_ADDR = 0x20;

// Percussion PCF8574 I2C address map
const uint8_t PRC_PCF8574_ADDR = 0x21;

// I2C PCF8574 pins used by Overdrive/Vibrato/Chorus switches and LEDs control
const uint8_t OVERDRIVE_SWITCH =      0; // P0
const uint8_t VIBRATO_UPPER_SWITCH =  1;
const uint8_t VIBRATO_LOWER_SWITCH =  2;
const uint8_t VIBRATO_CHORUS_SWITCH = 3;
const uint8_t OVERDRIVE_LED =         4;
const uint8_t VIBRATO_UPPER_LED =     5;
const uint8_t VIBRATO_LOWER_LED =     6; // P6

// I2C PCF8574 pins used by Percussions switches and LEDs control
const uint8_t PERC_ON_OFF_SWITCH =    0; // P0
const uint8_t PERC_VOLUME_SWITCH =    1;
const uint8_t PERC_DELAY_SWITCH =     2;
const uint8_t PERC_HARM_SEL_SWITCH =  3;
const uint8_t PERC_ON_OFF_LED =       4;
const uint8_t PERC_VOLUME_LED =       5;
const uint8_t PERC_DELAY_LED =        6;
const uint8_t PERC_HARM_LED =         7; // P7

const uint8_t EXPR_PEDAL =  A8;
const uint8_t LESLIE =      A9;

const uint8_t CTRL_INIT = 127;

const uint8_t EXPR_PEDAL_CTRL = 7;  // expression pedal controller

// Overdrive MIDI CC Controller
const uint8_t OVERDRIVE_CTRL = 65;

// Overdrive On/Off
const uint8_t OVERDRIVE_ON =  127;
const uint8_t OVERDRIVE_OFF = 0;

// Vibrato Upper MIDI CC Controller
const uint8_t VIBRATO_UPPER_CTRL = 31;

// Vibrato Upper On/Off
const uint8_t VIBRATO_UPPER_ON =  127;
const uint8_t VIBRATO_UPPER_OFF = 0;

// Vibrato Lower MIDI CC Controller
const uint8_t VIBRATO_LOWER_CTRL = 30;

// Vibrato Lower On/Off
const uint8_t VIBRATO_LOWER_ON =  127;
const uint8_t VIBRATO_LOWER_OFF = 0;

// Vibrato-Chorus knob MIDI CC Controller
const uint8_t VIBRATO_CHORUS_CTRL = 92;

// Vibrato-Chorus CC values; delta between each value is 22
const uint8_t V1 = 10;
const uint8_t C1 = 32;
const uint8_t V2 = 54;
const uint8_t C2 = 76;
const uint8_t V3 = 98;
const uint8_t C3 = 120;

// Percussion MIDI CC Controllers
const uint8_t PERC_ENABLE_CTRL = 80;  // percussion on/off
const uint8_t PERC_VOLUME_CTRL = 81;  // percussion volume
const uint8_t PERC_DELAY_CTRL = 82;   // percussion delay
const uint8_t PERC_HARM_CTRL = 83;    // percussion harmonic

// Percussion On/Off
const uint8_t PERC_ON =  127;
const uint8_t PERC_OFF = 0;

// Percussion volume
const uint8_t SOFT =    1;
const uint8_t NORMAL =  0;
const uint8_t VOLUME_NORMAL =  0;
const uint8_t VOLUME_SOFT =  127;

// Percussion delay
const uint8_t FAST = 1;
const uint8_t SLOW = 0;
const uint8_t DELAY_FAST = 127;
const uint8_t DELAY_SLOW = 0;

// Percussion harmonic
const uint8_t THIRD =   1;
const uint8_t SECOND =  0;
const uint8_t HARMONIC_THIRD =   0;
const uint8_t HARMONIC_SECOND =  127;

// Leslie MIDI CC Controller
const uint8_t LESLIE_CTRL = 1;

// Leslie speed values
const uint8_t LESLIE_SLOW = 0; // Chorale
const uint8_t LESLIE_STOP = 64; // Stop
const uint8_t LESLIE_FAST = 127; // Tremolo

// I2C Overdrive/Vibrato/Chorus
extern PCF8574 ovc_pcf8574;

// I2C Percussion
extern PCF8574 prc_pcf8574;


// ---------------------------------------------------------------------------
// Remote reset command
// ---------------------------------------------------------------------------
// A short string the Pi side can send over the same serial link used for the
// sync byte, to force this board to reboot on demand (e.g. after a firmware
// hang, or as part of a "restart everything" maintenance command from the
// dashboard). This is a software reset of the Arduino Due (same as pressing the reset button on the board).
constexpr const char* REMOTE_RESET_CMD = "R";


// ---------------------------------------------------------------------------
// Remote shutdown command
// ---------------------------------------------------------------------------
// A short string the Pi side can send over the same serial link used for the
// sync byte, to force this board to perform last actions before the Pi shuts down
// (e.g. switch off all LEDs, send a MIDI message to the organ emulator to stop the sound, etc.). 
constexpr const char* REMOTE_SHUTDOWN_CMD = "S";


/*
  Uses the organ control panel LEDs to confirm we are shutting down.
  Ensures all LEDs are switched off on shutdown.
*/
void b3_shutdown(void);

/*
  Uses one of the organ control panel LEDs to confirm we are resetting the Arduino Due.
*/
void b3_reset(void);

/*
* This RTOS task reacts to Overdrive, Vibrato, Chorus and Percussion switches toggles.
*/
void overdrive_vibrato_chorus_percussion_task(void *pvParameters);

/*
* This RTOS task reacts to Raspberry PI commands.
*/
void rpi_command_task(void *pvParameters);

/*
* This RTOS task reacts to Leslie switch position changes.
*/
void leslie_task(void *pvParameters);

/*
* This RTOS task reacts to expression pedal moves.
*/
void expression_pedal_task(void *pvParameters);

/*
* Sets pins mode (input, output, pull-up...)
*/
void setup_panel_ctrl_pins(void);

/*
* When the organ is turned on, we want setBfree parameters to be set to initial
* hardware controls settings, therefore we have to send the corresponding MIDI
* messages to the organ emulator.
* Buttons LEDs shall be switched off.
* The LESLIE 3-position switch and expression pedal positions are read and sent.
*/
void set_controls_initial_state(void);

/*
* Toggles one or all LEDs of the control panel. All LEDs are toggled if the
* led_idx parameter is not provided.
*
* @param int nbToggles  - number of times we want the LEDs to toggle
* @param int led_idx    - index of LED to be toggled (example: OVERDRIVE_LED)
*/
void toggle_control_panel_leds(int nb_toggles, int led_idx = -1);

/*
* Sets Overdrive On/Off.
*
* @param bool on - Overdrive is set ON if true; OFF otherwise
*/
void set_overdrive(bool on);

/*
* Sets Vibrato Upper On/Off.
*
* @param bool on - Vibrato Upper is set ON if true; OFF otherwise
*/
void set_vibrato_upper(bool on);

/*
* Sets Vibrato Lower On/Off.
*
* @param bool on - Vibrato Lower is set ON if true; OFF otherwise
*/
void set_vibrato_lower(bool on);

void set_vibrato_chorus(u_int8_t vc);

/*
* Sets Percussion On/Off.
* WARNING from the "Hammond Organ Complete" book by Dave Limina page 12:
* "Percussion is only available on the upper-manual B bank of drawbars.
* When the percussion effect is enabled on the upper B preset of a B3,
* the 1-foot (8th) harmonic drawbar is automatically disabled."
* @param bool on - Percussion is set ON if true; OFF otherwise
*/
void set_percussion(bool on);

/*
* Sets Percussion Volume Soft/Normal.
*
* @param bool soft - Percussion volume is set SOFT if true; NORMAL otherwise
*/
void set_percussion_volume(bool soft);

/*
* Sets Percussion Delay Fast/Slow.
*
* @param bool fast - Delay is set FAST if true; SLOW otherwise
*/
void set_percussion_delay(bool fast);

/*
* Sets Percussion Harmonic Third/Second.
*
* @param bool third - Harmonic is set THIRD if true; SECOND otherwise
*/
void set_percussion_harmonic(bool third);

/*
* B3 control panel switch toggle detection with button LED control.
*
* Takes the PCF8574 input byte already read by the caller (one read8()
* I2C transaction per chip per scan, see overdrive_vibrato_chorus_percussion_task())
* instead of performing its own I2C read. This avoids both an extra I2C
* transaction per switch and a per-call copy of the PCF8574 object that
* the previous by-value signature incurred.
*
* @param expander_byte  - full input byte already read from the I2C
*                          expander (ovc_pcf8574 or prc_pcf8574) via read8()
* @param i2c_switch_pin - bit position of the switch within expander_byte
*                          (example: 0 for OVERDRIVE_SWITCH)
* @param array_offset   - offset into the internal state arrays so that
*                          OVC and PRC switches sharing the same bit
*                          position don't alias each other (0 for OVC,
*                          3 for PRC)
* @param set_b3_control - pointer to the function which performs the
*                          changes (control LED toggle and MIDI message sending)
*/
void on_control_change(byte expander_byte, uint8_t i2c_switch_pin, uint8_t array_offset, void (*set_b3_control)(bool));

/*
* The vibrato/chorus toggle switch is set on V[1-3] or C[1-3].
*
* @param expander_byte  - full input byte already read from ovc_pcf8574
*                          via read8() (see on_control_change() above)
* @param i2c_switch_pin - bit position of the switch within expander_byte
*/
void on_vibrato_chorus_change(byte expander_byte, uint8_t i2c_switch_pin, void (*set_vibrato_chorus)(uint8_t));

/*
* Leslie control change detection.
*/
void on_leslie_change(void);

/*
* Expression pedal change detection.
* Modifies the volume of upper, lower and pedals.
*/
void on_expression_pedal_change(void);

/*
* Given an expression pedal analog value, returns a pedal position value.
*
* @return byte - pedal position value
*/
byte get_expr_pedal_position(int anlgMeasure);

/*
* Given a Leslie position analog value, returns a STOP/SLOW/FAST value.
*
* @param anlgMeasure     - raw analog reading on the LESLIE pin
* @return byte - Leslie switch position value
*/
byte get_leslie_position(int anlgMeasure);


#endif // B3_CONTROLS_H
