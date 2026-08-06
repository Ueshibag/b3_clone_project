// ===========================================================================
// b3_drawbars.h
// includes other project header files
// ===========================================================================
#ifndef B3_DRAWBARS_H
#define B3_DRAWBARS_H

#include <Arduino.h>
#include "b3_common.h"

// a value out of the possible values range, used to initialize pos_old and pos_new arrays
// so that whatever the first drawbar position measurement is, we will send a CC message
const uint8_t DRAWBAR_POS_INIT = 255;

const uint8_t NB_DRAWBARS = 38;  // 4 x 9 + 2

// analog reading with average calculation
extern uint8_t analogPins[8];

const int DEBUG_LED = 13;

// Multiplexers controls (see Drawbars Control Board KiCad schematics)
const int DB_MUX_A = 44;  // D44
const int DB_MUX_B = 46;  // D46
const int DB_MUX_C = 47;  // D47

// Registrations LEDs
const uint8_t UP_A_LED = 48; // D48
const uint8_t UP_B_LED = 49; // D49
const uint8_t LO_A_LED = 50; // D50
const uint8_t LO_B_LED = 51; // D51

// used as MIDI channel value in Control Change messages
extern struct midiChannel mc;

// active registrations flags
extern bool reg_up_a;
extern bool reg_up_b;
extern bool reg_lo_a;
extern bool reg_lo_b;

// Sent by RPI to Arduino to change drawbars settings
extern struct rpiCommand rc;


/*
* This RTOS task reacts to drawbars actions.
*/
void drawbars_scanning_task(void *pvParameters);

/*
  Initializes pos_old and pos_new arrays.
*/
void init_drawbars(void);

/*
* Sets pins mode (input, output, pull-up...)
*/
void setup_drawbars_ctrl_pins(void);


/*
* On reception of the RPI_SYNC_STR character from the Raspberry PI
* /usr/bin/runb3 script, this function sends the 'A' drawbars set 
* positions to setBfree for both keyboards. Bass drawbars positions
* are sent as well.
* On completion of this function, the organ sounds should reflect the
* Upper A, Lower A and Bass drawbars positions.
*/
void send_drawbars_initial_position(void);


/*
* Drawbars positions have to be sent to setBfree on initialization as well as
* on registration change.
* On initialization: upper A, lower A and bass drawbars settings are sent.
* On registration change: only settings of drawbars matching the selected
* registration are sent.
*
* @param preset: preset sent by the RPI
*/
void send_drawbars_positions(String preset);


/*
  Stores a drawbar position (0..8). It will be compared to the
  previous position to check if the drawbar has been moved.

	anlgMeasure:    analog value measured on the drawbar
	idx:            index of the drawbar [0..37]
*/
void store_drawbar_position(int anlgMeasure, int idx);


/*
* Reads active drawbars positions and reacts to changes by sending MIDI Control Change
* messages to the corresponding MIDI controller.
* A drawbar is active if it is part of the selected preset (A or B).
*/
void send_active_moved_drawbars_settings();


/*
* Uses a demultiplexer to select a drawbar for position reading.
*
* @param mux: multiplex value in [0..7] range
*/
void select_drawbar(int mux);


/*
* Prepares drawbars MIDI Control Change data, then sends the message to setBfree.
* MIDI CC messages are sent if and only if the drawbar index matches the selected
* keyboard registration (excepted for bass).
*
* @param idx: index of the moving drawbar in the [0..37] range
*/
void on_drawbar_move(int idx);


/*
* The organ player can change registration settings any time.
* Upper [0..5] and Lower [0..5] are fixed presets declared as setBfree MIDI
* programs into $HOME/.config/setBfree/default.pgm. When these presets
* are selected, we send MIDI Program Change to setBfree.
* Upper [A, B] and Lower [A, B] are user defined presets; when they are
* selected, we send MIDI Control Change messages to setBfree.
*
* @param preset: preset requested by user (one of Upper [A,B, 0..5], Lower [A,B, 0..5])
*/
void send_user_requested_preset(String preset);


/*
  Moving a drawbar has an effect on the organ sound if:
  - the selected registration is a user preset (A or B)
  and
  - the drawbar index is in the range of the selected user preset.
  Bass (pedals) drawbars are always active.
*/
bool is_drawbar_index_in_user_registration_range(int idx);


/*
  Upper keyboard drawbars moves produce MIDI CC messages on channel 0.
  Lower keyboard drawbars moves produce MIDI CC messages on channel 1.
  Pedal board drawbars moves produce MIDI CC messages on channel 2.
	
	idx:  index of the moving drawbar
*/
byte get_midi_channel(int idx);


/*
  Calculates and returns a drawbar MIDI controller index.

	idx:  index of the drawbar [0-37]
*/
int get_midi_controller(int idx);


/*
* Toggles the A/B drawbars group selection LEDs indicators.
* @param toggles - number of toggles
*/
void toggle_registration_leds(int toggles);

#endif // B3_DRAWBARS_H
