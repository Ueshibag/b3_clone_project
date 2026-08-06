#include "b3_keyboards.h"
#include <Arduino.h>
#include <FreeRTOS.h>
#include <task.h>

/******************************************************************
              SetBfree Keyboards Control Firmware
                      Arduino Nano Every.
 ******************************************************************/

// snapshot value of all keyboards switches (KEYBOARDS_NB_PINS)
static unsigned long old_value_g[MATRIX_NB_COLS];
static byte note_on_sent_g[KEYBOARDS_NB_PINS / 8];
static byte note_off_sent_g[KEYBOARDS_NB_PINS / 8];


void setup_keyboards_ctrl_pins(void) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif
    
    const uint8_t t_pins[] = {T0, T1, T2, T3, T4, T5, T6, T7};
    for (int i = 0; i < 8; i++) {
        pinMode(t_pins[i], OUTPUT);
        digitalWrite(t_pins[i], LOW);
    }

    const uint8_t input_pins[] = {BRA, MKA, BRB, MKB};
    for (int i = 0; i < 4; i++) {
        pinMode(input_pins[i], INPUT);
    }

    const uint8_t mux_pins[] = {KB_MUX_A, KB_MUX_B, KB_MUX_C};
    for (int i = 0; i < 3; i++) {
        pinMode(mux_pins[i], OUTPUT);
        digitalWrite(mux_pins[i], LOW);
    }

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void init_keyboards(void) {

    #ifdef DEBUG
        LOG_ENTER();
    #endif
    
    // Initialize old values
    for (int column = 0; column < MATRIX_NB_COLS; column++) {
        old_value_g[column] = 0x00000000;
    }

    // Initialize note on/off sent flags
    for (uint16_t i = 0; i < KEYBOARDS_NB_PINS / 8; i++) {
        note_on_sent_g[i] = 0x00;
        note_off_sent_g[i] = 0x00;
    }

    #ifdef DEBUG
        LOG_EXIT();
    #endif
}

void keyboards_scanning_task(void *pvParameters) {

    while (1)
    {
        static unsigned int active_column = 0;

        select_keyboard_column(active_column);
        byte switches[4];
        read_all_switches(switches);
        look_for_changes(switches, active_column);

        if (++active_column >= MATRIX_NB_COLS)
            active_column = 0;

        vTaskDelay(1 / portTICK_PERIOD_MS);
    }
}

void select_keyboard_column(unsigned int column) {

    digitalWrite(T0, column == 0 ? HIGH : LOW);
    digitalWrite(T1, column == 1 ? HIGH : LOW);
    digitalWrite(T2, column == 2 ? HIGH : LOW);
    digitalWrite(T3, column == 3 ? HIGH : LOW);
    digitalWrite(T4, column == 4 ? HIGH : LOW);
    digitalWrite(T5, column == 5 ? HIGH : LOW);
    digitalWrite(T6, column == 6 ? HIGH : LOW);
    digitalWrite(T7, column == 7 ? HIGH : LOW);
}

void read_all_switches(byte* switches) {

    switches[0] = 0;
    switches[1] = 0;
    switches[2] = 0;
    switches[3] = 0;

    for (byte mux = 0; mux <= 7; mux++) {
        digitalWrite(KB_MUX_A, (mux & 1) == 0 ? LOW : HIGH);
        digitalWrite(KB_MUX_B, (mux & 2) == 0 ? LOW : HIGH);
        digitalWrite(KB_MUX_C, (mux & 4) == 0 ? LOW : HIGH);
        int bra = digitalRead(BRA);
        int mka = digitalRead(MKA);
        int brb = digitalRead(BRB);
        int mkb = digitalRead(MKB);

        if (mux <= 3) {
            switches[0] |= (mkb << (mux * 2));
            switches[0] |= (brb << ((mux * 2) + 1));
            switches[2] |= (mka << (mux * 2));
            switches[2] |= (bra << ((mux * 2) + 1));
        } else {
            switches[1] |= (mkb << ((mux - 4) * 2));
            switches[1] |= (brb << (((mux - 4) * 2) + 1));
            switches[3] |= (mka << ((mux - 4) * 2));
            switches[3] |= (bra << (((mux - 4) * 2) + 1));
        }
    }
}

void look_for_changes(byte* values, byte col) {

    unsigned long new_value = values[0] & 0xFF;
    new_value |= ((unsigned long)values[1]) << 8;
    new_value |= ((unsigned long)values[2]) << 16;
    new_value |= ((unsigned long)values[3]) << 24;
    unsigned long changed = new_value ^ old_value_g[col];

    if (changed) {
        old_value_g[col] = new_value;
        unsigned long mask = 0x01;
        for (byte row = 0; row < MATRIX_NB_ROWS; row++, mask <<= 1) {
            if (changed & mask) {
                bool closed = (new_value & mask) ? CLOSED : OPEN;
                notify_toggle(row, col, closed);
            }
        }
    }
}

void notify_toggle(byte row, byte col, bool closed) {

    int key = 8 * (row / 2) + col;
    byte chnl = (key >= 64 ? UPPER : LOWER);
    byte brk = (row & 1);
    int pitch = (key % 64) + 36;
    if (pitch > 96) pitch = 96;
    else if (pitch < 0) pitch = 0;
    byte key_mask = (1 << (key % 8));
    byte* note_on_sent = (byte*)&note_on_sent_g[key / 8];
    byte* note_off_sent = (byte*)&note_off_sent_g[key / 8];

    if (brk) {
        // Break switch: only used for debouncing
        if (closed) {
            *note_on_sent &= ~key_mask;
            *note_off_sent &= ~key_mask;
        }
        return;
    }

    if (closed) {
        if (!(*note_on_sent & key_mask)) {
            *note_on_sent |= key_mask;
            *note_off_sent &= ~key_mask;  // to make sure the next Note Off will be sent
            send_note(chnl, pitch, ON);
        }
    } else {
        if (!(*note_off_sent & key_mask)) {
            *note_off_sent |= key_mask;
            send_note(chnl, pitch, OFF);
            *note_on_sent &= ~key_mask;
        }
    }
}

void send_note(byte chnl, byte pitch, bool on) {
    byte bytes[3];
    bytes[0] = on ? (NOTE_ON | chnl) : (NOTE_OFF | chnl);
    bytes[1] = pitch;
    bytes[2] = on ? VELOCITY_MAX : VELOCITY_MIN;

    queue_midi_message(bytes, 3);
}


void send_keepalive(void) {
    byte bytes[3] = {0x80, 0x00, 0x00};  // Note Off for note 0, velocity 0 (dummy message)
    queue_midi_message(bytes, 3);
}
