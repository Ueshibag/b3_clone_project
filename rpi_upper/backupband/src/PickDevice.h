#ifndef PICKDEVICE_H
#define PICKDEVICE_H

#include <stdint.h>

// ALSA for midi/audio
#include <alsa/asoundlib.h>

typedef void * (MIDIINSIPHON)(register void *, register unsigned char *);

// SOUNDDEV's DevFlags
#define DEVFLAG_QUIT				0x01	// Set when midi handler should quit
#define DEVFLAG_NODEVICE		0x04	// Set if input/output can be disabled
#define DEVFLAG_AUDIOTYPE		0x08	// Set if output/input can stream audio
#define DEVFLAG_MIDITYPE		0x10	// Set if output/input can stream MIDI
#define DEVFLAG_SOFTMIDI		0x20	// Set if MIDI input/output can be done via ALSA Seq API
#define DEVFLAG_JACK				0x40	// Set if audio input/output can be done via JACK
#define DEVFLAG_INPUTDEV		0x80	// Set if an input. Clear if an output

// SOUNDDEV->DevType
#define DEVTYPE_NONE		0		// User has disabled the device
#define DEVTYPE_AUDIO	1		// ALSA audio if DevHash non-zero, Jack if 0
#define DEVTYPE_RAWMIDI	2		// ALSA raw MIDI
#define DEVTYPE_SEQ		3		// ALSA Seq API. DevHash=0 if no specific host connect, non-0 if host

#pragma pack(1)
typedef struct {
	char							Card;				// ALSA card #, = -1 if device not open/inuse
	unsigned char				Dev, SubDev;	// ALSA Dev/SubDev numbers

} ALSA_PARAMS;

typedef struct _SOUNDDEV {
	union {
	void *						Handle;			// If 0, device is not open
	struct _SOUNDDEV *		Original;
	};
//	struct _SOUNDDEV *		Next;
	const char *				DevName;			// Caller supplied pseudo name for user prompt
	uint32_t						DevHash;			// Hash of ALSA card name -- not DevName
	ALSA_PARAMS					Alsa;
	unsigned char				DevFlags;
	unsigned char				DevType;	// Used for allowing enduser to choose device
	unsigned char				Lock;				// Used to prevent different threads from both simultaneously
														// accessing this device.
} SOUNDDEV;

#pragma pack()

#ifndef NO_SAMPLERATE_SUPPORT
unsigned char	setSampleRateCtl(register unsigned char);
unsigned char	setFrameSize(register unsigned char);
#endif
void				clearSoundDev(register SOUNDDEV *);
SOUNDDEV *		doPickSoundDevDlg(register SOUNDDEV *);
void				initPickDevVars(void);
#ifndef BB_NO_GUI
void				positionPickDevGui(void);
#endif
#if !defined(NO_SEQ_IN_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
int32_t			pickSeqDev(void *, GUIAPPHANDLE);
#endif
snd_seq_t * 	openAlsaSeq(register const char *);
void				closeAlsaSeq(void);
SOUNDDEV *		get_temp_sounddev(void);
void				makeAlsaCardName(register char *, register SOUNDDEV *);
snd_ctl_t *		openAlsaCtl(register int);

#endif
