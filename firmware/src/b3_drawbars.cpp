#include "b3_drawbars.h"
#include "b3_controls.h"
#include "b3_analog.h"
#include <Arduino.h>
#include <FreeRTOS.h>
#include <task.h>

/*************************************************************************
	SetBfree Harmonic Drawbars Control.

  From bass to treble pipes, drawbars names are the following:
  Controller indexes are decimal values

  Controller    Function
	  70          drawbar16
	  71          drawbar513
	  72          drawbar8
	  73          drawbar4
	  74          drawbar223
	  75          drawbar2
	  76          drawbar135
	  77          drawbar113
	  78          drawbar1

  Drawbar position decimal values of the MIDI Control Change:
  8 = 00    (loudest)
  7 = 01-15
  6 = 16-31
  5 = 32-47
  4 = 48-63
  3 = 64-79
  2 = 80-92
  1 = 96-110
  0 = 111-127   (off)

  Examples:
  B0 70 00  = [Control Change Channel 0] [drawbar16] [drawbar position 8]
  B0 70 111 = [Control Change Channel 0] [drawbar16] [drawbar position 0]
  B0 72 80  = [Control Change Channel 0] [drawbar8]  [drawbar position 2]

 *************************************************************************

  idx    anlgIdx    mux
  =============================
	0          0       0       UPKB REG1 RV1
	1          0       1
	2          0       2
	3          0       3
	4          0       4
	5          0       5
	6          0       6
	7          0       7
	8          1       X       UPKB REG1 RV9

    9          2       0       UPKB REG2 RV1
   10          2       1
   11          2       2
   12          2       3
   13          2       4
   14          2       5
   15          2       6
   16          2       7
   17          3       0       UPKB REG2 RV9
   18          3       1       PDKB      RV10
   19          3       2       PDKB      RV11

   20          4       0       LOKB REG1 RV1
   21          4       1
   22          4       2
   23          4       3
   24          4       4
   25          4       5
   26          4       6
   27          4       7
   28          5       X       LOKB REG1 RV9

   29          6       0       LOKB REG2 RV1
   30          6       1
   31          6       2
   32          6       3
   33          6       4
   34          6       5
   35          6       6
   36          6       7
   37          7       X       LOKB REG2 RV9
*/

// we have NB_DRAWBARS drawbars and every one has 9 possible positions, which can be coded on one byte
// we send a MIDI message on initialization, or when a drawbar position has changed
byte pos_old[NB_DRAWBARS];
byte pos_new[NB_DRAWBARS];

// Sent by RPI to Arduino to change drawbars settings
struct rpiCommand {
    char UPPER_0[3] = "U0";
    char UPPER_1[3] = "U1";
    char UPPER_2[3] = "U2";
    char UPPER_3[3] = "U3";
    char UPPER_4[3] = "U4";
    char UPPER_5[3] = "U5";
    char UPPER_A[3] = "UA";
    char UPPER_B[3] = "UB";
    char LOWER_0[3] = "L0";
    char LOWER_1[3] = "L1";
    char LOWER_2[3] = "L2";
    char LOWER_3[3] = "L3";
    char LOWER_4[3] = "L4";
    char LOWER_5[3] = "L5";
    char LOWER_A[3] = "LA";
    char LOWER_B[3] = "LB";
    char BASS[2] = "B";
    byte ETB = 23;  // ASCII End of Transmission Block
};
rpiCommand rc;

// Used as MIDI channel value in Control Change messages
struct midiChannel {
    byte UPPER_A = 0;
    byte UPPER_B = 0;
    byte LOWER_A = 1;
    byte LOWER_B = 1;
    byte BASS = 2;
};
midiChannel mc;

// active registrations flags
bool reg_up_a = true;
bool reg_up_b = false;
bool reg_lo_a = true;
bool reg_lo_b = false;

//                    0    1   2   3   4   5   6   7   8
byte dbar_pos[9] = { 127, 110, 92, 79, 63, 47, 31, 15, 0 };

uint8_t analogPins[8] = { A0, A1, A2, A3, A4, A5, A6, A7 };

// Defined further down; needed by send_drawbars_initial_position()
static void scan_drawbars(bool notify);

void init_drawbars(void) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif

    for (int i = 0; i < NB_DRAWBARS; i++) {
        pos_old[i] = DRAWBAR_POS_INIT;
        pos_new[i] = DRAWBAR_POS_INIT;
    }

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void setup_drawbars_ctrl_pins(void) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif

    analogReference(AR_DEFAULT);

    pinMode(DB_MUX_A, OUTPUT);
    pinMode(DB_MUX_B, OUTPUT);
    pinMode(DB_MUX_C, OUTPUT);

    // Selected registration indication LEDs
    pinMode(UP_A_LED, OUTPUT);
    pinMode(UP_B_LED, OUTPUT);
    pinMode(LO_A_LED, OUTPUT);
    pinMode(LO_B_LED, OUTPUT);

    pinMode(A0, INPUT);
    pinMode(A1, INPUT);
    pinMode(A2, INPUT);
    pinMode(A3, INPUT);
    pinMode(A4, INPUT);
    pinMode(A5, INPUT);
    pinMode(A6, INPUT);
    pinMode(A7, INPUT);

    // Initialize multiplexers
    digitalWrite(DB_MUX_A, LOW);
    digitalWrite(DB_MUX_B, LOW);
    digitalWrite(DB_MUX_C, LOW);

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void drawbars_scanning_task(void *pvParameters) {

    while (1)
    {
        send_active_moved_drawbars_settings();
        vTaskDelay(40 / portTICK_PERIOD_MS);
    }
}

void send_drawbars_initial_position(void) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif

    // Measure every drawbar first: pos_new[] is still DRAWBAR_POS_INIT (255)
    // at this point, which is not a valid index into dbar_pos[].
    scan_drawbars(false);

    send_drawbars_positions(rc.UPPER_A);
    send_drawbars_positions(rc.LOWER_A);
    send_drawbars_positions(rc.BASS);

    // Switch ON the A registration LEDs for both keyboards
    digitalWrite(UP_A_LED, HIGH);
    digitalWrite(LO_A_LED, HIGH);

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void send_user_requested_preset(String preset) {

    // Since Percussion is only available on the upper-manual B bank of drawbars,
    // we switch it OFF by default when changing preset, and only switch it ON again if the
    // user has requested it and the preset is UPPER_B.
    if (preset.charAt(0) == 'U') {
        send_control_change(UPPER_MIDI_CHNL, PERC_ENABLE_CTRL, PERC_OFF);
    }
    
    if (preset == rc.UPPER_A) {

        digitalWrite(UP_A_LED, HIGH);
        reg_up_a = true;
        reg_up_b = false;
        
        send_drawbars_positions(preset);
    }

    else if (preset == rc.UPPER_B) {

        digitalWrite(UP_B_LED, HIGH);
        reg_up_a = false;
        reg_up_b = true;

        // Set percussion ON if the corresponding toggle switch is ON
        if (percussion_on) {
            send_control_change(UPPER_MIDI_CHNL, PERC_ENABLE_CTRL, PERC_ON);
        } else {
            send_control_change(UPPER_MIDI_CHNL, PERC_ENABLE_CTRL, PERC_OFF);
        }
        send_drawbars_positions(preset);
    }

    else if (preset == rc.LOWER_A) {

        digitalWrite(LO_A_LED, HIGH);
        reg_lo_a = true;
        reg_lo_b = false;
        send_drawbars_positions(preset);
    }

    else if (preset == rc.LOWER_B) {
      
        digitalWrite(LO_B_LED, HIGH);
        reg_lo_a = false;
        reg_lo_b = true;
        send_drawbars_positions(preset);
    }

    else if (preset == rc.UPPER_0) {
        
        reg_up_a = false;
        reg_up_b = false;
        send_program_change(0, 7);
    }

    else if (preset == rc.UPPER_1) {
        
        reg_up_a = false;
        reg_up_b = false;
        send_program_change(0, 8);
    }

    else if (preset == rc.UPPER_2) {
        
        reg_up_a = false;
        reg_up_b = false;
        send_program_change(0, 9);
    }

    else if (preset == rc.UPPER_3) {
        
        reg_up_a = false;
        reg_up_b = false;
        send_program_change(0, 10);
    }

    else if (preset == rc.UPPER_4) {
        
        reg_up_a = false;
        reg_up_b = false;
        send_program_change(0, 11);
    }

    else if (preset == rc.UPPER_5) {
        
        reg_up_a = false;
        reg_up_b = false;
        send_program_change(0, 12);
    }

    else if (preset == rc.LOWER_0) {
        
        reg_lo_a = false;
        reg_lo_b = false;
        send_program_change(0, 1);
    }

    else if (preset == rc.LOWER_1) {
        
        reg_lo_a = false;
        reg_lo_b = false;
        send_program_change(0, 2);
    }

    else if (preset == rc.LOWER_2) {
        
        reg_lo_a = false;
        reg_lo_b = false;
        send_program_change(0, 3);
    }

    else if (preset == rc.LOWER_3) {
        
        reg_lo_a = false;
        reg_lo_b = false;
        send_program_change(0, 4);
    }

    else if (preset == rc.LOWER_4) {
        
        reg_lo_a = false;
        reg_lo_b = false;
        send_program_change(0, 5);
    }

    else if (preset == rc.LOWER_5) {
        
        reg_lo_a = false;
        reg_lo_b = false;
        send_program_change(0, 6);
    }
}


void select_drawbar(int mux) {

    digitalWrite(DB_MUX_A, mux & 0x01 ? HIGH : LOW);
    digitalWrite(DB_MUX_B, mux & 0x02 ? HIGH : LOW);
    digitalWrite(DB_MUX_C, mux & 0x04 ? HIGH : LOW);
}


void send_drawbars_positions(String preset) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif

    if (preset == rc.UPPER_A) {
        for (int idx = 0; idx <= 8; idx++) {
            on_drawbar_move(idx);
        }
    }

    else if (preset == rc.UPPER_B) {
        for (int idx = 9; idx <= 17; idx++) {
            on_drawbar_move(idx);
        }
    }

    else if (preset == rc.BASS) {
        for (int idx = 18; idx <= 19; idx++) {
            on_drawbar_move(idx);
        }
    }
    
    else if (preset == rc.LOWER_A) {
        for (int idx = 20; idx <= 28; idx++) {
            on_drawbar_move(idx);
        }
    }

    else if (preset == rc.LOWER_B) {
        for (int idx = 29; idx <= 37; idx++) {
            on_drawbar_move(idx);
        }
    }

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}


// Number of readings per analog pin. A0, A2, A3, A4, A6 go through a CD4051B
// multiplexer; A1, A5, A7 are the 9th drawbar of a board (read directly).
//   board 1: A0 (8 mux) + A1        -> idx  0..8   Upper A
//   board 2: A2 (8 mux) + A3 (3 mux)-> idx  9..19  Upper B + 2 pedal drawbars
//   board 3: A4 (8 mux) + A5        -> idx 20..28  Lower A
//   board 4: A6 (8 mux) + A7        -> idx 29..37  Lower B
static const uint8_t DRAWBARS_PER_ANALOG_PIN[8] = { 8, 1, 8, 3, 8, 1, 8, 1 };

// Reads one drawbar, stores its position and, if notify is true, reacts to a change.
static void scan_one_drawbar(int idx, uint8_t analog_pin, bool notify) {

    int anlgMeasure = analog_read_safe(analog_pin);  // includes the dummy read
    store_drawbar_position(anlgMeasure, idx);

    if (notify && pos_new[idx] != pos_old[idx])
        on_drawbar_move(idx);
}

// Scans all NB_DRAWBARS drawbars.
// notify = false: only fills pos_new[] (used before the initial positions are sent)
// notify = true : also sends MIDI for every drawbar that moved
static void scan_drawbars(bool notify) {

    int idx = 0;

    for (int p = 0; p < 8; p++) {

        const uint8_t count = DRAWBARS_PER_ANALOG_PIN[p];

        if (count == 1) {
            scan_one_drawbar(idx++, analogPins[p], notify);
        } else {
            for (int mux = 0; mux < count; mux++) {
                select_drawbar(mux);
                delayMicroseconds(1000);  // mux + pot settling time
                scan_one_drawbar(idx++, analogPins[p], notify);
            }
        }
    }
}

void send_active_moved_drawbars_settings() {

    scan_drawbars(true);
}


// Nominal band boundaries (no hysteresis), used to (re)classify a reading
// when it has genuinely left the widened current band -- see
// store_drawbar_position() below. Kept as plain arrays (not a switch/if
// chain) so the same table can be reused to compute the widened bounds.
const int DRAWBAR_BAND_LOWER[9] = {   0,  64, 192, 320, 448, 576, 704, 832, 960 };
const int DRAWBAR_BAND_UPPER[9] = {  63, 191, 319, 447, 575, 703, 831, 959, 1023 };

// Hysteresis margin, in raw ADC counts (10-bit ADC, 0-1023), added on both
// sides of the current band before a reading is considered to have left
// it. NOTE: tuned generously because the mux settling time was reduced
// from delay(10) to delayMicroseconds(1000) -- a shorter settling window
// leaves less margin for the analog signal (mux + pot wiring) to stabilize,
// so more measurement noise is expected right at a band edge. Verify empirically (e.g. log raw analogRead() values at rest on a
// few drawbars in DEBUG) and reduce this if it turns out unnecessarily
// large for your hardware.
const int DRAWBAR_HYST_MARGIN = 16;

byte classify_drawbar_band(int anlgMeasure) {

    if (anlgMeasure >= 0 && anlgMeasure <= 63)
        return 0;
    else if (anlgMeasure <= 191)
        return 1;
    else if (anlgMeasure <= 319)
        return 2;
    else if (anlgMeasure <= 447)
        return 3;
    else if (anlgMeasure <= 575)
        return 4;
    else if (anlgMeasure <= 703)
        return 5;
    else if (anlgMeasure <= 831)
        return 6;
    else if (anlgMeasure <= 959)
        return 7;
    else
        return 8;
}

void store_drawbar_position(int anlgMeasure, int idx) {

    byte current = pos_old[idx];

    // No reference position yet (first scan after boot): classify
    // directly, hysteresis needs a "current band" to widen.
    if (current == DRAWBAR_POS_INIT || current > 8) {
        pos_new[idx] = classify_drawbar_band(anlgMeasure);
        return;
    }

    // Stay in the current band as long as the reading remains inside it
    // widened by DRAWBAR_HYST_MARGIN on both sides. This dead zone around
    // every boundary absorbs measurement noise without affecting the
    // resolution of the 9 positions themselves (only the transition
    // points are widened, not the bands).
    int lower = DRAWBAR_BAND_LOWER[current] - DRAWBAR_HYST_MARGIN;
    int upper = DRAWBAR_BAND_UPPER[current] + DRAWBAR_HYST_MARGIN;

    if (anlgMeasure >= lower && anlgMeasure <= upper) {
        pos_new[idx] = current;
    } else {
        // Genuinely left the widened current band: reclassify from the
        // nominal (non-widened) thresholds. Also correctly handles a fast
        // drawbar move that skips several bands in one scan.
        pos_new[idx] = classify_drawbar_band(anlgMeasure);
    }
}


void on_drawbar_move(int idx) {

    // Safety net: never index dbar_pos[] with a position that was not measured
    if (pos_new[idx] > 8)
        return;

    #ifdef DEBUG
        Serial.print("Drawbar index ");
        Serial.print(idx);
        Serial.print(" moved, new position: ");
        Serial.println(pos_new[idx]);
    #endif

    if (is_drawbar_index_in_user_registration_range(idx)) {

        byte midiChnl = get_midi_channel(idx);
        int midiCtrl = get_midi_controller(idx);
        send_control_change(midiChnl, midiCtrl, dbar_pos[pos_new[idx]]);
    }

    pos_old[idx] = pos_new[idx];
}


bool is_drawbar_index_in_user_registration_range(int idx) {

    return  (idx >= 0 && idx <= 8 && reg_up_a) ||
            (idx >= 9 && idx <= 17 && reg_up_b) ||
            (idx == 18 || idx == 19) ||
            (idx >= 20 && idx <= 28 && reg_lo_a) ||
            (idx >= 29 && idx <= 37 && reg_lo_b);
}


byte get_midi_channel(int idx) {

    if (idx >= 0 && idx <= 8)
        return mc.UPPER_A;

    else if (idx >= 9 && idx <= 17)
        return mc.UPPER_B;

    else if (idx == 18 || idx == 19)
        return mc.BASS;

    else if (idx >= 20 && idx <= 28)
        return mc.LOWER_A;

    else
        return mc.LOWER_B;
}


int get_midi_controller(int idx) {

    if (idx >= 0 && idx <= 17)
        return 70 + (idx % 9);

    else if (idx == 18)
        return 70;

    else if (idx == 19)
        return 72;

    else
        return 70 + ((idx - 20) % 9);
}


void toggle_registration_leds(int toggles)
{
    for (int t=0; t<toggles; t++) {

        digitalWrite(UP_A_LED, HIGH);
        digitalWrite(UP_B_LED, HIGH);
        digitalWrite(LO_A_LED, HIGH);
        digitalWrite(LO_B_LED, HIGH);

        delay(DELAY_100_MS * 2);

        digitalWrite(UP_A_LED, LOW);
        digitalWrite(UP_B_LED, LOW);
        digitalWrite(LO_A_LED, LOW);
        digitalWrite(LO_B_LED, LOW);

        delay(DELAY_100_MS * 2);
    }
}
