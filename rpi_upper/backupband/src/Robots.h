#ifndef AUDIOPLAY_C
#define INS_INFO void
#define VOICE_INFO void
#endif

// ROBOT_INFO->Flags
#define ROBOTINFO_SUSPEDAL		0x80
#define ROBOTINFO_LEGPEDAL		0x40
#define ROBOTINFO_VOLBOOST		0x20
#define PICKATTACK_MASK			0x07

// ROBOT_INFO->Musician
#define MUSICIAN_DRUMS	0
#define MUSICIAN_BASS	1
#define MUSICIAN_GTR		2
#define MUSICIAN_PAD		3
#define MUSICIAN_SOLO	4
#define NUM_OF_MUSICIANS	5
#define NUM_OF_ROBOTS	4

#pragma pack(1)

// Info about one robot musician. Also human soloist
typedef struct {
	SOUNDDEV *				PlayDev;					// Device used for playback

	INS_INFO *				InstrumentList;		// Linked list of loaded DRUMKITs, Basses, Guitars, Pads, or Soloist's Instruments
	INS_INFO *				CurrentInstrument;	// Currently selected kit, bass..., solo
	INS_INFO *				PrevInstrument;
	unsigned char			NumOfInstruments;		// Count of INS_INFO in InstrumentList

	unsigned char			BankNums[2];			// Current MIDI Bank msb/lsb nums. 0x00 to 0x7F, bit 7 set for ignore
	unsigned char			MidiChan;				// MIDI chan for both input/output
	unsigned char			Volume;					// MIDI CC7
	unsigned char			Expression;				// MIDI CC11
	unsigned char			ChanPressure;			// MIDI Channel Pressure
	unsigned char			Flags;					// For sustain/legato pedals, volume boost

	unsigned char			Musician;				// Musician for this ROBOT_INFO (MUSICIAN_xxx)
	unsigned char			Lock;						// For preventing more than 1 thread simultaneously changing this robot's values
} ROBOT_INFO;
#pragma pack()

extern ROBOT_INFO			RobotInfo[NUM_OF_MUSICIANS];
