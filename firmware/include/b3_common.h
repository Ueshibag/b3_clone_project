#ifndef B3_COMMON_H
#define B3_COMMON_H

#include <Arduino.h>
#include <FreeRTOS.h>
#include <queue.h>

constexpr uint8_t ON = 1;
constexpr uint8_t OFF = 0;

constexpr uint8_t UPPER_MIDI_CHNL = 0;
constexpr uint8_t LOWER_MIDI_CHNL = 1;
constexpr uint8_t PEDAL_MIDI_CHNL = 2;

// Frequently used time delays (in milliseconds) for LED toggling, etc.
constexpr uint8_t DELAY_10_MS = 10;
constexpr uint8_t DELAY_100_MS = 100;
constexpr uint8_t DELAY_200_MS = 200;
constexpr uint16_t DELAY_1S = 1000;

// keep-alive messages are sent on a channel/controller the organ never otherwise uses
// (channel 15, controller 103 -- inside the 102-119 "undefined" range reserved by the MIDI spec), 
constexpr uint8_t KEEPALIVE_USB_CHANNEL = 15;
constexpr uint8_t KEEPALIVE_USB_CONTROLLER = 103;
constexpr uint8_t KEEPALIVE_USB_VALUE = 127;
constexpr uint16_t KEEPALIVE_USB_INTERVAL = 10000;  // 10 seconds

void logEnter(const char* func);

void logExit(const char* func);

#ifdef DEBUG
    #define LOG_ENTER()   logEnter(__func__)
    #define LOG_EXIT()    logExit(__func__)
#else
    #define LOG_ENTER()   // Empty macro (no logging)
    #define LOG_EXIT()    // Empty macro (no logging)
#endif

// ---------------------------------------------------------------------------
// MIDI Program values read from setBfree default.pgm
// ---------------------------------------------------------------------------
const uint8_t PERCUSSION_OFF = 32;
const uint8_t PERCUSSION_ON = 33;
const uint8_t PERCUSSION_VOLUME_SOFT = 34;
const uint8_t PERCUSSION_VOLUME_NORMAL = 35;
const uint8_t PERCUSSION_DELAY_FAST = 36;
const uint8_t PERCUSSION_DELAY_SLOW = 37;
const uint8_t PERCUSSION_HARMONIC_2 = 38;
const uint8_t PERCUSSION_HARMONIC_3 = 39;

const uint8_t OVERDRIVE_OFF = 40;
const uint8_t OVERDRIVE_ON = 41;

const uint8_t V1 = 42;
const uint8_t C1 = 43;
const uint8_t V2 = 44;
const uint8_t C2 = 45;
const uint8_t V3 = 46;
const uint8_t C3 = 47;

const uint8_t VIBRATO_LOWER_ON = 48;
const uint8_t VIBRATO_LOWER_OFF = 49;
const uint8_t VIBRATO_UPPER_ON = 50;
const uint8_t VIBRATO_UPPER_OFF = 51;

const uint8_t LESLIE_STOP = 52; 
const uint8_t LESLIE_SLOW = 53;
const uint8_t LESLIE_FAST = 54;


// ---------------------------------------------------------------------------
// Unified MIDI output queue
//
// Every task that needs to send a MIDI message (control panel, drawbars,
// keyboards...) pushes it into this single queue instead of writing to
// Serial directly. A single low-level consumer task (midi_sender_task)
// is the only piece of code allowed to call Serial.write() for MIDI data.
// This guarantees that two MIDI messages produced by two different tasks
// can never be interleaved on the wire, even with FreeRTOS preemption.
// ---------------------------------------------------------------------------

// Max number of bytes in a single MIDI message we ever send.
// Program Change = 2 bytes, Control Change = 3 bytes, Note On/Off = 3 bytes.
constexpr uint8_t MIDI_MSG_MAX_LEN = 3;

// Queue depth: tune based on worst-case burst (e.g. all 7 panel switches
// toggled within the same scan, or a fast drawbars sweep). 64 messages
// of 4 bytes = 256 bytes of RAM, cheap on the DUE (96KB SRAM).
// Not to mention the keyboards scanning task, which can produce a lot of
// messages in a single scan if many keys are pressed/released at once.
constexpr UBaseType_t MIDI_QUEUE_LENGTH = 256;

struct MidiMessage {
    byte data[MIDI_MSG_MAX_LEN];
    uint8_t len;  // 2 (Program Change) or 3 (Control Change / Note On/Off)
};

// Handle of the unified MIDI output queue. NULL until init_midi_queue() runs.
extern QueueHandle_t midi_queue_g;

/*
* Creates the unified MIDI output queue. Must be called once from setup(),
* before any task that may call queue_midi_message() is started.
*/
void init_midi_queue(void);

/*
* Pushes a MIDI message (already formatted, including status byte) into the
* unified output queue. Safe to call concurrently from multiple FreeRTOS
* tasks: this is the only function (besides midi_sender_task) that
* interacts with the queue producer-side.
*
* Non-blocking: if the queue is full (consumer too slow, or USB stalled),
* the message is dropped rather than blocking the calling task, since a
* blocked control/keyboard scanning task is worse than a missed MIDI byte.
*
* @param data - pointer to the raw MIDI bytes (status, data1, [data2])
* @param len  - number of bytes pointed to by data (2 or 3)
* @return true if the message was queued, false if dropped (queue full or
*         not yet initialized)
*/
bool queue_midi_message(const byte* data, uint8_t len);

/*
* The ONLY RTOS task allowed to write MIDI bytes to Serial. Blocks on the
* unified queue and forwards every message to the USB link in the order
* it was produced, guaranteeing messages are never interleaved or split.
*/
void midi_sender_task(void *pvParameters);

// Sent by Raspberry PI to signal the Arduino it can send controls and drawbars initial states and values
constexpr const char RPI_SYNC_CHAR = 'X';

constexpr const char NEW_LINE = '\n';

void toggle_builtin_led(uint8_t nb_toggles, uint32_t duration);

/*
* Configuring unused Arduino Due pins as inputs with internal pull-up resistors
* helps avoid floating inputs on those pins.
*/
void set_arduino_unused_pins(void);

/*
* Linux distributions oftentimes activate autosuspend USB (power/control = auto in sysfs) :
* if a USB device is idle for a certain time, the kernel may put it into USB suspend to save power.
* This task prevents the Raspberry Pi USB connection from being suspended by sending a MIDI
* Active Sensing message every KEEPALIVE_INTERVAL milliseconds.
*/
void keep_alive_task(void *pvParameters);

/*
* Sends a MIDI Program Change message over the USB link.
* The MIDI channel is always 0.
*
* @param byte channel - MIDI channel the message is sent over
* @param byte program - MIDI program to be set. setBfree programs can set several parameters.
*/
void send_program_change(byte channel, byte program);

/*
* Sends a MIDI Control Change message over the USB link.
*
* @param byte channel - MIDI channel the message is sent over
* @param byte control - MIDI controller to be changed
* @param byte value   - new value to be sent to the controlelr
*/
void send_control_change(byte channel, byte control, byte value);

// ===========================================================================
// RPI sync handshake
//
// runb3 (on the Raspberry PI) sends the sync byte over the same serial
// link that ttymidi bridges to an ALSA MIDI port -- there is no separate
// "control" channel available, so the handshake reply has to travel as a
// MIDI message itself. send_handshake_ack() below sends a Control Change
// on a channel/controller the organ never otherwise uses (channel 15,
// controller 102 -- inside the 102-119 "undefined" range reserved by the
// MIDI spec), so runb3 can unambiguously recognize it via aseqdump on the
// ALSA port without it being confused for a real organ control.
//
// IMPORTANT: these three values are also hardcoded in runb3 (as
// HANDSHAKE_ACK_CHANNEL/CONTROLLER/VALUE). If you change them here, update
// runb3 to match, or the handshake will silently never be detected.
// ===========================================================================
constexpr uint8_t HANDSHAKE_ACK_CHANNEL = 15;
constexpr uint8_t HANDSHAKE_ACK_CONTROLLER = 102;
constexpr uint8_t HANDSHAKE_ACK_VALUE = 127;

/*
* Queues the RPI sync handshake acknowledgment (see above). Must be
* called only after every other initial-state MIDI message has already
* been queued (i.e. after set_controls_initial_state() and
* send_drawbars_initial_position()): since the unified MIDI queue is FIFO
* with a single consumer task, runb3 observing this message on the ALSA
* MIDI side is then a reliable signal that the entire initial dump has
* actually been transmitted, not just that the firmware reached this line
* of code.
*/
void send_handshake_ack(void);

int min_6(int a, int b, int c, int d, int e, int f);
int max_6(int a, int b, int c, int d, int e, int f);

// ---------------------------------------------------------------------------
// We want to keep track of the current state of the percussion, so that we
// can send the correct MIDI message when the user switches from Upper A to
// Upper B or vice versa.
// ---------------------------------------------------------------------------
extern bool percussion_on;

#endif // B3_COMMON_H
