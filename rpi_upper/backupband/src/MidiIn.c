// Backup Band for Linux
// Copyright 2013 Jeff Glatt

// Backup Band is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Backup Band is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Backup Band. If not, see <http://www.gnu.org/licenses/>.

#include <sys/eventfd.h>
#include <sys/epoll.h>
#include "Main.h"
#include "Robots.h"
#include "MidiIn.h"
#include "MidiOut.h"
#include "AccompSeq.h"
#include "StyleData.h"
#include "AudioPlay.h"
#include "Prefs.h"
#include "FileLoad.h"
#include "Setup.h"
#include "SongSheet.h"

#pragma pack (1)

#define MIDIKEY_HISTORY	8

typedef struct {
	SOUNDDEV					Info;
	void *					MidiInSigHandle;
	MIDIINSIPHON *			SiphonFunc;
	pthread_t				MidiInThread;
	int						MidiEventHandle, MidiEventQueue;
	// To smooth the attack of rolls
	unsigned char			PlayingKeys[MIDIKEY_HISTORY];
	uint32_t					PlayingTimes[MIDIKEY_HISTORY];
//	uint16_t					ChansInUseForRobots;
	// The following must be in this order
	unsigned char			RunningStatus;
	unsigned char			Data1;
	union {
	unsigned char			InputBuffer[32];
	struct epoll_event 	Event;
	};
} SOUNDDEVMIDIIN;

// ===================== Actions
// For actions whose value is 0 or 1 (or which step through a range
// 1 unit at a time).
#define ACTION_PEDAL				3		// When pressed, sets param to highest value or "on". When released, sets param to lowest value or "off".
#define ACTION_ONOFFSWITCH		1		// Toggles param between "off" (lowest) and "on" (highest) value, or swaps between most recent 2 values.
#define ACTION_DECBUTTON		0		// When pressed, turns param off, or decrements param by 1 unit.
#define ACTION_INCBUTTON		2		// When pressed, turns param on, or increments param by 1 unit.

#define ACTION_1					0x04	// ACTION_1/2/3 are OR'd with the above 4 values, to yield a wider range of possible values, for
#define ACTION_2					0x08	// example, a category can have many pedal actions such as ACTION_PEDAL, ACTION_PEDAL|ACTION_1,
#define ACTION_3					0x10	// ACTION_PEDAL|ACTION_2 ... to ACTION_PEDAL|ACTION_1|ACTION_2|ACTION_3.
#define ACTION_RANGELIMIT		0x20	// Sets param to the value within a High and Low range. OR'ed only for Pgm Change and Channel Press assigns
#define ACTION_SCALE				0x80	// Sets param to the value 0-based and/or scaled. OR'ed only with ACTION_FADER

// For actions whose value range is > 2. Action value must be set ACTION_FADER or greater
#define ACTION_FADER				0x40

// ACTIONCAT Properties
#define ACTIONPROP_THREADID	0x20
#define ACTIONPROP_COMMON		0x40
#define ACTIONPROP_SCALE_0		0x80
#define ACTIONPROP_ID_MASK		0x1F

typedef uint32_t (ACTION_FUNC)(register unsigned char, register unsigned char, register unsigned char);

// Info about one category of assignable actions
typedef struct {
	ACTION_FUNC *	Func;
#ifndef BB_NO_GUI
	const char *	HelpStrs;
#endif
	const char *	Desc;
	unsigned char	Properties;
	unsigned char	RobotNum;
} ACTIONCAT;

typedef struct {
	unsigned char		Status;	// MIDI status. 0xF0 for realtime/common
	union {
	unsigned char		Id;		// CC# for controller, Note#, RealTime status for "off" state, Pgm change/pressure Low range limit
	unsigned char		Low;
	};
	unsigned char		High;		// RealTime status for "on" state, Pgm change/pressure High range limit, note command value for fader
} MIDIACTION;

typedef struct {
	unsigned char		Qualifiers;
	union {
	unsigned short		Key;
	unsigned short		ButtonNum;
	};
} PCACTION;

// An instance of an assignment
typedef struct {
	unsigned char		CatIndex;
	unsigned char		Action;		// Bitmask of ACTION_ values
	unsigned char		LastValue;
	union {
	MIDIACTION			Midi;			// MIDI
	PCACTION				Pc;			// PC key/mouse
	};
} ACTIONINSTANCE;

#pragma pack ()



#ifndef BB_NO_GUI
static char					DescBuf[120];
#endif

#ifndef NO_MIDI_IN_SUPPORT

// SOUNDDEV struct MIDI (Controller) In
#ifndef NO_SEQ_IN_SUPPORT
#define MIDIIN_DEVFLAGS (DEVFLAG_INPUTDEV|DEVFLAG_MIDITYPE|DEVFLAG_SOFTMIDI|DEVFLAG_NODEVICE)
#else
#define MIDIIN_DEVFLAGS (DEVFLAG_INPUTDEV|DEVFLAG_MIDITYPE|DEVFLAG_NODEVICE)
#endif
static SOUNDDEVMIDIIN	MidiInSoundDev = {.Info.Alsa.Card=-1, .Info.DevName="Controller", .Info.DevFlags=MIDIIN_DEVFLAGS};

static uint32_t			TapTempo;
unsigned char				NumOfTaps;

unsigned char				CmdSwitchNote;
static unsigned char		MidiCmdMode;
static unsigned char		BrowsedNote;
#endif

// =======================================
// The data handlers for the assignable actions
// =======================================

#ifndef BB_NO_GUI
static const char SingleSubs[] = "Plays a drum fill\0\
 each time you press\0\
 Alternates between the 2 most recent \0\
 when you release\0\
guitar/bass/pad robots\0\
variation with no drum fill";	// \7

// ***************** Tempo category handler ***************
static const char TempoHelp[] = "Tempo\0\
Slows the \1 by 1\3@1\0\
Raises the \1 by 1\3@1\0\
Gradually slows the \1 by a slight amount\3@1\0\
Gradually speeds up the \1 by a slight amount\3@1\0\
\4tempos\3@1\0\
Sets the \1 after 4 taps of@1\0\
Selects among the entire range (20 to 255) of \1s as you move the fader";
#endif
static const char TempoStrs[] = {7|(5<<4), ACTION_DECBUTTON, ACTION_INCBUTTON,
	ACTION_DECBUTTON|ACTION_1, ACTION_INCBUTTON|ACTION_1,
	ACTION_ONOFFSWITCH, ACTION_INCBUTTON|ACTION_2, ACTION_FADER,
#ifndef BB_NO_GUI
	'D','e','c','r','e','a','s','e',0,
	'I','n','c','r','e','a','s','e',0,
	'R','i','t','a','r','d',0,
	'A','c','c','e','l','e','r','a','n','d','o',0,
	'S','w','a','p',0,
	'T','a','p',0,
	'B','P','M',0,
#endif
};

#ifndef NO_MIDI_IN_SUPPORT

static uint32_t do_taptempo(register unsigned char threadId)
{
	register uint32_t			amt;

	// First Tap?
	if (!NumOfTaps)
	{
		// Get initial time
		TapTempo = get_current_clock();
	}

	if (++NumOfTaps >= 4)
	{
		NumOfTaps = 0;
		amt = (60000 * (4-1)) / (get_current_clock() - TapTempo);
		if (amt > 10 && amt <= 255) set_bpm(amt);
	}

#ifndef BB_NO_GUI
	return get_tempo_mask();
#else
	return 0;
#endif
}
#endif

static uint32_t tempoHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	register uint32_t			mask;
	register unsigned char	tempo;

	mask = CTLMASK_NONE;

	if (lockTempo(threadId) == threadId)
	{
		if (mode & ACTION_2)
		{
#ifndef NO_MIDI_IN_SUPPORT
			mask = do_taptempo(threadId);
#endif
		}

		// INCBUTTON = accelerando
		// DECBUTTON = ritard
		else if (mode & ACTION_1)
			set_ritard_or_accel(mididata2, 48);
		else
		{
			tempo = set_bpm(0);

			// FADER = 40 to 177
			if (mode >= ACTION_FADER)
			{
				if (mode & ACTION_SCALE)
				{
					if (mididata2 <= 30)
						mididata2 = (mididata2 + 20) * 2;
					else
						mididata2 += 101;
				}
			}
			else
			{
				// ONOFFSWITCH = swap previous tempo
				if (mode == ACTION_ONOFFSWITCH)
					mididata2 = get_prev_bpm();
				// INCBUTTON = increment
				// DECBUTTON = dec
				else
					mididata2 = tempo + mode - 1;
			}

			if (tempo != set_bpm(mididata2)) mask = CTLMASK_TEMPO;
		}
	}

	unlockTempo(threadId);
	return mask;
}

// ***************** Play category handler ***************
#ifndef BB_NO_GUI
static const char PlayHelp[] = "Play\0\
Stops \1\0\
Starts \1\0\
Starts \1 with count-off\0\
Switches \1 on or off\3@1\0\
Switches \1 on or off with count-off\3@1\0\
Play continues while you press@1. Stops\5\0\
Play pauses while you press@1. Resumes\5\0\
Turns auto-start on\0\
Turns auto-start off\0\
Turns auto-start on or off\3@1";
#endif
static const char PlayStrs[] = {10|(10<<4), ACTION_DECBUTTON|ACTION_1, ACTION_INCBUTTON|ACTION_1, ACTION_INCBUTTON|ACTION_2,
	ACTION_ONOFFSWITCH|ACTION_1, ACTION_ONOFFSWITCH|ACTION_2, ACTION_PEDAL|ACTION_1, ACTION_PEDAL|ACTION_3,
	ACTION_DECBUTTON, ACTION_INCBUTTON, ACTION_ONOFFSWITCH,
#ifndef BB_NO_GUI
	'O','f','f',0,
	'O','n',0,
	'O','n',' ','+',' ','c','o','u','n','t',0,
	'O','n','/','o','f','f',0,
	'O','n','/','o','f','f',' ','+',' ','c','o','u','n','t',0,
	'O','f','f',' ','w','h','i','l','e',' ','p','u','s','h',0,
	'O','n',' ','w','h','i','l','e',' ','p','u','s','h',0,
	'A','u','t','o','s','t','a','r','t',' ','o','f','f',0,
	'A','u','t','o','s','t','a','r','t',' ','o','n',0,
	'A','u','t','o','s','t','a','r','t',' ','o','n','/','o','f','f',0,
#endif
};

static uint32_t playHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	if (mode < ACTION_1)
	{
		if (mode == ACTION_ONOFFSWITCH)
			TempFlags ^= TEMPFLAG_AUTOSTART;
		else if (mididata2)
			TempFlags |= TEMPFLAG_AUTOSTART;
		else
			TempFlags &= ~TEMPFLAG_AUTOSTART;
		return CTLMASK_AUTOSTART;
	}

	if (mode == (ACTION_PEDAL|ACTION_1)) mididata2 ^= 0x01;
	if ((BeatInPlay && !mididata2) || (!BeatInPlay && mididata2)) play_beat(((mode & ACTION_2) ? 0 : 1), threadId);
	return CTLMASK_NONE;	// Beat thread signals main to draw play button, so don't do it now
}

// ***************** Misc category handler ***************
#ifndef BB_NO_GUI
static const char MiscHelp[] = "Miscellaneous\0\
Temporarily mutes the guitar, bass, and pad until you play another chord\0\
Same as Break but also mutes the solo instrument. This is equivalent to clicking the Panic button\0\
Switches note command mode on/off.\0\
Any midi note assigned to some command always issues that command. It never plays the solo instrument.\0\
Turns 1 finger chord model on.\0\
Turns split chord model on.\0\
Raises the overall volume\0\
Lowers the overall volume\0\
Sets the overall volume (0 to 100)\0";
#endif
#define MASTERVOLDOWN 10
static const char MiscStrs[] = {11|(10<<4),ACTION_DECBUTTON,ACTION_INCBUTTON,ACTION_ONOFFSWITCH,ACTION_ONOFFSWITCH|ACTION_3,
	ACTION_INCBUTTON|ACTION_2,	ACTION_DECBUTTON|ACTION_2, ACTION_DECBUTTON|ACTION_3,	ACTION_INCBUTTON|ACTION_3,
	ACTION_INCBUTTON|ACTION_1,	ACTION_DECBUTTON|ACTION_1,	ACTION_FADER,
#ifndef BB_NO_GUI
	'A','c','c','o','m','p',' ','B','r','e','a','k',0,
	'P','a','n','i','c',0,
	'N','o','t','e',' ','c','o','m','m','a','n','d',0,
	'C','m','d',' ','A','l','w','a','y','s',' ','O','n',0,
	'1',' ','F','i','n','g','e','r',' ','C','h','o','r','d',0,
	'S','p','l','i','t',' ','C','h','o','r','d',0,
	'C','h','o','r','d',' ','S','e','n','s',' ','M','i','n',0,
	'C','h','o','r','d',' ','S','e','n','s',' ','+',0,
	'M','a','s','t','e','r',' ','V','o','l',' ','U','p',0,
	'M','a','s','t','e','r',' ','V','o','l',' ','D','o','w','n',0, // MASTERVOLDOWN offset
	'M','a','s','t','e','r',' ','V','o','l','u','m','e',0,
#endif
};

#ifndef NO_MIDI_IN_SUPPORT
#ifndef BB_NO_GUI
static const char CmdNoteTitle[] = "Command Note mode";

static void set_cmd_menubar(void)
{
	BrowsedNote = 128;
	if (isMainScreen())
	{
		if (MidiCmdMode & 1)
			strcpy(&DescBuf[0], &CmdNoteTitle[0]);
		else
			DescBuf[0] = 0;
		if (NumOfTaps) requestGuiUpdate(CTLMASK_TAPTEMPO|CTLMASK_TEMPO, MIDITHREADID);
		setMainSignal(CTLMASK_CMDNOTEBROWSE, MIDITHREADID);
	}

	NumOfTaps = 0;
}

static void notifyCmdMode(void)
{
	if (!(AppFlags4 & (APPFLAG4_CMD_ALWAYS_ON|APPFLAG4_CMD_NOSTATUSBAR)))
		set_cmd_menubar();
}
#endif // NO_GUI

void endCmdMode(void)
{
	NumOfTaps = 0;
	MidiCmdMode = (AppFlags4 & APPFLAG4_CMD_ALWAYS_ON) ? 2 : 0;
	BrowsedNote = 128;
}
#endif // MIDI_IN

static uint32_t miscHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	if (mode & (ACTION_2|ACTION_3)) clearChord(0|MIDITHREADID);

	#ifndef NO_MIDI_IN_SUPPORT
	if (mode & ACTION_2)
	{
		AppFlags &= ~(APPFLAG_2KEY|APPFLAG_1FINGER|APPFLAG_WINDCTL|APPFLAG_GTRCHORD|APPFLAG_FULLKEY|APPFLAG_DRUMPAD);
		if (!mididata2)
			AppFlags |= APPFLAG_1FINGER;
upd:
		#ifndef BB_NO_GUI
		if (isHumanScreen()) clearMainWindowNoSize();
		#endif
		goto none;
	}
	#endif

	if (mode & ACTION_3)
	{
		if (mode != (ACTION_ONOFFSWITCH|ACTION_3))
		{
			if (!mididata2) mode = 1;
			else mode = setChordSensitivity(0) + 1;
			setChordSensitivity(mode);
			goto upd;
		}

		AppFlags4 |= APPFLAG4_CMD_ALWAYS_ON;
		goto none;
	}

	if (mode < ACTION_FADER)
	{
		if (mode & ACTION_1)
		{
			mode = getMasterVol();
			if (mididata2)
			{
				if (mode >= 100) goto none;
				mode++;
			}
			else
			{
				if (!mode)
none:				return CTLMASK_NONE;
				mode--;
			}
			mididata2 = mode;
			goto vol;
		}

		if (mode == ACTION_ONOFFSWITCH)
		{
			MidiCmdMode = mididata2;
			#ifndef BB_NO_GUI
			notifyCmdMode();
			#endif
			MidiCmdMode <<= 1;
			goto none;
		}

		return (mididata2 ? allNotesOff(threadId) : mute_playing_chord(threadId));
	}

	if (mode & ACTION_SCALE) mididata2 = (((uint32_t)mididata2 * (uint32_t)100) / 127);
	if (mididata2 > 100) mididata2 = 100;
vol:
	return setMasterVol(mididata2);
}

// ***************** Songsheet category handler ***************
#ifndef BB_NO_GUI
static const char SongHelp[] = "Songsheet\0\
Turns off \1 mode, and returns to style select mode\0\
Selects the next \1\0\
Breaks out of the current loop\0\
Selects one of the available \1s. Your midi message must contain an index number where 0 is the first \1 displayed \
in the \1 list, 1 is the second, etc";
#endif
static const char SongStrs[] = {4|(3<<4),ACTION_DECBUTTON, ACTION_INCBUTTON|ACTION_2, ACTION_PEDAL, ACTION_FADER,
#ifndef BB_NO_GUI
	'S','o','n','g',' ','O','f','f',0,
	'N','e','x','t',' ','S','o','n','g',0,
	'B','r','e','a','k',' ','L','o','o','p',0,
	'S','e','l','e','c','t',' ','S','o','n','g',0,
#endif
};

static uint32_t songHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
#ifndef NO_SONGSHEET_SUPPORT
	if (!mode)
	{
		mididata2 = 0xff;
		mode = ACTION_FADER;
	}
	if (mode == ACTION_FADER)
	{
		mididata2++;
		return selectSongSheet(mididata2, threadId);
	}

//	if (!isSongsheetActive()) goto out;

	if (mode == ACTION_PEDAL)
	{
		songLoopFlags(mididata2 ? SONGFLAG_BREAK_LOOP : 0);
		goto out;
	}

	if (mode == ACTION_INCBUTTON)
		return selectNextSongSheet();

out:
#endif
	return CTLMASK_NONE;
}

// ***************** Transpose category handler ***************
#ifndef BB_NO_GUI
static const char TransposeHelp[] = "Transpose\0\
\1s down 1\3@1\0\
\1s up 1\3@1\0\
Resets \1 to 0\0\
\4transpose amounts\3@1\0\
\1s within the range -5 to +4 half steps as you move the fader";
#endif
static const char TransposeStrs[] = {5|(4<<4), ACTION_DECBUTTON, ACTION_INCBUTTON, ACTION_DECBUTTON|ACTION_1, ACTION_ONOFFSWITCH, ACTION_FADER,
#ifndef BB_NO_GUI
	'D','o','w','n',' ','1','/','2',0,
	'U','p',' ','1','/','2',0,
	'R','e','s','e','t',0,
	'S','w','a','p',0,
	'-','4','/','+','5',' ','R','a','n','g','e',0,
#endif
};

static uint32_t transposeHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	register unsigned char	orig;

	orig = setTranspose(0xff, threadId);

	// ACTION_FADER = -5 to +4
	if (mode >= ACTION_FADER)
	{
		if (mode & ACTION_SCALE) mididata2 = (((uint32_t)mididata2 * (uint32_t)9) / 127);
		if (mididata2 > 9) mididata2 = 9;
	}
	// reset to 0
	else if (mode & ACTION_1)
		mididata2 = 5;
	// INC/dec = up/down half step
	else
		mididata2 = orig + mode - 1;

	return (mididata2 != orig && mididata2 == setTranspose(mididata2, threadId)) ? CTLMASK_TRANSPOSE : CTLMASK_NONE;
}

// ***************** Select Style category handler ***************
#ifndef BB_NO_GUI
static const char StylesHelp[] = "Select Style\0\
Selects the next style\0\
Selects the first style in the next category\0\
Cycles through the styles in the current category only\0\
\4selected styles\0\
Selects from the entire range of styles";
#endif
static const char StylesStrs[] = {5|(4<<4), ACTION_INCBUTTON|ACTION_1, ACTION_INCBUTTON|ACTION_2, ACTION_INCBUTTON|ACTION_3, ACTION_ONOFFSWITCH, ACTION_FADER,
#ifndef BB_NO_GUI
	'N','e','x','t',0,
	'C','a','t','e','g','o','r','y',0,
	'C','y','c','l','e',0,
	'S','w','a','p',0,
	'R','a','n','g','e',0,
#endif
};

static uint32_t styleHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	// INC = first style in next category
	if (mode & ACTION_2)
	{
next:	cycleStyleCategory();
first:
		return selectStyle(0, threadId);
	}

	// 1 = next style
	// 3 = next style in category
	if (mode & (ACTION_1|ACTION_3))
	{
		register void *	ptr;

		if ((ptr = getCurrentStyle()) && (ptr = getStyle(ptr)))
			return selectStyleByPtr(ptr, threadId) | CTLMASK_STYLES;
		if (mode & ACTION_3) goto first;
		goto next;
	}

	// Swap 2 most recent styles
	if (mode == ACTION_ONOFFSWITCH)
	{
		register void *		ptr;
		register uint32_t		mask;

		if ((ptr = getPrevStyle()) && (mask = selectStyleByPtr(ptr, threadId))) return mask;
	}

	// FADER selects from full range
	if (mode >= ACTION_FADER)
	{
		if (mode & ACTION_SCALE) mididata2 = ((uint32_t)mididata2 * getNumOfStyles()) / 127;
		return change_style(mididata2, 0, threadId);
	}

	return CTLMASK_NONE;
}

// ***************** Select Variation category handler ***************
#ifndef BB_NO_GUI
static const char VarHelp[] = "Select variation\0\
\2. Doesn't change the variation if \"Variation Cycle\" is off\0\
Switches between Verse/Chorus/Bridge\3@1. There is no drum fill inbetween\0\
Switches between Verse/Chorus/Bridge\3@1. \2 inbetween each switch\0\
Jumps to the Verse \7\0\
\2, then jumps to the Verse variation\0\
Jumps to the Chorus \7\0\
\2, then jumps to the Chorus variation\0\
Jumps to the Bridge \7\0\
\2, then jumps to the Bridge variation";
#endif
static const char VarStrs[] = {9|(9<<4), ACTION_ONOFFSWITCH, ACTION_ONOFFSWITCH|ACTION_1, ACTION_ONOFFSWITCH|ACTION_2,
	ACTION_DECBUTTON, ACTION_DECBUTTON|ACTION_3, ACTION_INCBUTTON, ACTION_INCBUTTON|ACTION_3,
	ACTION_DECBUTTON|ACTION_2, ACTION_DECBUTTON|ACTION_3|ACTION_2,
#ifndef BB_NO_GUI
	'F','i','l','l',0,
	'V','-','>','C','-','>','B',0,
	'V','-','>','C','-','>','B',' ','f','i','l','l',0,
	'V','e','r','s','e',0,
	'V','e','r','s','e',' ','f','i','l','l',0,
	'C','h','o','r','u','s',0,
	'C','h','o','r','u','s',' ','f','i','l','l',0,
	'B','r','i','d','g','e',0,
	'B','r','i','d','g','e',' ','f','i','l','l',0,
#endif
};

static uint32_t variationHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	if ((mode & 0x03) == ACTION_ONOFFSWITCH)
	{
		if (mode & (ACTION_1|ACTION_2))
		{
			if (mode & ACTION_1) PlayFlags |= PLAYFLAG_FILLDONE;	// skip autofill
			return playFillAndAdvance(threadId);
		}

		PlayFlags |= PLAYFLAG_FILLPLAY;
	}
	else
	{
		if (mode & ACTION_3) PlayFlags |= PLAYFLAG_FILLDONE;
		if (mode & ACTION_2) mididata2 = 2;
		if ((mode & 0x03) >= ACTION_FADER) mididata2 = ((uint32_t)mididata2 * (uint32_t)3) / 127;
		return setStyleVariation(mididata2, threadId);
	}

	return CTLMASK_NONE;
}

// ***************** Sustain category handler ***************
#ifndef BB_NO_GUI
static const char SustainHelp[] = "Sustain\0\
Turns bass \1 off\0\
Turns bass \1 on\0\
Switches bass \1 on or off\3@1\0\
Turns bass \1 on while you press@1. Turns off\5\0\
Same as bass \"+On\", but reverse polarity\0\
Turns pad \1 off\0\
Turns pad \1 on\0\
Switches pad \1 on or off\3@1\0\
Turns pad \1 on while you press@1. Turns off\5\0\
Same as pad \"+On\", but reverse polarity\0\
Turns solo \1 off\0\
Turns solo \1 on\0\
Switches solo \1 on or off\3@1\0\
Turns solo \1 on while you press@1. Turns off\5\0\
Same as solo \"+On\", but reverse polarity";
#endif
static const char SustainStrs[] = {15|(15<<4),
	ACTION_DECBUTTON|ACTION_2,ACTION_INCBUTTON|ACTION_2,ACTION_ONOFFSWITCH|ACTION_2,ACTION_PEDAL|ACTION_2,ACTION_PEDAL|ACTION_2|ACTION_1,
	ACTION_DECBUTTON|ACTION_3,ACTION_INCBUTTON|ACTION_3,ACTION_ONOFFSWITCH|ACTION_3,ACTION_PEDAL|ACTION_3,ACTION_PEDAL|ACTION_3|ACTION_1,
	ACTION_DECBUTTON,ACTION_INCBUTTON,ACTION_ONOFFSWITCH,ACTION_PEDAL,ACTION_PEDAL|ACTION_1,
#ifndef BB_NO_GUI
	'B','a','s','s',' ','O','f','f',0,
	'B','a','s','s',' ','O','n',0,
	'B','a','s','s',' ','O','n','/','O','f','f',0,
	'B','a','s','s',' ','P','u','s','h',' ','O','n',' ','+',0,
	'B','a','s','s',' ','P','u','s','h',' ','O','n',' ','-',0,
	'P','a','d',' ','O','f','f',0,
	'P','a','d',' ','O','n',0,
	'P','a','d',' ','O','n','/','O','f','f',0,
	'P','a','d',' ','P','u','s','h',' ','O','n',' ','+',0,
	'P','a','d',' ','P','u','s','h',' ','O','n',' ','-',0,
	'S','o','l','o',' ','O','f','f',0,
	'S','o','l','o',' ','O','n',0,
	'S','o','l','o',' ','O','n','/','O','f','f',0,
	'S','o','l','o',' ','P','u','s','h',' ','O','n',' ','+',0,
	'S','o','l','o',' ','P','u','s','h',' ','O','n',' ','-',0,
#endif
};

static uint32_t sustainHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	if (ACTION_1 & mode) mididata2 ^= 0x01;
	if (ACTION_2 & mode) mode = MUSICIAN_BASS;
	else if (ACTION_3 & mode) mode = MUSICIAN_PAD;
	else mode = MUSICIAN_SOLO;
	return set_sustain(&RobotInfo[mode], mididata2 ? ROBOTINFO_SUSPEDAL : 0, threadId);
}

// ***************** Reverb category handler ***************
#ifndef BB_NO_GUI
static const char RevHelp[] = "Reverb\0\
Turns \1 off\0\
Turns \1 on\0\
Switches \1 on or off\3@1\0\
Turns \1 on while you press@1. Turns off\5\0\
Turns \1 off while you press@1. Turns on\5\0\
Lowers the \1 volume by 1\0\
Raises the \1 volume by 1\0\
Sets the \1 volume. (0 to 100)";
#endif
static const char RevStrs[] = {8|(7<<4),ACTION_DECBUTTON,ACTION_INCBUTTON,ACTION_ONOFFSWITCH,ACTION_PEDAL,ACTION_PEDAL|ACTION_1,
	ACTION_INCBUTTON|ACTION_2,ACTION_DECBUTTON|ACTION_2,ACTION_FADER,
#ifndef BB_NO_GUI
	'O','f','f',0,
	'O','n',0,
	'O','n','/','O','f','f',0,
	'O','n',' ','w','h','i','l','e',' ','p','u','s','h',0,
	'O','f','f',' ','w','h','i','l','e',' ','p','u','s','h',0,
	'V','o','l','u','m','e',' ','U','p',0,
	'V','o','l','u','m','e',' ','D','o','w','n',0,
	'V','o','l','u','m','e',0,
#endif
};

static uint32_t reverbHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
#ifndef NO_REVERB_SUPPORT
	if (mode >= ACTION_FADER)
	{
		if (mode & ACTION_SCALE) mididata2 = ((uint32_t)mididata2 * (uint32_t)100) / 127;
		if (mididata2 > 100) mididata2 = 100;
vol:	return setReverbVol(mididata2);
	}

	if (ACTION_2 & mode)
	{
		mode = setReverbVol(0xff);
		if (mididata2)
		{
			if (mode >= 100)
none:			return CTLMASK_NONE;
			mode++;
		}
		else
		{
			if (!mode) goto none;
			mode--;
		}
		mididata2 = mode;
		goto vol;
	}

	if (ACTION_1 & mode) mididata2 ^= 0x01;
	mode = TempFlags;
	if (mode == ACTION_ONOFFSWITCH)
		TempFlags ^= APPFLAG3_NOREVERB;
	else if (!mididata2)
		TempFlags |= APPFLAG3_NOREVERB;
	else
		TempFlags &= ~APPFLAG3_NOREVERB;
	return (mode != TempFlags ? CTLMASK_REVERBMUTE : CTLMASK_NONE);
#else
	return CTLMASK_NONE;
#endif
}

// ***************** Mute category handler ***************
#ifndef BB_NO_GUI
static const char MuteHelp[] = "Mute\0\
Turns \6 off\0\
Turns \6 on\0\
Switches \6 on or off\3@1\0\
Turns \6 off while you press@1. Turns on\5\0\
Turns drum robot off\0\
Turns drum robot on\0\
Switches drum robot on or off\3@1\0\
Turns drum robot off while you press@1. Turns on\5\0\
Turns bass robot off\0\
Turns bass robot on\0\
Switches bass robot on or off\3@1\0\
Turns bass robot off while you press@1. Turns on\5\0\
Turns guitar robot off\0\
Turns guitar robot on\0\
Switches guitar robot on or off\3@1\0\
Turns guitar robot off while you press@1. Turns on\5\0\
Turns pad robot off\0\
Turns pad robot on\0\
Switches pad robot on or off\3@1\0\
Turns pad robot off while you press@1. Turns on\5";
#endif
static const char MuteStrs[] = {20,
ACTION_DECBUTTON|ACTION_3|ACTION_2|ACTION_1, ACTION_INCBUTTON|ACTION_3|ACTION_2|ACTION_1, ACTION_ONOFFSWITCH|ACTION_3|ACTION_2|ACTION_1, ACTION_PEDAL|ACTION_3|ACTION_2|ACTION_1,
ACTION_DECBUTTON, ACTION_INCBUTTON, ACTION_ONOFFSWITCH, ACTION_PEDAL,
ACTION_DECBUTTON|ACTION_1, ACTION_INCBUTTON|ACTION_1, ACTION_ONOFFSWITCH|ACTION_1, ACTION_PEDAL|ACTION_1,
ACTION_DECBUTTON|ACTION_2, ACTION_INCBUTTON|ACTION_2, ACTION_ONOFFSWITCH|ACTION_2, ACTION_PEDAL|ACTION_2,
ACTION_DECBUTTON|ACTION_3, ACTION_INCBUTTON|ACTION_3, ACTION_ONOFFSWITCH|ACTION_3, ACTION_PEDAL|ACTION_3,
#ifndef BB_NO_GUI
'A','c','c','o','m','p',' ','o','f','f',0,
'A','c','c','o','m','p',' ','o','n',0,
'A','c','c','o','m','p',' ','o','n','/','o','f','f',0,
'A','c','c','o','m','p',' ','p','r','e','s','s',0,
'D','r','u','m','s',' ','o','f','f',0,
'D','r','u','m','s',' ','o','n',0,
'D','r','u','m','s',' ','o','n','/','o','f','f',0,
'D','r','u','m','s',' ','p','r','e','s','s',0,
'B','a','s','s',' ','o','f','f',0,
'B','a','s','s',' ','o','n',0,
'B','a','s','s',' ','o','n','/','o','f','f',0,
'B','a','s','s',' ','p','r','e','s','s',0,
'G','u','i','t','a','r',' ','o','f','f',0,
'G','u','i','t','a','r',' ','o','n',0,
'G','u','i','t','a','r',' ','o','n','/','o','f','f',0,
'G','u','i','t','a','r',' ','p','r','e','s','s',0,
'P','a','d',' ','o','f','f',0,
'P','a','d',' ','o','n',0,
'P','a','d',' ','o','n','/','o','f','f',0,
'P','a','d',' ','p','r','e','s','s',0,
#endif
};

static uint32_t muteHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	register unsigned char	robotMask;

	robotMask = 0;
	if (mode & ACTION_1) robotMask |= APPFLAG3_NOBASS;
	if (mode & ACTION_2) robotMask |= APPFLAG3_NOGTR;
	if (mode & ACTION_3) robotMask |= APPFLAG3_NOPAD;
	if (!(mode & (ACTION_3|ACTION_2|ACTION_1))) robotMask = APPFLAG3_NODRUMS;

	switch (mode & 0x03)
	{
		// DECBUTTON = Turn mute off
//		case ACTION_DECBUTTON:
//			robotMask |= 0;
//			break;

		// PEDAL = Turn mute on if pedal pressed
		case ACTION_PEDAL:
			if (mididata2) break;

		// INCBUTTON = Turn mute on
		case ACTION_INCBUTTON:
			robotMask |= ACCOMP_ON;
			break;

		// ACTION_ONOFFSWITCH = Toggle mute
		case ACTION_ONOFFSWITCH:
			robotMask |= ACCOMP_TOGGLE;
	}
	return mute_robots(robotMask, threadId);
}

// ***************** Solo instrument category handler ***************
#ifndef BB_NO_GUI
static const char PatchHelp[] = "Human player\0\
Turns the solo volume boost off\0\
Turns the solo volume boost on\0\
Switches the solo boost on or off\3@1\0\
Turns the solo boost on while you press@1. Turns off\5";
#endif
static const char PatchStrs[] = {4|(4<<4),
	ACTION_DECBUTTON|ACTION_2, ACTION_INCBUTTON|ACTION_2, ACTION_ONOFFSWITCH|ACTION_2, ACTION_PEDAL|ACTION_2,
#ifndef BB_NO_GUI
	'B','o','o','s','t',' ','O','f','f',0,
	'B','o','o','s','t',' ','O','n',0,
	'B','o','o','s','t',' ','O','n','/','O','f','f',0,
	'B','o','o','s','t',' ','p','u','s','h',0,
#endif
};

#ifndef BB_NO_GUI
static const char CommonPatchHelp[] = "Selects the previous \1 instrument\0\
Selects the next \1 instrument\0\
Switches between the two most recently selected \1 instruments\0\
Raises the \1 volume by 1\0\
Lowers the \1 volume by 1\0\
Sets the \1 volume. (0 to 100)\0\
Selects from the full range of available instruments. Your midi message must contain an index number where 0 is the first instrument displayed \
in the \1 instrument list, 1 is the second, etc\0\
Selects from the full range of available \1 instruments. Your midi message must contain a program number that matches the PGM number in the instrument's .txt file";
#endif
static const char CommonPatchStrs[] = {8|(5<<4),
	ACTION_DECBUTTON|ACTION_3, ACTION_INCBUTTON|ACTION_3, ACTION_ONOFFSWITCH|ACTION_3,
	ACTION_DECBUTTON|ACTION_1, ACTION_INCBUTTON|ACTION_1,
	ACTION_FADER+2, ACTION_FADER, ACTION_FADER+1,
#ifndef BB_NO_GUI
	'P','r','e','v','i','o','u','s',0,
	'N','e','x','t',0,
	'S','w','a','p',0,
	'V','o','l','u','m','e',' ','D','o','w','n',0,
	'V','o','l','u','m','e',' ','U','p',0,
	'S','e','t',' ','V','o','l','u','m','e',0,
	'G','r','i','d',' ','S','e','l','e','c','t',0,
	'P','G','M',' ','S','e','l','e','c','t',0,
#endif
};

static uint32_t set_instrument(register ROBOT_INFO *, register unsigned char, register unsigned char, register unsigned char);

#ifndef BB_NO_GUI
static const char BassHelp[] = "Bass\0\
Turns bass split off\0\
Turns bass split on\0\
Turns bass split on in legato mode\0\
Switches bass to off, on, or legato\3@1";
#endif
static const char BassStrs[] = {4|(4<<4),
	ACTION_DECBUTTON|ACTION_2, ACTION_INCBUTTON|ACTION_2, ACTION_DECBUTTON|ACTION_2|ACTION_1,	ACTION_ONOFFSWITCH|ACTION_2,
#ifndef BB_NO_GUI
	'S','p','l','i','t',' ','O','f','f',0,
	'S','p','l','i','t',' ','O','n',0,
	'L','e','g','a','t','o',' ',0,
	'O','f','f','/','O','n','/','L','e','g','a','t','o',0,
#endif
};
static uint32_t bassHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	if (mode & ACTION_2)
	{
		register unsigned char	flags;

		mididata2 &= 0x7F;
		flags = AppFlags & (APPFLAG_BASS_LEGATO|APPFLAG_BASS_ON);
		AppFlags &= ~(APPFLAG_BASS_LEGATO|APPFLAG_BASS_ON);

		if (mode & ACTION_1) goto leg;

		if (mididata2) mididata2 = APPFLAG_BASS_ON;
		if (mode == (ACTION_ONOFFSWITCH|ACTION_2))
		{
			if (flags & APPFLAG_BASS_ON)
leg:			mididata2 = APPFLAG_BASS_LEGATO;
			else if (flags & APPFLAG_BASS_LEGATO)
				mididata2 = 0;
		}

		AppFlags |= mididata2;
		return 0;
	}

	return set_instrument(&RobotInfo[MUSICIAN_BASS], mode, mididata2, threadId);
}

static uint32_t gtrHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	return set_instrument(&RobotInfo[MUSICIAN_GTR], mode, mididata2, threadId);
}

static uint32_t patchHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	if (mode & ACTION_2)
	{
		// ONOFFSWITCH toggles on/off
		// other = 0 for off, 1 on
		return set_vol_boost(&RobotInfo[MUSICIAN_SOLO], mididata2 & 0x01, (mididata2 & 0x80) ? GUITHREADID : MIDITHREADID);
	}

	return set_instrument(&RobotInfo[MUSICIAN_SOLO], mode, mididata2, threadId);
}

static uint32_t set_instrument(register ROBOT_INFO * robotInfo, register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	uint32_t	robotNum;

	robotNum = robotInfo->Musician;

	// Set volume
	if ((mode & ~ACTION_SCALE) == ACTION_FADER+2)
	{
		if ((mode & ACTION_SCALE)
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
			&& robotInfo->PlayDev->DevType >= DEVTYPE_RAWMIDI
#endif
			) mididata2 = (((uint32_t)mididata2 * (uint32_t)100) / 127);
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
vol:	return setInstrumentVol(robotInfo, mididata2, threadId);
#else
vol:	return setInstrumentVol(robotInfo, mididata2);
#endif
	}

	if (mode & ACTION_1)
	{
		mode = robotInfo->Volume;
		if (mididata2)
		{
			if (mode >= 100) goto none;
			mode++;
		}
		else
		{
			if (!mode) goto none;
			mode--;
		}
		mididata2 = mode;
		goto vol;
	}

	if (mode & ACTION_3)
	{
		mode &= 0x03;

		// Previously selected instrument
		if (mode == ACTION_ONOFFSWITCH)
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
			return setInstrumentByPtr(0, robotNum, threadId);
#else
			return setInstrumentByPtr(0, robotNum);
#endif

		if (mode != ACTION_PEDAL)
		{
			const void *	ptr;

			if (mididata2)
			{
				ptr = robotInfo->CurrentInstrument;
				do
				{
				} while ((ptr = getNextInstrument(ptr, robotNum)) && !(*getInstrumentName(ptr)));
				if (!ptr) ptr = getNextInstrument(0, robotNum);
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
				return setInstrumentByPtr(ptr, robotNum, threadId);
#else
				return setInstrumentByPtr(ptr, robotNum);
#endif
			}

			if (!(ptr = getNextInstrument(0, robotNum)))
none:			return CTLMASK_NONE;
			do
			{
				if (*getInstrumentName(ptr) && ptr == robotInfo->CurrentInstrument && mididata2) break;
				mididata2++;
			} while ((ptr = getNextInstrument(ptr, robotNum)));
			mididata2--;
			robotNum |= (SETINS_BYINDEX|SETINS_SHOWHIDDEN);
		}
	}
	else
	{
		// Select instrument by Index
		// Select instrument by Bank ctlr and Pgm #
		if (mode & ACTION_SCALE) mididata2 = ((uint32_t)mididata2 * (uint32_t)robotInfo->NumOfInstruments) / 128;
		robotNum |= ((mode & 0x01) ? 0x00ffff00 : SETINS_BYINDEX);
	}

	return setInstrumentByNum(robotInfo, robotNum | (threadId << 24) | mididata2);
}

static uint32_t kitHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	return set_instrument(&RobotInfo[MUSICIAN_DRUMS], mode, mididata2, threadId);
}

#ifndef BB_NO_GUI
static const char PadHelp[] = "Background Pad\0\
Selects the Strings pad\0\
Switches the Strings pad on/off\0\
Selects Strings while you press@1. Selects None\5\0\
Selects the Brass pad\0\
Switches the Brass pad on/off\0\
Selects Brass while you press@1. Selects None\5\0\
Selects the Organ pad\0\
Switches the Organ pad on/off\0\
Selects Organ while you press@1. Selects None\5\0\
Switches between None/Strings/Brass/Organ\3@1\0\
No selection";
#endif
static const char PadStrs[] = {11|(11<<4),
	ACTION_INCBUTTON|ACTION_2, ACTION_ONOFFSWITCH|ACTION_2, ACTION_PEDAL|ACTION_2,
	ACTION_INCBUTTON|ACTION_2|ACTION_1, ACTION_ONOFFSWITCH|ACTION_2|ACTION_1, ACTION_PEDAL|ACTION_2|ACTION_1,
	ACTION_INCBUTTON|ACTION_2|ACTION_3, ACTION_ONOFFSWITCH|ACTION_2|ACTION_3, ACTION_PEDAL|ACTION_2|ACTION_3,
	ACTION_INCBUTTON, ACTION_DECBUTTON,
#ifndef BB_NO_GUI
	'S','t','r','i','n','g','s',' ','O','n',0,
	'S','t','r','i','n','g','s',' ','O','n','/','O','f','f',0,
	'S','t','r','i','n','g','s',' ','P','r','e','s','s',0,
	'B','r','a','s','s',' ','O','n',0,
	'B','r','a','s','s',' ','O','n','/','O','f','f',0,
	'B','r','a','s','s',' ','P','r','e','s','s',0,
	'O','r','g','a','n',' ','O','n',0,
	'O','r','g','a','n',' ','O','n','/','O','f','f',0,
	'O','r','g','a','n',' ','P','r','e','s','s',0,
	'C','y','c','l','e',0,
	'O','f','f',0,
#endif
};
static uint32_t padHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
		if (mode & ACTION_2 || mode <= ACTION_PEDAL)
		{
			register unsigned char	padsel;

			if (mode == ACTION_INCBUTTON)
			{
				padsel = getPadPgmNum() + 1;
				if (padsel > 3) padsel = 0;
			}
			else if (!(mididata2 & 0x7F))
				padsel = 0;
			else
			{
				padsel = 1;
				if (mode & ACTION_1) padsel = 2;
				if (mode & ACTION_3) padsel = 3;
			}

			return changePadInstrument(padsel | ((uint32_t)threadId << 24));
		}

		return set_instrument(&RobotInfo[MUSICIAN_PAD], mode, mididata2, threadId);
}

// ***************** Chord category handler ***************
#ifndef BB_NO_GUI
static const char ChordsHelp[] = "Chord\0\
Selects a minor chord while you press@1. Selects major\5\7\0\
Switches between major or minor chord\3@1\7\0\
Selects a minor chord\7\0\
Selects a major chord\7\0\
Each MIDI value selects a root note only. Use this in conjunction with the above 4 actions, if you do not have a controller that generates note messages\0\
Each MIDI value selects a chord only. You must play the root note separately with a note message\0\
Each MIDI value selects both a chord and root note";
#endif
static const char ChordsStrs[] = {6|(4<<4), ACTION_PEDAL, ACTION_ONOFFSWITCH, ACTION_DECBUTTON, ACTION_INCBUTTON,
	ACTION_PEDAL|ACTION_FADER, ACTION_FADER,
#ifndef BB_NO_GUI
	'M','i','n','o','r',' ','p','r','e','s','s',0,
	'M','a','j','o','r','/','M','i','n','o','r',0,
	'M','i','n','o','r',0,
	'M','a','j','o','r',0,
	'R','o','o','t',0,
	'C', 'h','o','r','d',0,
#endif
};

static uint32_t chordHandler(register unsigned char mode, register unsigned char mididata2, register unsigned char threadId)
{
	if ((mode & 0x03) == ACTION_ONOFFSWITCH)
	{
		if (mode & ACTION_SCALE)
		{
			mididata2 = (mididata2 % 12) + 24;
			if (mididata2 < 28) mididata2 += 12;
			return eventChordTrigger(mididata2, 254, threadId);
		}

		// ONOFF = toggle major/minor
		return eventChordTrigger(0, 255, threadId);
	}

	// Pedal = major when off, minor when on
	// Chord (PEDAL|SCALE) = 0 major, 1 minor, 2 dom7, etc
	if (mididata2 > 7)
	{
		if (mididata2 == 8) mididata2 = (mididata2 & 0x07) | 0x40;
		else mididata2 = (mididata2 & 0x07) | 0x80;
	}

	return eventChordTrigger(0, mididata2, threadId);
}




// =======================================
// The categories of assignable actions
// =======================================

static ACTIONCAT ActionCategory[] = {
	{tempoHandler,
#ifndef BB_NO_GUI
		TempoHelp,
#endif
		TempoStrs, MAPID_TEMPO, 0},
	{playHandler,
#ifndef BB_NO_GUI
		PlayHelp,
#endif
		PlayStrs, MAPID_PLAY, 0},
	{transposeHandler,
#ifndef BB_NO_GUI
		TransposeHelp,
#endif
		TransposeStrs, ACTIONPROP_SCALE_0 | MAPID_TRANSPOSE, 0},
	{styleHandler,
#ifndef BB_NO_GUI
		StylesHelp,
#endif
		StylesStrs, ACTIONPROP_SCALE_0 | MAPID_STYLE, 0},
	{variationHandler,
#ifndef BB_NO_GUI
		VarHelp,
#endif
		VarStrs, ACTIONPROP_SCALE_0 | MAPID_VARIATION, 0},
	{patchHandler,
#ifndef BB_NO_GUI
		PatchHelp,
#endif
		PatchStrs, ACTIONPROP_SCALE_0 | ACTIONPROP_COMMON | MAPID_SOLOPATCH, 0},
	{sustainHandler,
#ifndef BB_NO_GUI
		SustainHelp,
#endif
		SustainStrs, MAPID_SUSTAIN, 0},
	{kitHandler,
#ifndef BB_NO_GUI
		0,
#endif
		CommonPatchStrs, ACTIONPROP_SCALE_0 | MAPID_DRUMS, MUSICIAN_DRUMS},
	{bassHandler,
#ifndef BB_NO_GUI
		BassHelp,
#endif
		BassStrs, ACTIONPROP_SCALE_0 | ACTIONPROP_COMMON | MAPID_BASS, 0},
	{gtrHandler,
#ifndef BB_NO_GUI
		0,
#endif
		CommonPatchStrs, ACTIONPROP_SCALE_0 | MAPID_GTR, MUSICIAN_GTR},
	{padHandler,
#ifndef BB_NO_GUI
		PadHelp,
#endif
		PadStrs, ACTIONPROP_SCALE_0 | ACTIONPROP_COMMON | MAPID_PAD, 0},
	{muteHandler,
#ifndef BB_NO_GUI
		MuteHelp,
#endif
		MuteStrs, MAPID_MUTE, 0},
	{reverbHandler,
#ifndef BB_NO_GUI
		RevHelp,
#endif
		RevStrs, MAPID_REVERB, 0},
	{songHandler,
#ifndef BB_NO_GUI
		SongHelp,
#endif
		SongStrs, ACTIONPROP_SCALE_0 | MAPID_SONGSHEET, 0},
	{miscHandler,
#ifndef BB_NO_GUI
		MiscHelp,
#endif
		MiscStrs, MAPID_MISC, 0},
	{chordHandler,
#ifndef BB_NO_GUI
		ChordsHelp,
#endif
		ChordsStrs, ACTIONPROP_SCALE_0 | MAPID_MIDICHORD, 0},
};

#define NUM_OF_ACTIONCATS	(sizeof(ActionCategory) / sizeof(ACTIONCAT))

#ifndef NO_MIDI_IN_SUPPORT

static unsigned char midi_btn(register ACTIONINSTANCE *, register unsigned char);

// Assignment of actions to notes (Command Note mode)
static unsigned char		CommandKeyAssigns[88*3] = {
MAPID_TEMPO,ACTION_DECBUTTON,0,MAPID_TEMPO,ACTION_INCBUTTON,0,MAPID_TEMPO,ACTION_DECBUTTON|ACTION_1,0,MAPID_TEMPO,ACTION_INCBUTTON|ACTION_1,0,MAPID_TEMPO,ACTION_INCBUTTON|ACTION_2,0,

MAPID_PLAY,ACTION_DECBUTTON|ACTION_1,0,MAPID_PLAY,ACTION_INCBUTTON|ACTION_1,0,MAPID_PLAY,ACTION_INCBUTTON|ACTION_2,0,MAPID_PLAY,ACTION_DECBUTTON,0,MAPID_PLAY,ACTION_INCBUTTON,0,

MAPID_TRANSPOSE,ACTION_DECBUTTON,0,MAPID_TRANSPOSE,ACTION_INCBUTTON,0,MAPID_TRANSPOSE,ACTION_DECBUTTON|ACTION_1,0,

MAPID_STYLE,ACTION_INCBUTTON|ACTION_1,0,MAPID_STYLE,ACTION_INCBUTTON|ACTION_2,0,MAPID_STYLE,ACTION_INCBUTTON|ACTION_3,0,

MAPID_SOLOPATCH,ACTION_INCBUTTON|ACTION_2,0,MAPID_SOLOPATCH,ACTION_DECBUTTON|ACTION_2,0,MAPID_SOLOPATCH,ACTION_ONOFFSWITCH|ACTION_2,0,MAPID_SOLOPATCH,ACTION_DECBUTTON|ACTION_3,0,
MAPID_SOLOPATCH,ACTION_INCBUTTON|ACTION_3,0,MAPID_SOLOPATCH,ACTION_ONOFFSWITCH|ACTION_3,0,MAPID_SOLOPATCH,ACTION_DECBUTTON|ACTION_1,0,MAPID_SOLOPATCH,ACTION_INCBUTTON|ACTION_1,0,

MAPID_BASS,ACTION_ONOFFSWITCH|ACTION_2,0,MAPID_BASS,ACTION_DECBUTTON|ACTION_3,0,MAPID_BASS,ACTION_INCBUTTON|ACTION_3,0,MAPID_BASS,ACTION_ONOFFSWITCH|ACTION_3,0,
MAPID_BASS,ACTION_DECBUTTON|ACTION_1,0,MAPID_BASS,ACTION_INCBUTTON|ACTION_1,0,MAPID_MUTE,ACTION_ONOFFSWITCH|ACTION_1,0,

MAPID_GTR,ACTION_DECBUTTON|ACTION_3,0,MAPID_GTR,ACTION_INCBUTTON|ACTION_3,0,MAPID_GTR,ACTION_ONOFFSWITCH|ACTION_3,0,MAPID_GTR,ACTION_DECBUTTON|ACTION_1,0,
MAPID_GTR,ACTION_INCBUTTON|ACTION_1,0,MAPID_MUTE,ACTION_ONOFFSWITCH|ACTION_2,0,

MAPID_DRUMS,ACTION_DECBUTTON|ACTION_3,0,MAPID_DRUMS,ACTION_INCBUTTON|ACTION_3,0,MAPID_DRUMS,ACTION_ONOFFSWITCH|ACTION_3,0,MAPID_DRUMS,ACTION_DECBUTTON|ACTION_1,0,
MAPID_DRUMS,ACTION_INCBUTTON|ACTION_1,0,MAPID_MUTE,ACTION_ONOFFSWITCH,0,

MAPID_PAD,ACTION_DECBUTTON,0,MAPID_PAD,ACTION_INCBUTTON|ACTION_2, 0,MAPID_PAD,ACTION_INCBUTTON|ACTION_2|ACTION_1, 0,MAPID_PAD,ACTION_INCBUTTON|ACTION_2|ACTION_3, 0,MAPID_MUTE,ACTION_ONOFFSWITCH|ACTION_3,0,

MAPID_MUTE,ACTION_DECBUTTON|ACTION_3|ACTION_2|ACTION_1,0,MAPID_MUTE,ACTION_INCBUTTON|ACTION_3|ACTION_2|ACTION_1,0,MAPID_MUTE,ACTION_ONOFFSWITCH|ACTION_3|ACTION_2|ACTION_1,0,
MAPID_MUTE,ACTION_PEDAL|ACTION_3|ACTION_2|ACTION_1,0,

MAPID_VARIATION,ACTION_ONOFFSWITCH,0,MAPID_VARIATION,ACTION_ONOFFSWITCH|ACTION_1,0,MAPID_VARIATION,ACTION_ONOFFSWITCH|ACTION_2,0,MAPID_VARIATION,ACTION_DECBUTTON,0,
MAPID_VARIATION,ACTION_DECBUTTON|ACTION_3,0,MAPID_VARIATION,ACTION_INCBUTTON,0,MAPID_VARIATION,ACTION_INCBUTTON|ACTION_3,0,
MAPID_VARIATION,ACTION_DECBUTTON|ACTION_2,0,MAPID_VARIATION,ACTION_DECBUTTON|ACTION_3|ACTION_2,0,

MAPID_REVERB,ACTION_DECBUTTON,0,MAPID_REVERB,ACTION_INCBUTTON,0,MAPID_REVERB,ACTION_INCBUTTON|ACTION_2,0,MAPID_REVERB,ACTION_DECBUTTON|ACTION_2,0,

MAPID_SONGSHEET,ACTION_DECBUTTON,0,MAPID_SONGSHEET,ACTION_INCBUTTON,0,

MAPID_PAD, ACTION_ONOFFSWITCH|ACTION_2, 0,


MAPID_MISC,ACTION_INCBUTTON|ACTION_2,0,MAPID_MISC,ACTION_DECBUTTON|ACTION_2,0,
MAPID_MISC,ACTION_DECBUTTON|ACTION_3,0,MAPID_MISC,ACTION_INCBUTTON|ACTION_3,0,

0xff,0,0,0xff,0,0,0xff,0,0,
0xff,0,0,0xff,0,0,0xff,0,0,0xff,0,0,0xff,0,0,
0xff,0,0,0xff,0,0,0xff,0,0,0xff,0,0,0xff,0,0,0xff,0,0,0xff,0,0,0xff,0,0};

#ifndef BB_NO_GUI
static unsigned char		CommandKeyChanges[88/8];
static unsigned char		MouseChanges[32/8];

// For MIDI input viewer
static unsigned char *	PendingPtr;
static unsigned char *	MidiViewInPtr;
static unsigned char *	MidiViewCurrPtr;
static uint16_t			ViewNumOfLines;
static unsigned char		TestNumTicks;
static unsigned char		TestNumBeats;
static unsigned char		TestDrawBeats;
static unsigned char		MidiMsg[3];
#define MIDIVIEW_PAUSED		0x01
#define MIDIVIEW_SELECTED	0x02
static unsigned char		MidiViewFlags;
#endif
static unsigned short	ChansInUseForRobots;
static unsigned short	ChansInUseForCmds;

// 0 to 15, or 16 for "Auto", 17 for "Basic"
unsigned char				MasterMidiChan = 16;

char							BassOct = 28;

// midi note # where your controller is split into a lower
// half that plays bass/chords, and an upper half
// that plays the currently selected Solo instrument.
// Only in effect if left hand bass not "off", or
// master chan == one of the robot or human chans
unsigned char				SplitPoint = 56;

// Error msgs
static const char			NoMidiInThreadMsg[] = "Can't create MIDI In thread!";
static const char			NoController[] = "Can't open your MIDI controller!";

#endif	// NO_MIDI_IN_SUPPORT

// Assignment of actions to mouse buttons
static unsigned char		MouseAssigns[32*3] = {0xff,0,0,
MAPID_PLAY,ACTION_ONOFFSWITCH|ACTION_1,0,
MAPID_SUSTAIN,ACTION_PEDAL,0,
MAPID_TEMPO,ACTION_INCBUTTON,0,	// Mouse wheel up
MAPID_TEMPO,ACTION_DECBUTTON,0,	// Mouse wheel down
MAPID_MISC,ACTION_DECBUTTON,0,
MAPID_TRANSPOSE,ACTION_DECBUTTON,0,
MAPID_TRANSPOSE,ACTION_INCBUTTON,0,
MAPID_STYLE,ACTION_INCBUTTON|ACTION_1,0,
MAPID_STYLE,ACTION_INCBUTTON|ACTION_2,0,
MAPID_STYLE,ACTION_INCBUTTON|ACTION_3,0,
MAPID_SOLOPATCH,ACTION_ONOFFSWITCH|ACTION_2,0,
MAPID_SOLOPATCH,ACTION_DECBUTTON|ACTION_3,0,
MAPID_SOLOPATCH,ACTION_INCBUTTON|ACTION_3,0,
MAPID_SOLOPATCH,ACTION_ONOFFSWITCH|ACTION_3,0,
MAPID_BASS,ACTION_ONOFFSWITCH,0,
MAPID_PAD,ACTION_DECBUTTON,0,
MAPID_PAD,ACTION_INCBUTTON,0,
MAPID_PAD,ACTION_FADER+1,61,
MAPID_PAD,ACTION_FADER+1,16,
MAPID_VARIATION,ACTION_ONOFFSWITCH,0,
MAPID_VARIATION,ACTION_ONOFFSWITCH|ACTION_1,0,
MAPID_VARIATION,ACTION_ONOFFSWITCH|ACTION_2,0,
MAPID_VARIATION,ACTION_DECBUTTON,0,
MAPID_VARIATION,ACTION_DECBUTTON|ACTION_3,0,
MAPID_VARIATION,ACTION_INCBUTTON,0,
MAPID_VARIATION,ACTION_INCBUTTON|ACTION_3,0,
MAPID_VARIATION,ACTION_DECBUTTON|ACTION_2,0,
MAPID_VARIATION,ACTION_DECBUTTON|ACTION_3|ACTION_2,0,
MAPID_REVERB,ACTION_ONOFFSWITCH,0,
MAPID_SONGSHEET,ACTION_DECBUTTON,0,
MAPID_SONGSHEET,ACTION_INCBUTTON,0};

static ACTIONINSTANCE *	EntryList[2];
static uint32_t			EntryListSize[2];

#define ACTIONLIST_MOUSE		0
#define ACTIONLIST_PCKEY		1
#define ACTIONLIST_MIDIMSG		2
#define ACTIONLIST_MIDINOTE	3
#define ACTIONLIST_SONG			4

#ifndef BB_NO_GUI

// Choosing command assignment
unsigned char *			BytePtr;

static ACTIONINSTANCE *	SelActionEntry;
static ACTIONCAT *		SelCategory;
static ACTIONINSTANCE	Msg;
static unsigned short	ActionWidth;
static unsigned short	NumOfActions;
static unsigned char		ActionListNum;
#endif

// For drum HH pedal
unsigned char				HHvalue;

static const unsigned char	SysStatus[] = {0xfa, 0xfb, 0xfc, 0xff, 0x00};

#ifndef BB_NO_GUI
static const char	NumStr[] = "%3u";
static const char ValueStr[] = "Value:";
const char HelpStr[] = "Help";
static const char HelpSubs[] = " the mouse button\0 the computer key\0 some MIDI button\0 a note on your controller";
#endif
static const char AsnFilenames[] = "mousemap\0pckeymap\0midimap\0notemap";

#ifndef BB_NO_GUI
#ifndef NO_MIDI_IN_SUPPORT

static void * midiAssignSiphon(register void *, register unsigned char *);
static void midiViewClear(void);
static char * beginInfo(register char *);
static void midiViewPause(register unsigned char);
static void * midiViewSiphon(register void *, register unsigned char *);
static int32_t drawMidiEvts(void *, GUIAPPHANDLE);
static int32_t getClockLabel(void *, GUIAPPHANDLE);

static void ctl_set_msgtype(void);
static void ctl_set_scale(void);
static void ctl_set_range(void);
static void ctl_set_low(void);
static void ctl_set_high(void);
static void ctl_set_midichan(void);
static int32_t getDataLabel(void *, GUIAPPHANDLE);
static int32_t getMidiIdLabel(void *, GUIAPPHANDLE);
static void init_midiview(register unsigned char);
static void handleMidiView(void);
static void retToMidiMsgAsn(void);
static void update_midimsg(register unsigned char);
static void formatMsgId(register char *, register unsigned char);

static GUICTL_CHECK *	CtlrNames;

static const char DoYou[] = {'D','o',' ','y','o','u',' ','w','a','n','t',' ','t','o',' ','u','s','e',' '};
static const char MidiClockShow[] = "****";
static const char	ChanStr[] = "MIDI Channel";
static const char	ClearScreen[] = "Clear\nscreen";
static const char PgmTypes[] = "style\0songsheet\0instrument\0pad\0bass\0kit";
static const char DefCtlMsgs[] = "Tempo\0Master Volume\0Autostart\0Sustain\0Legato\0Volume Boost\0Play On/Off\0Next Variation\0Reverb On/Off\0Reverb Volume\0Transpose Up\0Transpose Down\0Panic\0<unused Control>";
static const char IndividualCtlStrs[] = "Bank select\0Volume\0Expression\0Sustain\0Legato\0";
static const char Unassigned[] = "<unassigned>";

static const char		StatStrs[] = "Note\0\
Aftertouch\0\
Controller\0\
Program\0\
Pressure\0\
Wheel\0\
System\0";

static const char CtrlStr[] = {'C','C','#',' '};
static const char CtlrNameStr[] = "Controller names";
#define STATSTR_CONTINUE	6
static const char		SysStrs[] = "Start\0Continue\0Stop\0Reset\0";
#define NUM_OF_SYS_STAT	4

static void ctl_redraw_evts(void);
static uint32_t updateMidiViewStop(register GUICTL *);

static uint32_t midiPlay(register GUICTL * ctl)
{
	play_beat(1, GUITHREADID);
	return 0;
}

static void returnToSetup(register GUICTL * ctl)
{
	midiviewDone();
	doSetupScreen();
}


// MIDI Event display
static GUI_DEF_AREA(MidiViewListCtl, drawMidiEvts) GUICFLAG_X_EXPAND|GUICFLAG_Y_EXPAND|DRAW_ON_UPDATE, .Ctl.LineNum=-1, GUI_NO_NEXT_CTL()

static GUI_DEF_PUSH(ReturnCtl, "Return to\nSetup") 0, .Ctl.Ptr=returnToSetup, .NumOfLabels=1, GUI_NEXT_CTL(MidiViewListCtl)

static GUI_DEF_PUSH(ClearScreenCtl, ClearScreen) 0, .Ctl.LineNum=-1, .Ctl.Ptr=midiViewClear, .NumOfLabels=1, GUI_NEXT_CTL(ReturnCtl)

static GUI_DEF_CHECK(CtrlNamesCtl, CtlrNameStr) DRAW_ON_UPDATE, .Ctl.Ptr=ctl_redraw_evts, .NumOfLabels=1, GUI_NEXT_CTL(ClearScreenCtl)

static GUI_DEF_LABEL_CMD(ClockDspCtl, getClockLabel) GUICFLAG_NOPADDING|GUICFLAG_LEFTTEXT, .NumOfLabels=1, GUI_NEXT_CTL(CtrlNamesCtl)

static GUI_DEF_LABEL(ClockLabelCtl, "Clock:") 0, .NumOfLabels=1, GUI_NEXT_CTL(ClockDspCtl)

static GUICTLFUNCS PlayFuncs = {&updateMidiViewStop, &midiPlay};
static GUI_DEF_PUSH_CMD(PlayCtl, play_button_label) GUICFLAG_NO_HIGHLIGHT, .Ctl.Ptr=&PlayFuncs, .NumOfLabels=1, GUI_NEXT_CTL(ClockLabelCtl)


// ===========================

static GUI_DEF_AREA(MidiAsnListCtl, drawMidiEvts) GUICFLAG_X_EXPAND|GUICFLAG_Y_EXPAND, .Ctl.LineNum=-1, GUI_NO_NEXT_CTL()

static GUI_DEF_PUSH_CMD(SetHighCtl, getDataLabel) GUICFLAG_NOPADDING, .Ctl.Ptr=ctl_set_high, .NumOfLabels=1, GUI_NEXT_CTL(MidiAsnListCtl)

static GUI_DEF_LABEL(HighTextCtl, "High:") 0, .NumOfLabels=1, GUI_NEXT_CTL(SetHighCtl)

static GUI_DEF_PUSH_CMD(SetLowCtl, getDataLabel) GUICFLAG_NOPADDING, .Ctl.Ptr=ctl_set_low, .NumOfLabels=1, GUI_NEXT_CTL(HighTextCtl)

static GUI_DEF_LABEL(LowTextCtl, "Low:") 0, .NumOfLabels=1, .Ctl.LineNum=-1, GUI_NEXT_CTL(SetLowCtl)

static GUI_DEF_CHECK(CtrlNamesCtl2, CtlrNameStr) 0, .Ctl.Ptr=ctl_redraw_evts, .NumOfLabels=1, GUI_NEXT_CTL(LowTextCtl)

static GUI_DEF_CHECK(FullSliderCtl, "Full motion slider") 0, .Ctl.Ptr=ctl_set_scale, .NumOfLabels=1, GUI_NEXT_CTL(CtrlNamesCtl2)

static GUI_DEF_CHECK(RangeLimitCtl, "Range limit") 0, .Ctl.Ptr=ctl_set_range, .NumOfLabels=1, .Ctl.LineNum=-1, GUI_NEXT_CTL(FullSliderCtl)

static GUI_DEF_ARROWS(MidiChanCtl, 0, ChanStr) GUICFLAG_NOSTRINGS, .Ctl.Ptr=ctl_set_midichan, .Range.Low=1, .Range.High=16,  GUI_NEXT_CTL(RangeLimitCtl)

static GUI_DEF_PUSH_CMD(MidiIdCtl, getMidiIdLabel) 0, .Ctl.Ptr=ctl_set_low, .NumOfLabels=1, GUI_NEXT_CTL(MidiChanCtl)

#define SYS_RELTIME_OFFSET	5
#define SYS_RELTIME	0x0A
static GUI_DEF_ARROWS(MidiStatusCtl, &StatStrs[5], "Type") 0, .Ctl.Ptr=ctl_set_msgtype, .Range.High=5, GUI_NEXT_CTL(MidiIdCtl)





static void ctl_redraw_evts(void)
{
	ctl_update_full_ctl(MidiInSoundDev.SiphonFunc == midiAssignSiphon ? &MidiAsnListCtl.Ctl : &MidiViewListCtl.Ctl);
}

#endif


static void common_gui(void);
static void select_first_cat(void);
static ACTIONINSTANCE * getExistingAsn(register unsigned char, register unsigned char);
static void format_asn_desc(void);
static unsigned char alreadyAssigned(register ACTIONINSTANCE *);

#endif // NO_GUI






static void initActionsList(void)
{
	EntryList[0] = 0;
	EntryListSize[0] = 0;
#ifndef BB_NO_GUI
	memset(MouseChanges, 0, sizeof(MouseChanges));
#endif
#ifndef NO_MIDI_IN_SUPPORT
	EntryList[1] = 0;
	EntryListSize[1] = 0;
#ifndef BB_NO_GUI
	memset(CommandKeyChanges, 0, sizeof(CommandKeyChanges));
#endif
#endif
}




/**************** initMidiCtlrVars() ****************
 * Called at program start to init global vars.
 */

void initMidiCtlrVars(void)
{
	endCmdMode();

#ifndef BB_NO_GUI
	initActionsList();

	select_first_cat();
#endif

#ifndef NO_MIDI_IN_SUPPORT
//	MidiInThread = 0;
	CmdSwitchNote = 0x80|21;	// No Command Note set
#endif
}





/******************* freeActionAssigns() *****************
 * Frees the 4 ACTIONINSTANCE lists. Called when app
 * is terminating.
 */

void freeActionAssigns(void)
{
	// Actually, the mouse and MIDI note lists are a
	// non-allocated array. Only MIDI cmd and PC key
	// are allocated lists
	if (EntryList[0]) free(EntryList[0]);
	if (EntryList[1]) free(EntryList[1]);
	initActionsList();
}










#ifndef BB_NO_GUI

/***************** makeHelpStr() ****************
 * Formats a help description (in TempBuffer) about
 * the currently selected action.
 */

int makeAsnHelpStr(void)
{
	register const char *	from;

	{
	register const char *	src;
	register unsigned char	total, flag;

	if (!(from = SelCategory->HelpStrs)) goto com;
	while (*from++);
	src = SelCategory->Desc;
	flag = 1;

again:
	total = (unsigned char)(*src++);
	if (src != &MuteStrs[1]) total &= 0x0F;
	while (total--)
	{
		if ((unsigned char)(*src++) == Msg.Action) goto found;
		while (*from++);
	}

	if (flag && (SelCategory->Properties & ACTIONPROP_COMMON))
	{
com:	from = &CommonPatchHelp[0];
		src = &CommonPatchStrs[0];
		flag = 0;
		goto again;
	}

	*TempBuffer = 0;
	return 0;
	}

found:
	{
	register char *			to;
	register unsigned char	count;

	to = (char *)TempBuffer;
	while ((count = (unsigned char)*from++))
	{
		register const char *	insert;

		if (count < ' ')
		{
			insert = SingleSubs;
			if (!(--count))
				insert = SelCategory->HelpStrs ? SelCategory->HelpStrs : getMusicianName(SelCategory->RobotNum);
			else while (--count)
			{
				while (*insert++);
			}
			goto copy;
		}
		if (count == '@')
		{
			count = *from++ - '0';
			if (*from >= '0' && *from <= '9')
			{
				count *= 10;
				count += (*from++ - '0');
			}

			insert = &HelpSubs[0];
			count = ActionListNum;
			while (count--)
			{
				while (*insert++);
			}

copy:		while ((*to++ = *insert++))
			;
			to--;
		}
		else
			*to++ = (char)count;
	}
	*to++ = '.';
	*to = 0;
	}

	return 1;
}

/******************* allocEntry() *****************
 * Allocates room for one more ACTIONINSTANCE in the
 * specified list.
 *
 * listNum = ACTIONLIST_MIDIMSG for MIDI msgs,
 * ACTIONLIST_PCKEY for PC key.
 */

static ACTIONINSTANCE * allocEntry(register unsigned char listNum)
{
	register unsigned char *	entry;
	register uint32_t				size;

	// We allocate blocks of 20 ACTIONINSTANCEs at a time, to avoid having
	// to realloc the array too often. Since the user typically configures
	// the "Setup -> Commands" once only, this potential waste of mem is
	// negligible
	listNum -= ACTIONLIST_PCKEY;
	size = EntryListSize[listNum];
	if (!(entry = (unsigned char *)EntryList[listNum]) || !(size % (sizeof(ACTIONINSTANCE) * 20)))
	{
		if (!(entry = malloc(size + (sizeof(ACTIONINSTANCE) * 20))))
			show_msgbox(&NoMemStr[0]);
		else
		{
			if (EntryList[listNum])
			{
				memcpy(entry, EntryList[listNum], size);
				free(EntryList[listNum]);
			}

			EntryList[listNum] = (ACTIONINSTANCE *)entry;
		}
	}

	if (entry)
	{
		entry += size;
		EntryListSize[listNum] += sizeof(ACTIONINSTANCE);
	}
	return (ACTIONINSTANCE *)entry;
}





/******************* deleteEntry() *****************
 * Deletes the specified ACTIONINSTANCE from the
 * current list.
 */

static void deleteEntry(register ACTIONINSTANCE * entry)
{
	register uint32_t		size, listNum;

	listNum = ActionListNum - ACTIONLIST_PCKEY;

	if ((char *)entry >= (char *)EntryList[listNum] && (char *)entry < (char *)EntryList[listNum] + EntryListSize[listNum])
	{
		EntryListSize[listNum] -= sizeof(ACTIONINSTANCE);
		if ((size = EntryListSize[listNum]))
		{
			memmove(entry, entry + 1, size - ((char *)entry - (char *)EntryList[listNum]));
			if (!(size % (sizeof(ACTIONINSTANCE) * 20)))
			{
				if (!(entry = malloc(size + (sizeof(ACTIONINSTANCE) * 20))))
					show_msgbox(&NoMemStr[0]);
				else
				{
					if (EntryList[listNum])
					{
						memcpy(entry, EntryList[listNum], size);
						free(EntryList[listNum]);
					}

					EntryList[listNum] = (ACTIONINSTANCE *)entry;
				}
			}
		}
	}
}

static void markChanged(ACTIONINSTANCE * entry)
{
	register unsigned char *	start;
	register unsigned char *	bits;
	register uint32_t				index;

	start = &MouseAssigns[0];
	bits = &MouseChanges[0];
#ifndef NO_MIDI_IN_SUPPORT
	if ((unsigned char *)entry < start || (unsigned char *)entry >= &start[32*3])
	{
		start = &CommandKeyAssigns[0];
		bits = &CommandKeyChanges[0];
	}
#endif
	index = ((unsigned char *)entry - start) / 3;
	bits += (index / 8);
	*bits |= (0x01 << (index % 8));
}

#ifndef NO_MIDI_IN_SUPPORT
static void * midiClearNotesSiphon(register void * sigHandle, register unsigned char * msg)
{
	if (msg[0] >= 0x90 && msg[0] <= 0x9F && msg[2])
	{
		register unsigned char	note, cmd;

		note = msg[1];
		cmd = CmdSwitchNote & 0x7f;
		if (note == cmd)
		{
#ifdef DEBUG_GUIWINSIGNAL
			GuiWinSignal(GuiApp, sigHandle, SIGNALMAIN_NOTEASSIGN, "midiClearNotesSiphon");
#else
			GuiWinSignal(GuiApp, sigHandle, SIGNALMAIN_NOTEASSIGN);
#endif
			return 0;
		}
		if (note > cmd && note < cmd + 88)
		{
			register ACTIONINSTANCE *	entry;

			entry = (ACTIONINSTANCE *)&CommandKeyAssigns[((note - cmd) - 1) * 3];
			entry->CatIndex = 0xFF;
			markChanged(entry);
			SaveConfigFlag |= SAVECONFIG_NOTEMAP;
		}
	}
	return (void *)-1;
}

void endClearNote(void)
{
	setMidiInSiphon(&midiClearNotesSiphon, 0);
	resetActionsList(getActionsList());
	enterSetupScreen();
}

static void note_mouse_handler(void)
{
	switch (GuiMsgAction(GuiApp->Command))
	{
		case GUIMSG_ACTION_SIGNAL:
			if (!(GuiApp->Signal & SIGNALMAIN_NOTEASSIGN)) break;
		case GUIMSG_ACTION_CLICK:
		case GUIMSG_ACTION_ESC:
		case GUIMSG_ACTION_RETURN:
			endClearNote();
	}
}

#endif // MIDI_IN

void eraseSelAction(void)
{
	register ACTIONINSTANCE *	entry;

#ifndef NO_MIDI_IN_SUPPORT
	if (ActionListNum == ACTIONLIST_MIDINOTE)
	{
		{
		register GUIBANNER *	hdr;

		hdr = (GUIBANNER *)&GuiApp->WinInfo.Banner;
		hdr->Text = "Press each note on your controller that you wish to clear of any assignment. Click Ok, or press the switch note when done.";
		hdr->Color = GUICOLOR_PURPLE;
		hdr->Options = GUIDRAW_Y_CENTER;
		}

		GuiApp->SelectedSubCtl = GUIBTN_OK;
		GuiApp->WinInfo.ControlsList = 0;
		GuiApp->WinInfo.Options = GUIWIN_OPT_CUSTOM_DRAWING|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;
		GuiApp->WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW;
		GuiMsgFunc = &note_mouse_handler;
		init_setup_panel(GUI_WIN_SET_CONTROLS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_BANNER_COLOR|GUI_WIN_SET_BANNER_TEXT|GUI_WIN_SET_BANNER_OPTIONS|GUI_WIN_SET_FOCUS);

		setMidiInSiphon(&midiClearNotesSiphon, 1);
	}
	else
#endif

	if ((entry = getExistingAsn(Msg.CatIndex, Msg.Action)))
	{
		if (ActionListNum == ACTIONLIST_MOUSE)
		{
			entry->CatIndex = 0xFF;
			markChanged(entry);
		}
		else
			deleteEntry(entry);

		// Indicate this list must be saved to disk, sometime before
		// the app terminates
		SaveConfigFlag |= (0x01 << ActionListNum);
		resetActionsList(getActionsList());
	}

	clearMainWindow();
}




/********************** copy_8() *********************
 * Analyzes by groups of 8 assignments, and whichever
 * ones have been altered by the enduser are copied to the
 * save buffer.
 */

static unsigned char * copy_8(register unsigned char * buffer, register unsigned char * entry, register unsigned char * bits, unsigned char count)
{
	register unsigned char	index, mask;
	unsigned char				unassigned;

	unassigned = index = 0;
	while (index < count)
	{
		if (!(index & 0x07)) mask = *bits++;
		if (unassigned)
		{
			if (entry[0] == 0xFF)
			{
				unassigned++;
				mask &= 0xFE;
			}
			else
			{
				*buffer++ = unassigned;
				unassigned = 0;
			}
		}

		if (mask & 0x01)
		{
			// Store index
			*buffer++ = index;

			// If unassigned (0xff), then we need store only that 1 byte.
			// Otherwise, we convert the category index to its id, and then the
			// action mask and possibly value follow for 3 bytes more. Total 4 bytes at most
			if (entry[0] == 0xFF)
			{
				*buffer++ = 0xFF;
				unassigned++;
			}
			else
			{
				memcpy(buffer, entry, 3);
				buffer[0] = ActionCategory[entry[0]].Properties & ACTIONPROP_ID_MASK;
				buffer += (entry[1] >= ACTION_FADER) ? 3 : 2;
			}
		}

		mask >>= 1;
		entry += 3;
		index++;
	}

	if (unassigned) *buffer++ = unassigned;

	return buffer;
}





/******************* saveCmdAssigns() *****************
 * Saves the 4 ACTIONINSTANCE lists to their config
 * files on disk, if the user has changed them.
 */

 void saveCmdAssigns(void)
{
	if (SaveConfigFlag & (SAVECONFIG_KEYMAP|SAVECONFIG_MIDIMAP|SAVECONFIG_MOUSEMAP|SAVECONFIG_NOTEMAP))
	{
		register const char *		fn;
		register unsigned char		i;

		fn = &AsnFilenames[0];
#ifndef NO_MIDI_IN_SUPPORT
		for (i=0; i < 4; i++)
#else
		for (i=0; i < 2; i++)
#endif
		{
			if ((SaveConfigFlag & (0x01 << i)))
			{
				register int		fh;
				uint32_t				size;
				register unsigned char *	ptr;

				ptr = TempBuffer;

#ifndef NO_MIDI_IN_SUPPORT
				// Command notes use the CommandKeyAssigns[] array
				if (i == ACTIONLIST_MIDINOTE)
				{
					if (CmdSwitchNote < 128)
					{
						size = 128 - CmdSwitchNote;
						if (size > 88) size = 88;
						ptr = copy_8(ptr, &CommandKeyAssigns[0], &CommandKeyChanges[0], size);
					}
				}
				else
#endif
				// Mouse uses the MouseAssigns[] array
				if (!i) // ACTIONLIST_MOUSE
					ptr = copy_8(ptr, &MouseAssigns[0], &MouseChanges[0], 32);
				// PC key, and midi messages (other than note on-off) use their own
				// linked lists of ACTIONINSTANCE structs. We write them out in flat
				// format (in TempBuffer)
				else
				{
					register ACTIONINSTANCE *	entry;

					size = EntryListSize[i - ACTIONLIST_PCKEY];

					// Make a temp copy and store the ACTIONCAT MAPID # in LastValue
					memcpy(TempBuffer, EntryList[i - ACTIONLIST_PCKEY], size);
					entry = (ACTIONINSTANCE *)TempBuffer;
					do
					{
						entry->LastValue = ActionCategory[entry->CatIndex].Properties & ACTIONPROP_ID_MASK;
					} while (++entry < (ACTIONINSTANCE *)(TempBuffer + size));
					ptr = (unsigned char *)entry;
				}

				// If no assigns, del the disk file
				if (ptr == TempBuffer) goto del;

				// Create the file
				if ((fh = create_config_file(fn)) == -1)
				{
err:				show_msgbox(fn);
					format_file_err((char *)&GuiBuffer[0], size, 2);
del:				unlink(fn);
				}
				else
				{
					size = write(fh, TempBuffer, (ptr - TempBuffer));
					close(fh);
					if (size != (ptr - TempBuffer)) goto err;

					// Indicate this list is now saved to disk
					SaveConfigFlag &= ~(0x01 << i);
				}
			}

			while (*fn++);
		}
	}
}

#endif // NO_GUI




static ACTIONCAT * getActionCatById(register unsigned char id)
{
	register ACTIONCAT *	actionCat;

	actionCat = &ActionCategory[0];
	do
	{
		if ((actionCat->Properties & ACTIONPROP_ID_MASK) == id) return actionCat;
	} while (++actionCat < &ActionCategory[NUM_OF_ACTIONCATS]);
	return 0;
}

unsigned char indexToMapId(unsigned char categoryIndex)
{
	if (categoryIndex < NUM_OF_ACTIONCATS)
		return ActionCategory[categoryIndex].Properties & ACTIONPROP_ID_MASK;
	return 0xff;
}
unsigned char mapidToIndex(unsigned char mapId)
{
	register ACTIONCAT *		catPtr;

	if ((catPtr = getActionCatById(mapId)))
		return (catPtr - &ActionCategory[0]);

	return 0xff;
}




#if !defined(NO_MIDI_IN_SUPPORT) && !defined(BB_NO_GUI)

const char * getCmdKeyStr(void)
{
	return &DescBuf[0];
}
#endif


static uint16_t chanUsedMask(void)
{
	register uint16_t				chanused;
	register ACTIONINSTANCE *	entry;

	chanused = 0;
	if ((entry = EntryList[1]))
	{
		register unsigned char *	end;

		end = (unsigned char *)entry + EntryListSize[1];
		while ((unsigned char *)entry < end)
		{
			if (entry->Midi.Status < 0xF0) chanused |= (0x0001 << (entry->Midi.Status & 0x0F));
			entry++;
		}
	}

	return chanused;
}

/******************* loadCmdAssigns() *****************
 * Loads the 4 ACTIONINSTANCE lists (MIDI cmds, MIDI notes,
 * mouse, PC keys) from their config files on disk, if they exist.
 *
 * Called by Load thread.
 */

void loadCmdAssigns(char * path, uint32_t len)
{
	register const char *		fn;
	register unsigned char		i;

	fn = &AsnFilenames[0];
	i = 0;

	do
	{
		register unsigned char *		end;

		// Open the file if it exists
		strcpy(&path[len], fn);

		end = TempBuffer + load_text_file(path, 2|FILEFLAG_NOEXIST|FILEFLAG_NO_NUL);
		if (end > TempBuffer)
		{
			// Transfer settings to globals. Also check file integrity
			// since it's a binary format
			if (!i || i == ACTIONLIST_MIDINOTE)
			{
				register unsigned char *	from;
				register unsigned char *	to;

				from = TempBuffer;
				do
				{
					ACTIONCAT *		category;
					register unsigned char	count;

					if (end - from < 2) goto corrupt;

					// Check the index # is legal
#ifndef NO_MIDI_IN_SUPPORT
					if (i)
					{
						if (from[0] >= 88) goto corrupt;
						to = &CommandKeyAssigns[0];
					}
					else
#endif
					{
						if (from[0] >= 32) goto corrupt;
						to = &MouseAssigns[0];
					}

					// Get the entry
					to += (*from++ * 3);

					// If unassigned, then it's just the one 0xff byte
					if (from[0] == 0xff)
					{
#ifndef BB_NO_GUI
						markChanged((ACTIONINSTANCE *)to);
#endif
						count = from[1];
						do
						{
							*to = 0xff;
							to += 3;
						} while (--count);
						count = 2;
					}
					else
					{
						count = (from[1] >= ACTION_FADER) ? 3 : 2;
						if (end - from < count) goto corrupt;

						if ((category = getActionCatById(from[0])))
						{
							from[0] = (category - &ActionCategory[0]);
							if (memcmp(to, from, count))
							{
								memcpy(to, from, count);
#ifndef BB_NO_GUI
								markChanged((ACTIONINSTANCE *)to);
#endif
							}
						}
					}
					from += count;

				} while (from < end);
			}
			else
			{
				if ((end - TempBuffer) % sizeof(ACTIONINSTANCE))
				{
corrupt:			sprintf((char *)TempBuffer, "%s is corrupt.", fn);
					setErrorStr((char *)TempBuffer);
				}
				else
				{
					// Resolve the "Id" numbers to 0-based "Index". Get rid of any
					// obsolete actions
					{
					register ACTIONINSTANCE *	entry;
					register ACTIONINSTANCE *	end2;

					end2 = (ACTIONINSTANCE *)end;
					end = TempBuffer;
					entry = (ACTIONINSTANCE *)end;
					do
					{
						ACTIONCAT *		category;

						if ((category = getActionCatById(entry->LastValue)))
						{
							entry->LastValue = 0;
							entry->CatIndex = category - &ActionCategory[0];
							memcpy(end, entry, sizeof(ACTIONINSTANCE));
							end += sizeof(ACTIONINSTANCE);
						}
					} while (++entry < end2);
					}

					// Round up to 20 entries. We keep this extra buffering
					// around to minimize mem allocs for when user adds more
					// assigns
					{
					register uint32_t		blocks, listNum, size;

					size = (end - TempBuffer);
					listNum = i - ACTIONLIST_PCKEY;
					EntryListSize[listNum] = size;
					blocks = size / sizeof(ACTIONINSTANCE);
					size = blocks / 20;
					if (blocks % 20) size++;
					if (!(EntryList[listNum] = malloc(size * (sizeof(ACTIONINSTANCE) * 20))))
						setErrorStr(&NoMemStr[0]);
					else
						memcpy(EntryList[listNum], TempBuffer, EntryListSize[listNum]);
					}
				}
			}
		}

		while (*fn++);
#ifndef NO_MIDI_IN_SUPPORT
	} while (++i < 4);
#else
	} while (++i < 2);
#endif
	// Resolve the "Id" numbers to 0-based "Index". Get rid of any
	// obsolete actions
	{
	register unsigned char *	cmdKey;
	register unsigned char *	endptr;

	cmdKey = &MouseAssigns[0];
	endptr = &cmdKey[32*3];
#ifndef NO_MIDI_IN_SUPPORT
repeat:
#endif
	do
	{
		ACTIONCAT *		category;

		if ((category = getActionCatById(cmdKey[0])))
			cmdKey[0] = category - &ActionCategory[0];
		else
			cmdKey[0] = 0xFF;
		cmdKey += 3;
	} while (cmdKey < endptr);

#ifndef NO_MIDI_IN_SUPPORT
	if (endptr == &MouseAssigns[32 * 3])
	{
		cmdKey = &CommandKeyAssigns[0];
		endptr = &cmdKey[88*3];
		goto repeat;
	}
#endif
	}

	ChansInUseForCmds = chanUsedMask();
}



#ifndef BB_NO_GUI

/********************* makeCmdStr() ****************
 * Formats a printable string of the category and
 * action name.
 */

static char * makeCmdStr(ACTIONCAT * category, char * dest, register unsigned char action)
{
	register const char *	src;
	register const char *	labels;
	unsigned char				total;

	src = category->HelpStrs ? category->HelpStrs : getMusicianName(category->RobotNum);
	if (src != &MiscHelp[0])
	{
		while ((*dest++ = *src++));
		dest[-1] = ' ';
	}

	action &= ~(ACTION_RANGELIMIT|ACTION_SCALE);
	src = category->Desc;
again:
	total = (unsigned char)(*src++);
	if (src != &MuteStrs[1]) total &= 0x0F;
	labels = src + total;
	while (total--)
	{
		if ((unsigned char)(*src++) == action)
		{
			while ((*dest++ = (char)(*labels++)));
			dest--;
			goto out;
		}

		while (*labels++);
	}

	if (category && (category->Properties & ACTIONPROP_COMMON))
	{
		src = &CommonPatchStrs[0];
		category = 0;
		goto again;
	}

	*dest = 0;
out:
	return dest;
}

char * makeSongCmdStr(unsigned char * ptr, char * dest)
{
	return makeCmdStr(&ActionCategory[ptr[0]], dest, ptr[1]);
}





#ifndef NO_SONGSHEET_SUPPORT
static void retToSongActionAsn(void);
#endif
#ifndef NO_MIDI_IN_SUPPORT
static void retToMidiNoteAsn(void);
#endif
static void retToMouseAsn(void);

static uint32_t ctl_set_action_val(register GUICTL * ctl)
{
	// A fader value for a Note cmd or Mouse btn cmd can be 0 to 255
	if (!doNumeric(0, 0, 255) && GuiApp->NumpadValue <= 255) Msg.LastValue = (unsigned char)GuiApp->NumpadValue;

#if !defined(NO_SONGSHEET_SUPPORT) || !defined(NO_MIDI_IN_SUPPORT)
	if (ActionListNum)
	{
#ifndef NO_MIDI_IN_SUPPORT
		if (ActionListNum != ACTIONLIST_SONG)
			retToMidiNoteAsn();
#ifndef NO_SONGSHEET_SUPPORT
		else
#endif
#endif
#ifndef NO_SONGSHEET_SUPPORT
		{
			GuiApp->WinInfo.Options = GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;
			retToSongActionAsn();
		}
#endif
	}
	else
#endif
		retToMouseAsn();

	return 0;
}

static int32_t getValueLabel(void * appdata, GUIAPPHANDLE app)
{
	register unsigned char labelNum;

	if (GuiApp->Command & GUICMD_GET_STR_WIDTH)
	{
		labelNum = 127;
		goto wide;
	}

	if (GuiApp->Command & GUICMD_GET_STR)
	{
		labelNum = Msg.LastValue;
wide:	sprintf((char *)GuiApp->Buffer, &NumStr[0], labelNum);
	}

	return 0;
}





/**************** chooseActionsList() ****************
 * Sets which action list is currently displayed
 * and edited in "Setup -> Commands" (ie, actions
 * for midi, mouse, or PC keys).
 *
 * listNum = ACTIONLIST_MOUSE for mouse btn,
 * ACTIONLIST_PCKEY for Pc keyboard, ACTIONLIST_MIDIMSG
 * for a non-note Midi evt. ACTIONLIST_MIDINOTE for a
 * "Command Note Mode" behavior.
 *
 * Sets "NumOfActions", "ActionListNum", and
 * "SelCategory" globals.
 */

void chooseActionsList(register unsigned char listNum)
{
	register ACTIONCAT *		category;
	register unsigned char	total;

	// Save which list we're configuring (Mouse=0, Pc Key=1, Midi Ctrl=2, MIDI note=3)
	ActionListNum = listNum;

	// Count how many actions this list offers (count category headings too)
	SelCategory = category = &ActionCategory[0];

	NumOfActions = listNum != ACTIONLIST_SONG ? NUM_OF_ACTIONCATS : NUM_OF_ACTIONCATS - 2;
	do
	{
		total = (category->Properties & ACTIONPROP_ID_MASK);
		if (listNum != ACTIONLIST_SONG || (total != MAPID_MIDICHORD && total != MAPID_SONGSHEET))
		{
			total = *((unsigned char *)category->Desc);
			if (category->Desc != &MuteStrs[0])
			{
				if (listNum == ACTIONLIST_PCKEY) total >>= 4;
				total &= 0x0f;
			}

			NumOfActions += total;
			if (category->Properties & ACTIONPROP_COMMON)
			{
				total = CommonPatchStrs[0];
				if (listNum == ACTIONLIST_PCKEY) total >>= 4;
				total &= 0x0f;
				NumOfActions += total;
			}
		}
	} while (++category < &ActionCategory[NUM_OF_ACTIONCATS]);
}





static void storeEntry(void)
{
	memcpy(SelActionEntry, &Msg, sizeof(ACTIONINSTANCE));

	// If Tempo->BPM, scale it for PC Key or MIDI Msg
	if (Msg.CatIndex == MAPID_TEMPO && Msg.Action == ACTION_FADER) Msg.Action |= ACTION_SCALE;

	// Mark this list for saving at app terminate
	SaveConfigFlag |= (0x01 << ActionListNum);
}

















// ============================
// User assignment of some BackupBand action to
// a specific Midi message (other than note On/Off).
// ============================

#ifndef NO_MIDI_IN_SUPPORT

static int32_t realtimeDrawFunc(void * appdata, GUIAPPHANDLE app)
{
	register const char *	str;

	if (GuiApp->Command & (GUICMD_DRAW|GUICMD_RESIZE))
	{
		str = &SysStrs[0];
		do
		{
			if (GuiListDrawItem(app, str)) break;
			while (*str++);
		} while (str[0]);

	}

	return 0;
}

static void sysGui_handler(void)
{
	if (GuiMsgIsPresetClick(GuiApp->Command))
	{
		if (GuiApp->SelectedSubCtl == GUIBTN_OK && ListGuiCtls.List.CurrItemNum != (uint16_t)-1)
			*BytePtr = SysStatus[ListGuiCtls.List.CurrItemNum];

		retToMidiMsgAsn();
	}
}

static void doSys(void)
{
	GuiMsgFunc = &sysGui_handler;
	bannerCopyTo( "Pick the desired MIDI message", 0);
	bannerShow(GUICOLOR_GOLD);

	doPickItemDlg();
	ListGuiCtls.List.ColumnWidth = GuiTextWidth(GuiApp, MainWin, &SysStrs[STATSTR_CONTINUE]);
	ListGuiCtls.List.NumOfItems = NUM_OF_SYS_STAT;
	ListGuiCtls.Ctl.CmdFunc = realtimeDrawFunc;
}





static const char * getSysLabel(register unsigned char status)
{
	register const char *		ptr;
	register const unsigned char *	i;

	i = SysStatus;
	ptr = &SysStrs[0];

	while (*i && *i != status)
	{
		while (*ptr++);
		i++;
	}

	return ptr;
}

static const char * get_status_str(register unsigned char stat)
{
	register const char *	ptr;

	ptr = &StatStrs[0];
	if (stat < 0x90) stat += 16;
	stat = (stat >> 4) - 9;
	while (stat--)
	{
		while (*ptr++);
	}
	return ptr;
}


static void assign_midi_low(void)
{
	register GUICTL *		ctl;

	// If Range Limit, then 1st MIDI data is the low (PGM or PRESS value) limit. Otherwise, 1st MIDI
	// data is the Id # (Aft note #, Ctlr #)
	Msg.Midi.Low = MidiMsg[1];

	ctl = &SetLowCtl.Ctl;
	if (ctl->Flags & GUICFLAG_HIDE)
	{
		ctl = &MidiIdCtl.Ctl;

		// NOTE: Leave MidiViewFlags MIDIVIEW_SELECTED set if range limit enabled
		MidiViewFlags &= ~MIDIVIEW_SELECTED;
	}

	if (!(ctl->Flags & GUICFLAG_HIDE))
		GuiCtlUpdate(GuiApp, MainWin, ctl, GUIUPDATE_VALUE | GUIUPDATE_SHOW);
}

/******************* ctl_set_low() *****************
 * Called when user changes the "Low" limit. This is
 * applicable only for an "Action" id OR'd with
 * ACTION_RANGELIMIT, or realtime pedal.
 *
 * Also called when user changes the "MIDI message id". This is
 * applicable only to aftertouch and controller msgs.
 */

static void storeMsgVal(void)
{
	if (!doNumeric("Enter value", 0, 127) && GuiApp->NumpadValue < 128) *BytePtr = (unsigned char)GuiApp->NumpadValue;
}

static void ctl_set_low(void)
{
	midiViewPause(1);
	BytePtr = &Msg.Midi.Low;
	if (Msg.Midi.Status >= 0xF0)
		doSys();
	else
	{
		storeMsgVal();
		midiViewPause(0);
	}

	MidiViewFlags &= ~MIDIVIEW_SELECTED;
}

static void show_or_hide(register GUICTL * ctl, register uint32_t flag)
{
	GuiCtlUpdate(GuiApp, MainWin, ctl, flag);
}

static void show_midi_low_high(void)
{
	register uint32_t			flags;
	register unsigned char status;

	status = Msg.Midi.Status;

	// "High" and "Low" are shown only if "Range Limit" is applicable, or if Realtime by pedal
	flags = GUIUPDATE_HIDE;
	if (status >= 0xF0)
	{
		// For PEDAL, 2 realtime can be entered for the two states
		if ((Msg.Action & 0x03) == ACTION_PEDAL) goto ped;
	}

	// Only aft/controller use the midi Id. Also System, if no pedal
	show_or_hide(&MidiIdCtl.Ctl, (status < 0xC0 || status >= 0xF0 ? GUIUPDATE_SHOW : GUIUPDATE_HIDE));

	// Only Pgm Change or Chan Pressure msg use range limit
	if (status >= 0xC0 && status <= 0xDF)
ped:	flags = GUIUPDATE_SHOW;
	show_or_hide(&RangeLimitCtl.Ctl, flags);

	// Show Low/High only if "Range Limit" is applicable _and_ checked
	if (!flags && !(Msg.Action & ACTION_RANGELIMIT)) flags = GUIUPDATE_HIDE;
	show_or_hide(&SetHighCtl.Ctl, flags);
	show_or_hide(&HighTextCtl.Ctl, flags);
	show_or_hide(&SetLowCtl.Ctl, flags);
	show_or_hide(&LowTextCtl.Ctl, flags);
}

static void show_midictls(void)
{
	register unsigned char status;

	status = Msg.Midi.Status;

	// "Controller names" is shown only if a Controller
	show_or_hide(&CtrlNamesCtl2.Ctl, (status & 0xF0) == 0xB0 ? GUIUPDATE_SHOW : GUIUPDATE_HIDE);

	// "High" and "Low" are shown only if "Range Limit" is applicable, or if Realtime by pedal
	show_midi_low_high();

	// Realtime don't have a chan
	show_or_hide(&MidiChanCtl.Ctl, (status == 0xF0) ? GUIUPDATE_HIDE : GUIUPDATE_SHOW);
}

static void ctl_update_scale(void)
{
	FullSliderCtl.SelectMask = (Msg.Action & ACTION_SCALE) ? 1 : 0;
//	ctl_update_full_ctl(&FullSliderCtl.Ctl);
}

static void ctl_set_scale(void)
{
	Msg.Action ^= ACTION_SCALE;
	ctl_update_scale();
}

/*************** initMidiHighLow() ******************
 * Initializes the Low/High fields of a Program Change
 * or Chan Pressure. Should be called after show_midi_low_high().
 */

static void initMidiHighLow(void)
{
	if (Msg.Midi.Status < 0xF0)
	{
		if (Msg.Midi.Low & 0x80) Msg.Midi.Low = 0;
		if (Msg.Midi.High & 0x80 && (Msg.Action & ACTION_RANGELIMIT)) Msg.Midi.High = 127;
	}
	else
	{
		if (!(Msg.Midi.Low & 0x80)) Msg.Midi.Low = 0xFA;
		if (!(Msg.Midi.High & 0x80) && (Msg.Action & ACTION_RANGELIMIT)) Msg.Midi.Low = 0xFC;
	}
}

static void ctl_update_range(void)
{
	RangeLimitCtl.SelectMask = (Msg.Action & ACTION_RANGELIMIT) ? 1 : 0;
//	ctl_update_full_ctl(&RangeLimitCtl.Ctl);
}

static void ctl_set_range(void)
{
	Msg.Action ^= ACTION_RANGELIMIT;
	show_midi_low_high();
	initMidiHighLow();
}

static void update_midimsg(register unsigned char status)
{
	// Set MIDI chan if applicable, and changed
	GuiApp->ArrowsValue = status & 0x0F;
	if (status < 0xF0 && GuiApp->ArrowsValue != MidiChanCtl.Value)
	{
		GuiApp->SelectedCtl = &MidiChanCtl.Ctl;
		GuiCtlSetValue(GuiApp, GUICVALUE_NEW_VALUE);
	}

	// Set Type (status) if changed
	Msg.Midi.Status = status;
	GuiApp->ArrowsValue = (status >> 4) - SYS_RELTIME;
	if (MidiStatusCtl.Value != GuiApp->ArrowsValue)
	{
		GuiApp->SelectedCtl = &MidiStatusCtl.Ctl;
		GuiCtlSetValue(GuiApp, GUICVALUE_NEW_VALUE);

		// If user clicked on an item in the event list, delay this
		// check until after Low/High are set
		if (!(MidiViewFlags & MIDIVIEW_SELECTED))
		{
			show_midi_low_high();
			initMidiHighLow();
		}

		// Show/hide other ctls applicable to this msg type
		show_midictls();
	}
}

/******************* ctl_set_msgtype() *****************
 * Called when user changes the "Message type" (ie,
 * Controller, Aftertouch, Program, etc).
 */

static void ctl_set_msgtype(void)
{
	register unsigned char	status;

	MidiViewFlags &= ~MIDIVIEW_SELECTED;

	status = (MidiStatusCtl.Value + SYS_RELTIME) << 4;
	if (status < 0xF0) status |= MidiChanCtl.Value;

	// Clear it so that update_midimsg() changes status
	MidiStatusCtl.Value = -1;

	update_midimsg(status);
}

/**************** ctl_set_midichan() *****************
 * Called when user changes the "MIDI Channel".
 */

static void ctl_set_midichan(void)
{
	register unsigned char	status;

	MidiViewFlags &= ~MIDIVIEW_SELECTED;

	status = (MidiStatusCtl.Value + SYS_RELTIME) << 4;
	if (status < 0xF0) update_midimsg(status | MidiChanCtl.Value);
}

/******************* ctl_set_high() *****************
 * Called when user changes the "High" limit. This is
 * applicable only for an "Action" id OR'd with
 * ACTION_RANGELIMIT.
 */

static void assign_midi_high(void)
{
	register unsigned char	status;

	status = MidiMsg[0];
	if (Msg.Midi.Status != status)
	{
		midiViewClear();
		if ((status & 0xf0) != (Msg.Midi.Status & 0xf0))
			sprintf((char *)TempBuffer, "Do you want to change to a %s message?", get_status_str(status));
		else
			sprintf((char *)TempBuffer, "Do you want to change to channel %u?", (status & 0x0F) + 1);
		yesno_msg();
		do_msgbox_loop();
		if (GuiLoop != GUIBTN_YES)
			status = Msg.Midi.Status;
	}

	if (status < 0xC0 && Msg.Midi.Id != MidiMsg[1])
	{
		register char *	ptr;

		midiViewClear();
		ptr = (char *)TempBuffer;
		memcpy(ptr, &DoYou[0], sizeof(DoYou));
		ptr += sizeof(DoYou);
		formatMsgId(ptr, MidiMsg[1]);
		ptr += strlen(ptr);
		*(ptr)++ = ' ';
		strcpy(ptr, get_status_str(status));
		yesno_msg();
		do_msgbox_loop();
		if (GuiLoop == GUIBTN_YES) Msg.Midi.Id = MidiMsg[1];
	}

	Msg.Midi.High = MidiMsg[2];
	MidiViewFlags &= ~MIDIVIEW_SELECTED;

	update_midimsg(status);
	GuiCtlUpdate(GuiApp, MainWin, &SetHighCtl.Ctl, GUIUPDATE_VALUE);
}

static void ctl_set_high(void)
{
	midiViewPause(1);
	BytePtr = &Msg.Midi.High;
	if (Msg.Midi.Status >= 0xF0)
		doSys();
	else
	{
		storeMsgVal();
		midiViewPause(0);
	}

	MidiViewFlags &= ~MIDIVIEW_SELECTED;
}

static void formatMsgId(register char * buffer, register unsigned char data)
{
	if (Msg.Midi.Status < 0xB0)
		numToPitch(buffer, data);
	else if (Msg.Midi.Status < 0xC0)
	{
		register const char *	str;

		if (!(str = getGmCtl(data)))
		{
			memcpy(buffer, CtrlStr, sizeof(CtrlStr));
			buffer += sizeof(CtrlStr);
			goto fin;
		}
		strcpy(buffer, str);
	}
	else if (Msg.Midi.Status >= 0xF0)
		strcpy(buffer, getSysLabel(data));
	else
fin:	sprintf(buffer, NumStr, data);
}

static int32_t getMidiIdLabel(void * appdata, GUIAPPHANDLE app)
{
	if (app->Command & GUICMD_GET_STR_WIDTH)
		app->Buffer = getGmCtl(0);

	else if (app->Command & GUICMD_GET_STR)
		formatMsgId((char *)app->Buffer, Msg.Midi.Id);

	return 0;
}

static int32_t getDataLabel(void * appdata, GUIAPPHANDLE app)
{
	if (app->Command & GUICMD_GET_STR_WIDTH)
		app->Buffer = &SysStrs[STATSTR_CONTINUE];

	else if (app->Command & GUICMD_GET_STR)
	{
		register unsigned char	data;

		data = (app->SelectedCtl == &SetLowCtl.Ctl ? Msg.Midi.Low : Msg.Midi.High);
		if (Msg.Midi.Status >= 0xF0)
			app->Buffer = getSysLabel(data);
		else
			sprintf((char *)app->Buffer, NumStr, data);
	}

	return 0;
}

/******************* midiMsgAsn_handler() ********************
 * Called by GUI thread when user operates (with the mouse)
 * a ctl in the MIDI Command assignment screen.
 */

static void midiMsgAsn_handler(void)
{
	if (GuiMsgIsMouseLeftClick(GuiApp->Command))
	{
		if (GuiMsgIsPreset(GuiApp->Command))
		{
			if (GuiApp->SelectedSubCtl == GUIBTN_OK)
			{
				// If assigning to MIDI Note, put the cmd in the CommandKeyAssigns[] array
				if (Msg.Midi.Status < 0xA0)
				{
					register unsigned char		action_cmd;

					action_cmd = CmdSwitchNote & 0x7f;
					if (Msg.Midi.Id > action_cmd && Msg.Midi.Id < action_cmd+88)
					{
						SelActionEntry = (ACTIONINSTANCE *)(&CommandKeyAssigns[(Msg.Midi.Id - action_cmd - 1) * 3]);
						if (memcmp(SelActionEntry, &Msg.CatIndex, 3))
						{
							memcpy(SelActionEntry, &Msg.CatIndex, 3);
							markChanged(SelActionEntry);
							SaveConfigFlag |= (0x01 << ACTIONLIST_MIDINOTE);
						}
						goto abort;
					}
				}

				// Put all other MIDI assigns in the MIDI EntryList linked list
				else
				{
					// We don't allow the same MIDI msg used for more than 1 action
					if (!SelActionEntry) goto newasn;

					SelActionEntry->LastValue = 0;

					// Check if the user actually changed anything
					if (memcmp(SelActionEntry, &Msg, sizeof(ACTIONINSTANCE)))
					{
						register ACTIONINSTANCE *	entry;

						// Check if there's another MIDI Msg already assigned to this action
newasn:				if ((entry = EntryList[1]))
						{
							ACTIONINSTANCE *	end;

							end = (ACTIONINSTANCE *)((unsigned char *)entry + EntryListSize[1]);

							if (Msg.Midi.Status < 0xf0)
							{
								register unsigned short		val;

								val = getShort(&Msg.Midi.Status);

								// If full val range, just match MidiStatus and MidiId
								if (!(Msg.Action & ACTION_RANGELIMIT))
								{
									while (entry < end)
									{
										if (getShort(&entry->Midi.Status) == val) goto conflict;
										entry++;
									}
								}
								else while (entry < end)
								{
									if (getShort(&entry->Midi.Status) == val &&
										(!(entry->Action & (ACTION_RANGELIMIT|ACTION_SCALE)) ||
										(entry->Midi.Low >= Msg.Midi.Low && entry->Midi.Low <= Msg.Midi.High) ||
										(entry->Midi.High >= Msg.Midi.Low && entry->Midi.High <= Msg.Midi.High))
										)
									{
conflict:							if (!alreadyAssigned(entry)) goto abort;
										goto copy;
									}

									entry++;
								}
							}
						}

						if (SelActionEntry || (SelActionEntry = allocEntry(ActionListNum)))
copy:						storeEntry();

						ChansInUseForCmds = chanUsedMask();
					} // user changed
				}
			}

abort:	midiviewDone();
			doSetupScreen();
			goto handled;
		}

		if (GuiApp->SelectedCtl == &MidiAsnListCtl.Ctl)
		{
			register unsigned char *	ptr;

			if ((ptr = MidiViewInPtr))
			{
				register uint16_t			numLines;
				{
				register uint16_t			lineHeight;

				// Get which event was clicked on
				lineHeight = GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT);
				numLines = (MidiAsnListCtl.Ctl.Height - GuiApp->Mouse.Y) / lineHeight;
				}
				if (numLines < ViewNumOfLines)
				{
					register unsigned char		status;

					ptr -= (numLines * 4);

					// Wrap around circular buffer?
					if (ptr < TempBuffer) ptr = (TempBuffer + 1024) - (TempBuffer - ptr);
					MidiViewCurrPtr = ptr;

					// Store the selected event in MidiMsg[]. If a sys realtime, set status
					// to F0, and store the actual status in MidiMsg[1] and [2]
					if ((status = ptr[0]) >= 0xf0)
					{
						MidiMsg[1] = MidiMsg[2] = status;
						status = 0xf0;
					}
					else
					{
						MidiMsg[1] = ptr[1];
						MidiMsg[2] = ptr[2];
					}
					MidiMsg[0] = status;

					// Update Low (Msg Id) or High ctls
					if (!(MidiViewFlags & MIDIVIEW_SELECTED))
					{
						MidiViewFlags |= MIDIVIEW_SELECTED;

						// Update Type and Chan ctls
						update_midimsg(status);

						assign_midi_low();
					}
					else
						assign_midi_high();

					// Redraw event list with selection shown
					updateMidiView();
				}

				goto handled;
			}
		}
	}

	handleMidiView();
handled:
	return;
}

/*************** doMidiMsgAsn() ****************
 * Shows/operates the screen to change the
 * currently selected action's midi msg assignment.
 *
 * SelCategory =	ACTIONCAT currently selected.
 */

void doMidiMsgAsn(void)
{
	ActionListNum = ACTIONLIST_MIDIMSG;

	// If this action already has a midi msg assigned, copy to temp
	// MIDIACTION global var. Otherwise init to mod wheel
	if (!(SelActionEntry = getExistingAsn(Msg.CatIndex, Msg.Action)))
	{
		Msg.Midi.Status = 0xB0;
		Msg.Midi.Id = 1;
		Msg.Midi.High = 0;
	}
	else
		memcpy(&Msg, SelActionEntry, sizeof(ACTIONINSTANCE));
	Msg.LastValue = 0;

	// "Full motion" is for only actions set by a fader (not On/Off switch/pedal). Remove it if not an fader-oriented action
	RangeLimitCtl.Ctl.Next = Msg.Action < ACTION_FADER ? &CtrlNamesCtl2.Ctl : &FullSliderCtl.Ctl;

	retToMidiMsgAsn();

	update_midimsg(Msg.Midi.Status);
	// "Range Limit" is only for Pgm Change or Chan Pressure msg. We hide/show this depending
	// upon whether user assigns a PGM/PRESS msg to control the action, or not. Also, we hide/show
	// the Low/High range ctls, depending upon whether user checks "Range Limit", or not
	ctl_update_range();
	ctl_update_scale();
}

static void retToMidiMsgAsn(void)
{
	init_midiview(1);

	common_gui();
	GuiMsgFunc = &midiMsgAsn_handler;
	GuiApp->WinInfo.ControlsList = &MidiStatusCtl.Ctl;
	GuiApp->WinInfo.Options = GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_FOCUS|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PANEL_ITEMS);
}













// ====================================
// Screen for assigning some Action to a
// MIDI note on/off message.

static int isFaderAction(void)
{
	return (Msg.Action >= ACTION_FADER || (Msg.Action == ACTION_PEDAL && ActionListNum == ACTIONLIST_SONG)) ? 1 : 0;
}

static int32_t getNoteNumLabel(void * appdata, GUIAPPHANDLE app)
{
	if (GuiApp->Command & GUICMD_GET_STR_WIDTH) goto wide;

	if (GuiApp->Command & GUICMD_GET_STR)
	{
		if (Msg.Midi.Id > 127)
wide:		GuiApp->Buffer = &Unassigned[0];
		else
			numToPitch((char *)GuiApp->Buffer, Msg.Midi.Id + (CmdSwitchNote & 0x7f));
	}

	return 0;
}


static uint32_t ctl_set_notenum(register GUICTL * ctl)
{
	register char *	str;

	BytePtr = &Msg.Midi.Id;
	ReturnFunc = &retToMidiNoteAsn;
	str = copystr(DescBuf, "Play the note you want assigned to ");
	makeCmdStr(&ActionCategory[Msg.CatIndex], str, Msg.Action);
	doNoteScreen(DescBuf, 0);
	return 0;
}

unsigned char isNoteAssign(void)
{
	return BytePtr == &Msg.Midi.Id;
}

static GUI_DEF_PUSH_CMD(MidiNoteValCtl, getValueLabel) GUICFLAG_NOPADDING|SETFUNC_ONLY_PTR,
 	.Ctl.Ptr=&ctl_set_action_val,
	.NumOfLabels=1,
GUI_NO_NEXT_CTL()

static GUI_DEF_LABEL(MidiNoteValTextCtl, ValueStr) 0,
 	.NumOfLabels=1,
GUI_NEXT_CTL(MidiNoteValCtl)

static GUI_DEF_PUSH_CMD(MidiNoteNumCtl, getNoteNumLabel) SETFUNC_ONLY_PTR,
 	.Ctl.Ptr=&ctl_set_notenum,
 	.NumOfLabels=1,
GUI_NEXT_CTL(MidiNoteValTextCtl)


/*************** doMidiNoteAsn() ****************
 * Shows/operates the screen to change the
 * currently selected action's midi note assignment.
 *
 * Msg.CatIndex and Msg.Action are the ACTIONCAT
 * currently selected for assignment.
 */

void doMidiNoteAsn(void)
{
	if (CmdSwitchNote < 128)
	{
		ActionListNum = ACTIONLIST_MIDINOTE;

		if (!(SelActionEntry = getExistingAsn(Msg.CatIndex, Msg.Action)))
		{
			Msg.Midi.Id = 60 - (CmdSwitchNote & 0x7f);
			Msg.LastValue = 127;
		}
		else
		{
			Msg.Midi.Id = (((unsigned char *)SelActionEntry - &CommandKeyAssigns[0]) / 3);
			Msg.LastValue = SelActionEntry->LastValue;
		}
		Msg.Midi.Status = 0x90;

		// Hide the value push btn if not a fader action
		MidiNoteNumCtl.Ctl.Next = isFaderAction() ? &MidiNoteValTextCtl.Ctl : 0;

		retToMidiNoteAsn();
	}

	else
	 {
		strcpy((char *)TempBuffer, "You must first set the Command Switch Note. Do it now?");
		yesno_msg();
		do_msgbox_loop();
		if (GuiLoop == GUIBTN_YES) ctl_set_cmd_switch(0);
	}
}

static void retToMidiNoteAsn(void)
{
	common_gui();
	GuiApp->WinInfo.ControlsList = &MidiNoteNumCtl.Ctl;
	GuiMsgFunc = &midiMsgAsn_handler;
	GuiApp->WinInfo.Options = GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_FOCUS|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PANEL_ITEMS);
}

#endif	// NO_MIDI_IN_SUPPORT



























// ==================================================
// Draw the Actions list in "Setup -> Commands" screen

/******************** drawActionsList() *******************
 * Displays the names of actions that the user can
 * configure to be controlled via MIDI (In) messages, mouse
 * button/wheel, or PC keyboard.
 */

int32_t drawActionsList(void * appdata, GUIAPPHANDLE app)
{
	ACTIONCAT *					category;
	unsigned char				total, prevMode;
	register GUICTL_LIST *	ctl;
	register GUIAREA *		area;

	// Is this the GUI Lib calling, or checkForCatSelection()? Only
	// the latter passes a non-zero appdata
	if (!appdata)
	{
		// Use all available space
//		if (GuiApp->Command & GUICMD_RESIZE) goto out;
		if (!(GuiApp->Command & GUICMD_DRAW)) goto out;
	}

	area = GuiApp->Area;
	category = &ActionCategory[0];
	area->ItemIndex = 0;
	ctl = (GUICTL_LIST *)GuiApp->SelectedCtl;

	do
	{
		const char *			label;
		const unsigned char *mode;
		unsigned char			flag;

		flag = (category->Properties & ACTIONPROP_ID_MASK);

		// First we display a Category name.
		// For SongSheet list, we don't display Categories
		if (ActionListNum != ACTIONLIST_SONG || (flag != MAPID_MIDICHORD && flag != MAPID_SONGSHEET))
		{
			if (appdata)
			{
				if (area->ItemIndex == ctl->List.CurrItemNum)
				{
					GuiApp->Command = flag = *((unsigned char *)appdata);
					if (flag == GUIMSG_ACTION_UP)
					{
						Msg.Action = prevMode;
						--category;
					}

					GuiCtlSetValue(GuiApp, GUICVALUE_CTL_CLICK);

					if (flag == GUIMSG_ACTION_UP) goto done;
				}
				area->ItemIndex++;
			}
			else
			{
				if (area->ItemIndex >= ctl->List.TopItemNum) ctl->Ctl.Color = GUICOLOR_DARKGREEN << 4;
				if (!(label = category->HelpStrs)) label = getMusicianName(category->RobotNum);
				if (GuiListDrawItem(app, label)) goto out;
			}

			// Next we display the actions in this category. Depending upon whether the action is being
			// assigned to a PC key, a mouse button, a MIDI CC, or a MIDI note #, some actions may be omitted.
			// For example, a mouse button has only 2 values -- press or release. It doesn't make sense to
			// assign a mouse button to select a style, because then you're limited to selecting between only 2 styles --
			// not very useful
			mode = (unsigned char *)category->Desc;
			flag = 1;
again:	total = *mode++;
			if ((char *)mode != &MuteStrs[1])
			{
				label = (char *)mode + (total & 0x0f);
				if (ActionListNum == ACTIONLIST_PCKEY) total >>= 4;
				total &= 0x0f;
			}
			else
				label = (char *)mode + total;

			do
			{
				register char *		ptr;

				if (appdata)
				{
					if (area->ItemIndex++ >= ctl->List.CurrItemNum)
					{
						Msg.Action = *mode;
done:					SelCategory = category;
						Msg.CatIndex = category - &ActionCategory[0];
						goto out;
					}

					prevMode = *mode;
				}
				else
				{
					// We indent the action names by 2 spaces. Makes it easier to
					// distinguish the categories
					ptr = GuiBuffer;
					*ptr++ = ' ';
					*ptr++ = ' ';
					while ((*ptr++ = *label++));

					if (area->ItemIndex >= ctl->List.TopItemNum)
					{
						unsigned char	color;

						if (area->ItemIndex == ctl->List.CurrItemNum)
						{
							SelCategory = category;
							Msg.Action = *mode;
							Msg.CatIndex = category - &ActionCategory[0];
						}

						// If this action is currently assigned, draw in gray (instead of black)
						if (ActionListNum != ACTIONLIST_SONG && getExistingAsn(category - &ActionCategory[0], *mode))
							color = GUICOLOR_GRAY;
						else
							color = GUICOLOR_BLACK;
						ctl->Ctl.Color = color << 4;
					}

					if (GuiListDrawItem(app, GuiBuffer)) goto out;
				}

				// Next action for this category
				mode++;
			} while (--total);

			if (flag && (category->Properties & ACTIONPROP_COMMON))
			{
				mode = (unsigned char *)&CommonPatchStrs[0];
				flag = 0;
				goto again;
			}
		}
	} while (++category < &ActionCategory[NUM_OF_ACTIONCATS]);

out:
	return 0;
}

static void select_first_cat(void)
{
	SelActionEntry = 0;
	SelCategory = &ActionCategory[0];
	Msg.Action = *(ActionCategory[0].Desc + 1);
	Msg.CatIndex = 0;
}

void resetActionsList(register GUICTL_LIST * ctl)
{
	// Initially no Item selected
	GuiApp->Window = MainWin;
	GuiApp->SelectedCtl = &ctl->Ctl;
	GuiListInit(GuiApp, 0);

	ctl->List.ColumnWidth = ActionWidth;
	ctl->List.NumOfItems = NumOfActions;

	ctl->List.TempItemNum = ctl->List.CurrItemNum = 1;
	select_first_cat();
}























/******************** getExistingAsn() *********************
 * Finds any ACTIONINSTANCE in the current list (ActionListNum)
 * that matches the specified action category index and
 * action.
 *
 * RETURNS: Ptr to the matching ACTIONINSTANCE, or 0 if none.
 */

static ACTIONINSTANCE * getExistingAsn(register unsigned char catIndex, register unsigned char action)
{
	register unsigned char *	endptr;
	{
	register unsigned char *	ptr;

#ifndef NO_MIDI_IN_SUPPORT
	// Command notes use the CommandKeyAssigns[] array
	if (ActionListNum == ACTIONLIST_MIDINOTE)
	{
		ptr = &CommandKeyAssigns[0];
		endptr = &ptr[88*3];
		goto find_Existing;
	}
#endif

	// Mouse uses the MouseAssigns[] array
	if (!ActionListNum) // ACTIONLIST_MOUSE
	{
		ptr = &MouseAssigns[0];
		endptr = &ptr[32*3];
#ifndef NO_MIDI_IN_SUPPORT
find_Existing:
#endif
		do
		{
			if (((ACTIONINSTANCE *)ptr)->CatIndex == catIndex && ((ACTIONINSTANCE *)ptr)->Action == action)
				return (ACTIONINSTANCE *)ptr;
			ptr += 3;
		} while (ptr < endptr);

		goto zero;
	}
	}

	// ACTIONLIST_PCKEY or ACTIONLIST_MIDIMSG have a linked list of full ACTIONINSTANCEs
	{
	register ACTIONINSTANCE *	entry;

	// See if the chosen action is already assigned to the desired controller source (midi msg, or pc key).
	if ((entry = EntryList[ActionListNum - ACTIONLIST_PCKEY]))
	{
		endptr = ((unsigned char *)entry + EntryListSize[ActionListNum - ACTIONLIST_PCKEY]);

		while ((unsigned char *)entry < endptr)
		{
			if (entry->CatIndex == catIndex && entry->Action == action) return entry;
			entry++;
		}
	}
zero:
	return 0;
	}
}




/********************* alreadyAssigned() ***************
 * Prompts user to overwrite any conflicting ACTIONINSTANCE.
 *
 * RETURNS: 1=yes, 0=no.
 */

static const char AlreadyAssignedStr[] = {'A','l','r','e','a','d','y',' ','a','s','s','i','g','n','e','d',' ','t','o',' ','"'};

static unsigned char alreadyAssigned(register ACTIONINSTANCE * entry)
{
	memcpy((char *)TempBuffer, &AlreadyAssignedStr[0], sizeof(AlreadyAssignedStr));
	strcpy(makeCmdStr(&ActionCategory[entry->CatIndex], (char *)&TempBuffer[sizeof(AlreadyAssignedStr)], entry->Action), "\". Overwrite?");
	yesno_msg();
	do_msgbox_loop();
	if (GuiLoop != GUIBTN_YES)
		return 0;
	if (!SelActionEntry)
		SelActionEntry = entry;
	else
		deleteEntry(entry);

	return 1;
}








// ========================
// Mouse button action assignment
// ========================
static const char MDirections[] = "Move the mouse pointer over the graphical box below. \
Then operate the desired mouse button for the assignment. If not satisfied with this \
mouse assignment, repeat the process. When done, click Ok to save your assignment, \
or Cancel to abort.";
static const char MouseLabels[] = "Left\0Middle\0Right\0Wheel up\0Wheel down";
static const char ButtonStr[] = "Button %u";

void formatMouseBtnLabel(char * buffer, unsigned char full)
{
	register const char *	str;
	register unsigned char	btnNum, i;

	btnNum = full > 1 ? 2 : Msg.Pc.ButtonNum;
	if (btnNum > 4)
		sprintf(buffer, &ButtonStr[(!full ? 7 : 0)], btnNum + 1);
	else
	{
		str = MouseLabels;
		i = btnNum;
		while (i--)
		{
			while (*str++);
		}
		sprintf(buffer, (!full || btnNum > 2) ? "%s" : "%s button", str);
	}
}

static int32_t getMousePickLabel(void * appdata, GUIAPPHANDLE app)
{
	register unsigned char	i;

	if (GuiApp->Command & GUICMD_GET_STR_WIDTH)
	{
		i = 2;
		goto wide;
	}

	if (GuiApp->Command & GUICMD_GET_STR)
	{
		i = 1;
wide:	formatMouseBtnLabel((char *)GuiApp->Buffer, i);
	}

	return 0;
}

unsigned char limitMouseBtn(register unsigned char btn)
{
	if (btn < 16) Msg.Pc.ButtonNum = btn;
	return Msg.Pc.ButtonNum;
}

static GUI_DEF_PUSH_CMD(MouseValCtl, getValueLabel) GUICFLAG_NOPADDING|SETFUNC_ONLY_PTR,
	.Ctl.Ptr=&ctl_set_action_val,
	.NumOfLabels=1,
GUI_NO_NEXT_CTL()

static GUI_DEF_LABEL(MouseValLabelCtl, ValueStr) 0,
	.NumOfLabels=1,
GUI_NEXT_CTL(MouseValCtl)

static GUI_DEF_PUSH_CMD(MouseBtnPickCtl, getMousePickLabel) 0,
	.NumOfLabels=1,
GUI_NEXT_CTL(MouseValLabelCtl)


static void mouseAsn_handler(void)
{
	if (GuiApp->Command == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_DRAW))
	{
		register GUIBOX *	box;

		if (GuiApp->DrawFlags & (GUIWFLAG_DRAW_CUSTOM|GUIWFLAG_DRAW_BACKGROUND))
		{
			box = &GuiApp->DrawParams.FreeArea;
			box->Y += GuiGetMetric(GuiApp, GUIMETRIC_PRESET_YSPACE);
			if (!GuiTextDrawMsg(GuiApp, &MDirections[0], box, GUICOLOR_PURPLE|GUIDRAW_HAS_BTNS))
			{
				register int16_t	delta;

				delta = (int16_t)GuiApp->TextBox->Bottom - (int16_t)MouseBtnPickCtl.Ctl.Y;
				MouseBtnPickCtl.Ctl.Y += delta;
				MouseValLabelCtl.Ctl.Y += delta;
				MouseValCtl.Ctl.Y += delta;
//				GuiCtlCenter(GuiApp, MainWin, &MouseBtnPickCtl.Ctl, MouseBtnPickCtl.Ctl.Next ? 3 : 1);
			}
		}
	}

	else if (GuiMsgIsMouseOn(GuiApp->Command))
	{
		if (GuiMsgIsPreset(GuiApp->Command))
		{
			if (GuiApp->SelectedSubCtl == GUIBTN_OK && Msg.CatIndex != 0xff)
			{
				register ACTIONINSTANCE *	entry;

				entry = (ACTIONINSTANCE *)(&MouseAssigns[Msg.Pc.ButtonNum * 3]);
				if (memcmp(entry, &Msg.CatIndex, 3))
				{
					memcpy(entry, &Msg.CatIndex, 3);
					markChanged(entry);
					SaveConfigFlag |= (0x01 << ActionListNum);
				}
			}

			doSetupScreen();
		}

		else if (GuiApp->SelectedCtl == &MouseBtnPickCtl.Ctl)
		{
			if (GuiApp->Mouse.ButtonNum && GuiApp->Mouse.ButtonNum < 33)
			{
				Msg.Pc.ButtonNum = GuiApp->Mouse.ButtonNum - 1;
				GuiCtlUpdate(GuiApp, MainWin, &MouseBtnPickCtl.Ctl, GUIUPDATE_VALUE);
			}
		}
	}
}

static void format_asn_desc(void)
{
	makeCmdStr(SelCategory, DescBuf, Msg.Action);
	bannerCopyTo(DescBuf, bannerCopyTo("Assign to ", 0));
	bannerShow(GUICOLOR_GOLD);
}

static void common_gui(void)
{
 	GuiApp->WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW|GUIBTN_CANCEL_SHOW;
	GuiApp->SelectedSubCtl = GUIBTN_CANCEL;
	GuiApp->SelectedCtl = GUISELECT_LOWERBTN;
	GuiApp->WinInfo.Panel.List = 0;
	GuiApp->Window = MainWin;

	if (Msg.CatIndex != 0xff) format_asn_desc();
}

static void retToMouseAsn(void)
{
	common_gui();
	GuiMsgFunc = &mouseAsn_handler;
	GuiApp->WinInfo.Options = GUIWIN_OPT_CUSTOM_DRAWING|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ALL_MOUSEBTN|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_ESC_KEY_CANCEL|GUIWIN_OPT_CUSTOM_DRAWING;
	GuiApp->WinInfo.ControlsList = &MouseBtnPickCtl.Ctl;
	MouseBtnPickCtl.Ctl.Next = isFaderAction() ? &MouseValLabelCtl.Ctl : 0;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_FOCUS|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PANEL_ITEMS);
}

/****************** doMouseBtnAsn() *****************
 * Manages the screen where the user enters his
 * choice of mouse button for the currently
 * selected action.
 */

void doMouseBtnAsn(void)
{
	ActionListNum = ACTIONLIST_MOUSE;
	GuiApp->WinInfo.ControlsList = &MouseBtnPickCtl.Ctl;
	if (Msg.CatIndex != 0xff)
	{
		Msg.Pc.ButtonNum = 2;
		Msg.LastValue = 127;
		if ((SelActionEntry = getExistingAsn(Msg.CatIndex, Msg.Action)))
		{
			Msg.Pc.ButtonNum = ((unsigned char *)SelActionEntry - &MouseAssigns[0]) / 3;
			Msg.LastValue = SelActionEntry->LastValue;
		}
	}
	retToMouseAsn();
}

void doMouseChordBtn(void)
{
	Msg.CatIndex = 0xff;
	Msg.Action = 0;
	doMouseBtnAsn();
}

#endif // NO_GUI



















#ifndef NO_SONGSHEET_SUPPORT
#ifndef BB_NO_GUI
static GUI_DEF_LIST(SongListCtl,drawActionsList) GUICFLAG_SMALLTEXT|GUICFLAG_OK_BTN_CLICK,
	.Ctl.LineNum=-1,
//	.Ctl.Ptr=&actionsListFunc,
GUI_NO_NEXT_CTL()

static GUI_DEF_PUSH_CMD(SongValueCtl, getValueLabel) GUICFLAG_NOPADDING|SETFUNC_ONLY_PTR,
 	.Ctl.Ptr=&ctl_set_action_val,
 	.NumOfLabels=1,
GUI_NEXT_CTL(SongListCtl)

static GUI_DEF_LABEL(SongValueTextCtl, ValueStr) 0,
	.NumOfLabels=1,
GUI_NEXT_CTL(SongValueCtl)


#define SONGACTIONCTLS &SongValueTextCtl.Ctl

void checkForCatSelection(void)
{
	register GUICTL_LIST *	ctl;
	GUIAREA						area;
	unsigned char				op;

	// Prevent drawActionsList() from actually rendering until after I go through the items,
	// up to the currently selected item, and check if the user selected a category name
	// (instead of an action name). If he did the former, I want to change the selection to
	// the nearest action. After that, I'm ready to render the list, with the corrected
	// selection
	ctl = (GUICTL_LIST *)GuiApp->SelectedCtl;
	op = (!ctl->List.CurrItemNum || GuiMsgAction(GuiApp->Command) != GUIMSG_ACTION_UP) ? GUIMSG_ACTION_DOWN : GUIMSG_ACTION_UP;
	GuiApp->Area = &area;
	drawActionsList(&op, GuiApp);
}

static void songAction_handler(void)
{
	register uint32_t		cmd;

	cmd = GuiApp->Command;

	if (GuiMsgIsPreset(cmd))
	{
		if (GuiApp->SelectedSubCtl == GUIBTN_OK)
		{
			if (Msg.Action < ACTION_FADER)
			{
				switch (Msg.Action & 0x03)
				{
					case ACTION_ONOFFSWITCH:
					case ACTION_DECBUTTON:
						Msg.LastValue = 0;
						break;
					case ACTION_INCBUTTON:
						Msg.LastValue = 1;
				}
			}
		}
		else
			Msg.CatIndex = 0xff;
		storeSongCmd(&Msg.CatIndex);
	}
	else if (GuiMsgIsValueChange(cmd) && GuiApp->SelectedCtl == &SongListCtl.Ctl)
		checkForCatSelection();
}

static void retToSongActionAsn(void)
{
	common_gui();
	GuiMsgFunc = &songAction_handler;
	GuiApp->WinInfo.ControlsList = isFaderAction() ? &SongValueTextCtl.Ctl : &SongListCtl.Ctl;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_FOCUS|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PANEL_ITEMS);
}

void doSongActionAsn(void)
{
	chooseActionsList(ACTIONLIST_SONG);

	GuiApp->WinInfo.Options = GUIWIN_OPT_LIST_KEY_FOCUS|GUIWIN_OPT_TAB_NEXT_PANEL|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_SHOW_HELP|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_ESC_KEY_CANCEL;
	Msg.CatIndex = 0xff;
	Msg.Action = 0;
	resetActionsList(&SongListCtl);

	retToSongActionAsn();
}

#endif // NO_GUI

uint32_t doSongCmd(register unsigned char * entry)
{
	register unsigned char	id;

	id = entry[1];
	if (id < ACTION_FADER && (id & 0x03) == ACTION_ONOFFSWITCH) entry[2] ^= 1;
	return ActionCategory[entry[0]].Func(id, entry[2], BEATTHREADID);
}

#endif // SONGSHEET













#ifndef BB_NO_GUI

// ======================================
// PC key action assignment

#include <X11/keysym.h>

static const char ModifierKeys[] =  {5, 'S','h','i','f','t',
7, 'C','a','p','l','o','c','k',
4, 'C','t','r','l',
3, 'A','l','t',
4, '0','x','1','0',
4, '0','x','2','0',
3, 'W','i','n',
4, 'M','e','n','u',
0};

static const char Group1[] = {5, 'S', 'p', 'a', 'c', 'e',
1,'!',
6,'D','Q','u','o','t','e',
1,'#',
1,'$',
1,'%',
1,'&',
5,'Q','u','o','t','e',
1,'(',
1,')',
1,'*',
1,'+',
5,'C','o','m','m','a',
1,'-',
6,'P','e','r','i','o','d',
5,'S','l','a','s','h',
0};

static const char Group2[] = {4,'H','o','m','e',
10,'L','e','f','t',' ','A','r','r','o','w',
8,'U','p',' ','A','r','r','o','w',
11,'R','i','g','h','t',' ','A','r','r','o','w',
10,'D','o','w','n',' ','A','r','r','o','w',
7,'P','a','g','e',' ','U','p',
9,'P','a','g','e',' ','D','o','w','n',
3,'E','n','d',
5,'B','e','g','i','n',
6,'I','n','s','e','r','t',
3,'D','e','l',
0};

static const char Group3[] = {1,'*',
1,'+',
9,'S','e','p','a','r','a','t','o','r',
1,'-',
7,'D','e','c','i','m','a','l',
1,'/',
0};

static const char XGroup[] = {4,'B','a','c','k',
1,' ',
4,'L','i','n','e',
5,'C','l','e','a','r',
1,' ',
5,'P','a','u','s','e',
10,'S','c','r','o','l','l','L','o','c','k',
6,'S','y','s','R','e','q',
1,' ',
6,'D','e','l','e','t','e',
0};

static const char UnKnown[] = {9,'<','U','n','k','n','o','w','n','>'};

static const char Keypad[] = {7,'K','e','y','p','a','d',' '};
static const char InsertStr[] = {6,'I','n','s','e','r','t'};
static const char MenuStr[] = {4,'M','e','n','u'};

/**************** format_keycombo_str() ****************
 * Translates PCACTION to an ascii string.
 *
 * RETURNS: ascii string in TempBuffer.
 */

static void format_keycombo_str(void)
{
	register char *				ptr;

	ptr = (char *)TempBuffer;

	// Do modifier keys
	{
	register const char *		label;
	register unsigned char		chr;

	chr = Msg.Pc.Qualifiers & (0x01|0x02|0x04|0x08|0x20);
	label = &ModifierKeys[0];
	while (chr && *label)
	{
		if (chr & 0x01)
		{
			if (ptr != (char *)TempBuffer) *(ptr)++ = ' ';
			memcpy(ptr, &label[1], *label);
			ptr += *label;
		}

		chr >>= 1;
		label += *label + 1;
	}
	}

	{
	register const char *		str;
	register uint16_t				code, i;

	code = Msg.Pc.Key;
	if (ptr != (char *)TempBuffer) *(ptr)++ = ' ';

	if (code >= XK_Mode_switch)
	{
		// F1 to F5
		if (code >= XK_F1)
		{
			if (code > XK_F35) goto unknown;
			*ptr++  = 'F';
			sprintf(ptr, "%u", code - (XK_F1 - 1));
			goto done;
		}

		// ======= Keypad
		str = &Keypad[0];
		memcpy(ptr, &str[1], *str);
		ptr += *str;

		// 0 to 9
		if (code >= XK_KP_0)
		{
			if (code > XK_KP_9) goto unknown;
			*ptr++ = (code - XK_KP_0) + 0x30;
			goto out2;
		}

		// KP_Equal to KP_divide
		if (code >= XK_KP_Equal)
		{
			if (code >= XK_KP_Multiply)
			{
				str = Group3;
				i = XK_KP_Multiply;
				goto out3;
			}

			code = '=';
			goto one;
		}

		if (code >= XK_KP_Home)
		{
			i = XK_KP_Home;
			goto home;
		}

		goto unknown;
	}

	if (code >= XK_BackSpace)
	{
		//
		if (code >= XK_Home)
		{
			if (code >= XK_Insert)
			{
				str = &InsertStr[0];
				goto out;
			}
			if (code >= XK_Menu)
			{
				str = &MenuStr[0];
				goto out;
			}
			i = XK_Home;
home:		str = &Group2[0];
			goto out3;
		}

		i = XK_BackSpace;
		str = &XGroup[0];
		goto out3;
	}

	if (code >= '0')
	{
//		if (code <= '9' || ((code >= 'a' && code <= 'z') || (code >= 'A' && code <= 'Z')))
		{
one:		*ptr++ = (char)code;
			goto out2;
		}
	}
	else
	{
		str = &Group1[0];
		i = ' ';
		do
		{
out3:		if (code == i++) goto out;
			str += *str + 1;
		} while (*str);
	}
unknown:
	str = &UnKnown[0];
out:
	memcpy(ptr, &str[1], *str);
	ptr += *str;
out2:
	*ptr = 0;
	}
done:
	return;
}

static unsigned char assignKeyToAction(void)
{
	register unsigned short		newAsn;

	// User didn't change the assignment, or no initial assign made?
	newAsn = Msg.Pc.Key;
	if (!SelActionEntry || SelActionEntry->Pc.Key != newAsn || SelActionEntry->Pc.Qualifiers != Msg.Pc.Qualifiers)
	{
		register ACTIONINSTANCE *		entry;

		if ((entry = EntryList[0]))
		{
			while ((char *)entry < (char *)EntryList[0] + EntryListSize[0])
			{
				if (entry->Pc.Key == newAsn && entry->Pc.Qualifiers == Msg.Pc.Qualifiers)
				{
					if (!alreadyAssigned(entry)) goto abort;
					goto copy;
				}

				entry++;
			}
		}
	}

	if (SelActionEntry || (SelActionEntry = allocEntry(ACTIONLIST_PCKEY)))
	{
copy:	Msg.LastValue = 0;
		storeEntry();
		return 1;
	}
abort:
	return 0;
}

static void pckeys_keypress(void)
{
	register uint16_t		keycode;

	keycode = GuiApp->Key.Key;
	if (keycode == GUIMSG_ACTION_RETURN)
	{
		if (Msg.Pc.Key)
		{
			assignKeyToAction();
			goto done;
		}
	}
	else if (keycode == GUIMSG_ACTION_ESC)
done:	doSetupScreen();

	else if (keycode != GUIMSG_ACTION_TAB)
	{
		keycode = GuiApp->Key.RawKey;
		if (keycode >= 'a' && keycode <= 'z') keycode &= 0x5F;
		Msg.Pc.Key = keycode;
		Msg.Pc.Qualifiers = GuiApp->Qualifiers;
		format_keycombo_str();
		clearMainWindow();
	}
}

static const char Directions[] = "Press and hold any combination of the Shift, Ctrl, and Alt \
keys. You can additionally turn Caps Lock on. While still holding any, all, or none \
of those keys, press and release one more key of your choosing. If not satisfied with this \
key assignment, repeat the process. When done, press the Enter key to save your assignment, \
or press Esc to abort. Note you can't use the Enter, Esc, and Tab keys in an \
assignment, as BackupBand uses them for other purposes.";

static void pcKey_handler(void)
{
	register uint32_t		msgType;

	msgType = GuiApp->Command;

	if (GuiApp->Command == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_DRAW))
	{
		GUIBOX	box;

		if (!GuiTextDrawMsg(GuiApp, Directions, 0, GUICOLOR_DARKGRAY|GUIDRAW_HAS_BTNS) && TempBuffer[0])
		{
			box.Height = box.Width = box.X = -1;
			box.Y = GuiApp->TextBox->Bottom;
			GuiTextDrawMsg(GuiApp, (char *)TempBuffer, &box, GUICOLOR_DARKGREEN);
		}
	}

	else if (GuiMsgIsKeyOn(msgType))
		pckeys_keypress();

	else if (GuiMsgIsMouseLeftClick(msgType) && GuiApp->SelectedCtl)
	{
		if (GuiApp->SelectedSubCtl == GUIBTN_OK && Msg.Pc.Key)
			assignKeyToAction();
		doSetupScreen();
	}
}

/****************** doPcKeyAsn() *****************
 * Manages the screen where the user enters his
 * choice of pc key combination for the currently
 * selected action.
 */

void doPcKeyAsn(void)
{
	Msg.Pc.Qualifiers = Msg.Pc.Key = 0;
	ActionListNum = ACTIONLIST_PCKEY;
	if ((SelActionEntry = getExistingAsn(Msg.CatIndex, Msg.Action)))
		memcpy(&Msg, SelActionEntry, sizeof(ACTIONINSTANCE));
	format_keycombo_str();

 	common_gui();
	GuiMsgFunc = &pcKey_handler;
	GuiApp->WinInfo.ControlsList = 0;
	GuiApp->WinInfo.Options = GUIWIN_OPT_RAW_KEY|GUIWIN_OPT_CUSTOM_DRAWING;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_FOCUS|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PANEL_ITEMS);
}






















/***************** drawActionAssign() ******************
 * Displays the current assignment (mouse button, pc key,
 * or midi msg) for the selected action (in the Command
 * screen's full list of actions). It is displayed in the
 * upper right corner of Setup -> Commands screen.
 */

void * drawActionAssign(register uint32_t x, register uint32_t y)
{
	ACTIONINSTANCE *	entry;
	register char *	buffer;

	buffer = (char *)TempBuffer;
	buffer[0] = 0;

	if ((entry = getExistingAsn(Msg.CatIndex, Msg.Action)))
	{
		switch (ActionListNum)
		{
#ifndef NO_MIDI_IN_SUPPORT
			case ACTIONLIST_MIDINOTE:
			{
				register unsigned char	note;

				if (CmdSwitchNote & 0x7F)
					strcpy(buffer, "Switch Note isn't set.");
				else
				{
nextnote:		note = (((unsigned char *)entry - &CommandKeyAssigns[0]) / 3) + (CmdSwitchNote & 0x7F);
					if (note < 128)
					{
						buffer += strlen(buffer);
						if (buffer > (char *)TempBuffer)
						{
							*buffer++ = ',';
							*buffer++ = ' ';
						}

						numToPitch(buffer, note);

						goto loopNote;
						do
						{
							if (entry->CatIndex == Msg.CatIndex && entry->Action == Msg.Action) goto nextnote;
loopNote:				entry = (ACTIONINSTANCE *)((unsigned char *)entry + 3);
						} while ((unsigned char *)entry < &CommandKeyAssigns[88]);
					}
				}

				break;
			}

			case ACTIONLIST_MIDIMSG:
			{
				register const char *	ptr;

				ptr = get_status_str(entry->Midi.Status);
				while ((*buffer++ = *ptr++));
				buffer[-1] = ' ';
				formatMsgId(buffer, entry->Midi.Low);
				break;
			}
#endif
			case ACTIONLIST_PCKEY:
			{
				memcpy(&Msg, entry, sizeof(ACTIONINSTANCE));
				format_keycombo_str();
				break;
			}

			case ACTIONLIST_MOUSE:
			{
nextbtn:		buffer += strlen(buffer);
				if (buffer > (char *)TempBuffer)
				{
					*buffer++ = ',';
					*buffer++ = ' ';
				}

				Msg.Pc.ButtonNum = ((unsigned char *)entry - &MouseAssigns[0]) / 3;
				formatMouseBtnLabel(buffer, 1);
				goto loopMouse;
				do
				{
					if (entry->CatIndex == Msg.CatIndex && entry->Action == Msg.Action) goto nextbtn;
loopMouse:		entry = (ACTIONINSTANCE *)((unsigned char *)entry + 3);
				} while ((unsigned char *)entry < &MouseAssigns[32]);
			}
		}

		GuiTextDraw(GuiApp, x, y, (char *)TempBuffer);
	}

	return entry;
}

#endif // NO_GUI









// =======================================
// Real-time execution of action assignments

/********************** doMouseorKeyCmd() **********************
 * Called by main thread to issue a command assigned to
 * one of the mouse buttons, or a computer key.
 *
 * id =			Mouse button number (0 to 31) or computer key.
 * direction =	1 for mouse/key down, 0 for up.
 *
 * RETURN: 0 = no assigned cmd, 1 = assigned
 */

unsigned char doMouseorKeyCmd(register uint32_t id, register unsigned char direction)
{
	register ACTIONINSTANCE *	entry;

	if (id < 32)
	{
		entry = (ACTIONINSTANCE *)(&MouseAssigns[id * 3]);
		if (entry->CatIndex != 0xff) goto got_it;
	}
	else
	{
		register char *		mapEnd;

		entry = EntryList[0];
		mapEnd = (char *)entry + EntryListSize[0];
		while ((char *)entry < mapEnd)
		{
			if ((entry->Pc.Key | (entry->Pc.Qualifiers << 16)) == id) goto got_it;
			entry++;
		}
	}

unused:
	return 0;

got_it:
	id = entry->Action;

	if (id < ACTION_FADER)
	{
		// For pedal, value = direction (1 for on, 0 for off)
		if ((id & 0x03) != ACTION_PEDAL)
		{
			// Other modes ignore release transition
			if (!direction) goto unused;

			switch (id & 0x03)
			{
				case ACTION_ONOFFSWITCH:
					// Flip prev value
					direction = entry->LastValue ^ 1;
					break;

				case ACTION_DECBUTTON:
					// Value = 0
					direction = 0;
			}
		}

		entry->LastValue = direction;
	}

	direction = entry->LastValue;

#ifndef BB_NO_GUI
	if ((id = ActionCategory[entry->CatIndex].Func(id, direction, GUITHREADID))) redraw_panel_ctls(id);
#endif
	return 1;
}












//=============================================
// RawMidi and ALSA Seq MIDI input
//=============================================

#ifndef NO_MIDI_IN_SUPPORT

/******************** setMidiInSiphon() *******************
 * Called by GUI thread to set a function that siphons off
 * MIDI Input. operation=0 clears this.
 *
 * Must Not be called by MIDI in thread.
 */

void setMidiInSiphon(register MIDIINSIPHON * func, register unsigned char operation)
{
	// Setting or clearing?
	if (!operation)
	{
		// Do nothing if we're not the installed handler. Otherwise if midi in thread is
		// awake, wait for it to go back to sleep before we clear
		if (MidiInSoundDev.SiphonFunc == func)
		{
			while (__atomic_or_fetch(&MidiInSoundDev.Info.Lock, GUITHREADID, __ATOMIC_RELAXED) != GUITHREADID)
			{
				__atomic_and_fetch(&MidiInSoundDev.Info.Lock, ~GUITHREADID, __ATOMIC_RELAXED);
				usleep(1000);
			}
			MidiInSoundDev.SiphonFunc = 0;
			goto set;
		}
	}
	else
	{
		// If the MIDI IN thread is currently processing some incoming data,
		// let it finish with that and go back to sleep. Then we can set
		// the siphon function
		if (MidiInSoundDev.SiphonFunc != func)
		{
			while (__atomic_or_fetch(&MidiInSoundDev.Info.Lock, GUITHREADID, __ATOMIC_RELAXED) != GUITHREADID)
			{
				__atomic_and_fetch(&MidiInSoundDev.Info.Lock, ~GUITHREADID, __ATOMIC_RELAXED);
				usleep(1000);
			}
			MidiInSoundDev.SiphonFunc = func;
#ifndef BB_NO_GUI
set:
			if (func == midiViewSiphon || func == midiAssignSiphon) PendingPtr = 0;
#endif
		}
#ifdef BB_NO_GUI
set:
#endif
		endCmdMode();
	}

	__atomic_and_fetch(&MidiInSoundDev.Info.Lock, ~GUITHREADID, __ATOMIC_RELAXED);
}





int isMidiInSiphon(register MIDIINSIPHON * func)
{
	return func == MidiInSoundDev.SiphonFunc;
}




/************** updChansInUse() **************
 * Creates a bitmask of which output MIDI chans
 * are used by the 4 robots, solo musician,
 */

void updChansInUse(void)
{
	register unsigned char	i;

	ChansInUseForRobots = ChansInUseForCmds = 0;
	i=0;
	do
	{
		if (RobotInfo[i].PlayDev) ChansInUseForRobots |= (0x0001 << RobotInfo[i].MidiChan);
	} while (++i <= MUSICIAN_SOLO);
}






/************** addToHistory() *****************
 * Keeps track of the time inbetween notes being
 * played by a (live human) drummer. If it appears
 * that he's playing a roll or flam on a particular
 * drum (ie, a particular note #), then we want to
 * "soften" the attack of some of those hits. We can
 * do that with digitized drum waves by skipping
 * some of the beginning samples. This function only
 * timestamps each note, and decides what times
 * constitute a roll. The caller does the soften.
 */

static unsigned char addToHistory(register SOUNDDEVMIDIIN *	midiDev)
{
	register uint32_t			evtTime;
	register unsigned char	i, unused, earliest;
	register unsigned char	noteNum;
	unsigned char				ret;

	// Get current time from the beat thread. It's quicker
	// than asking the OS. Let the beat thread do the latter
	evtTime = get_current_clock();

	// See if this same note # has been played recently,
	// and if so, record the time inbetween that note
	// and this note happening
	i = unused = ret = 0;
	noteNum = midiDev->Data1;
	earliest = midiDev->PlayingTimes[0];
	for (; i<MIDIKEY_HISTORY ; i++)
	{
		// Same note?
		if (midiDev->PlayingKeys[i] == noteNum)
		{
			// Time diff less than 80 clock ticks = roll. Inform
			// caller of this "special condition" by setting
			// bit 7 of midi velocity (which is not normal. Me
			// doing it here for this purpose is the _only_
			// place it happens)
			if (evtTime - midiDev->PlayingTimes[i] < 80) ret = 0x80;
			unused = i;
			break;
		}

		if (midiDev->PlayingTimes[i] < earliest)
		{
			earliest = midiDev->PlayingTimes[i];
			unused = i;
		}
	}

	// Update our history
	midiDev->PlayingTimes[unused] = evtTime;
	midiDev->PlayingKeys[unused] = noteNum;

	return ret;
}

/*
#define MIDIVIEW_NOTEPLAY		(1 << 5)
#define MIDIVIEW_PGM				(2 << 5)
#define MIDIVIEW_CTL				(3 << 5)
#define MIDIVIEW_OTHER			(4 << 5)
#define MIDIVIEW_SYS				(5 << 5)
*/
/************** do_master_note() ***************
 *
 * RETURN: Bit #31 set if note consumed, or 0 if not.
 */

static uint32_t do_master_note(register unsigned char * msg, register unsigned char status)
{
	register uint32_t			mask;

	// Song sheet mode? If so, chord changing is controlled by the song
#ifndef NO_SONGSHEET_SUPPORT
	if (!isSongsheetActive())
#endif
	{
		// If no robots/humans sharing this chan, we use the entire range for chord
		// detection, and don't care about playing individual notes on instruments
		if (!(ChansInUseForRobots & (0x0001 << (status & 0x0F)))) goto chord;

#if !defined(NO_FULLKEY_MODEL) || !defined(NO_GTRCHORD_MODEL)
		// Full and Guitar models use the entire range for chords, but also
		// share this midi chan for chord detection
		if (AppFlags & (APPFLAG_GTRCHORD|APPFLAG_FULLKEY)) goto notake;
#endif

		// If the master chan is set the same as any of the robots/human, then we must
		// apply the split setting to determine the handling of this note event. For
		// drums/bass, this note must be below the split point. For guitar/pad/human,
		// this note must be above. Also, whether we then sound the note depends upon
		// Master Chan. For Master=Auto, the note is played (on the bass/drums/gtr/pad or
		// solo instrument). The note is then further used for chord detection if it's
		// below the split point. If Master=Basic, chord detection never happens.
		// For all other Master settings, chord detection doesn't happen if this note
		// isn't on the Master chan
		if (msg[0] < ((AppFlags & APPFLAG_2KEY) ? SplitPoint+1 : SplitPoint))
		{
			if (MasterMidiChan == 16)	// "Auto"
#if !defined(NO_FULLKEY_MODEL) || !defined(NO_GTRCHORD_MODEL)
notake:
#endif
				status = 0;
chord:	mask = midiChordTrigger(msg[0] + setTranspose(0xFE, 0 /* MIDITHREADID */), msg[1]);

#ifndef BB_NO_GUI
			if (PendingPtr) mask = 0x90;
#endif
			return status ? mask | 0x80000000 : mask;
		}
	}

	return CTLMASK_NONE;
}





/************** do_master_ctrl() ***************
 * Handles a MIDI CC event on the Master chan.
 */

static uint32_t do_master_ctrl(register unsigned char * msg)
{
	register uint32_t			mask;
	register unsigned char	data;

	mask = CTLMASK_NONE;
	data = msg[1];
	switch (msg[0])
	{
		case 1:
		{
			mask = tempoHandler(ACTION_FADER, data, MIDITHREADID);
			data = 0xA6;
			break;
		}
		case 7:
		{
			mask = miscHandler(ACTION_FADER|ACTION_SCALE, data, MIDITHREADID);
			data = 0xA7;
			break;
		}
		case 13:
		{
			mask = playHandler(ACTION_ONOFFSWITCH, data, MIDITHREADID);
			data = 0xA8;
			break;
		}
		case 7+32:
		{
			msg[0] = 7;
			return -1;
		}
		case 64:
		{
			mask = set_sustain(&RobotInfo[MUSICIAN_SOLO], data > 63 ? ROBOTINFO_SUSPEDAL : 0, MIDITHREADID);
			data = 0xA9;
			break;
		}
		case 65:
		{
			mask = (0x01 << MUSICIAN_SOLO);
			if (data > 63) LegatoPedal |= mask;
			else LegatoPedal &= ~mask;
			data = 0xAA;
			break;
		}
		case 66:
		{
			mask = set_vol_boost(&RobotInfo[MUSICIAN_SOLO], 2, MIDITHREADID);
			data = 0xAB;
			break;
		}
		case 67:
		{
			play_beat(1, MIDITHREADID);
			data = 0xAC;
			break;
		}
		case 69:
		{
			PlayFlags |= PLAYFLAG_FILLPLAY;
			data = 0xAD;
			break;
		}
		case 80:
		{
			mask = reverbHandler(ACTION_ONOFFSWITCH, data, MIDITHREADID);
			data = 0xAE;
			break;
		}
		case 91:
		{
			mask = reverbHandler(ACTION_FADER|ACTION_SCALE, data, MIDITHREADID);
			data = 0xAF;
			break;
		}
		case 96:
		{
			mask = transposeHandler(ACTION_INCBUTTON, 0, MIDITHREADID);
			data = 0xB0;
			break;
		}
		case 97:
		{
			mask = transposeHandler(ACTION_DECBUTTON, 0, MIDITHREADID);
			data = 0xB1;
			break;
		}
		case 121:
		{
			allNotesOff(MIDITHREADID);
			data = 0xB2;
			break;
		}
		default:
			data = 0xB3;
	}

#ifndef BB_NO_GUI
	if (PendingPtr) mask = data;
#endif
	return mask;
}





/************** do_master_pgm() ***************
 * Handles a MIDI Program event on the Master chan.
 */

static uint32_t do_master_pgm(register unsigned char pgm)
{
	register uint32_t			mask;
	register unsigned char	data;

	// For program change on the Master chan, select among styles,
	// songsheets, patches, pads, basses, and drum kits in that order

	mask = CTLMASK_NONE;

	// Styles
	data = 0xA0;
	if (pgm >= getNumOfStyles())
	{
		pgm -= getNumOfStyles();
		data++;

#ifndef NO_SONGSHEET_SUPPORT
		// Songsheets
		if (pgm >= SongNumOfItems)
		{
			pgm -= SongNumOfItems;
			data++;
#endif
			// Solo patches
			if (pgm >= RobotInfo[MUSICIAN_SOLO].NumOfInstruments)
			{
				pgm -= RobotInfo[MUSICIAN_SOLO].NumOfInstruments;
				data++;

				// Pads
				if (pgm >= 4)
				{
					pgm -= 4;
					data++;

					// Basses
					if (pgm >= RobotInfo[MUSICIAN_BASS].NumOfInstruments)
					{
						pgm -= RobotInfo[MUSICIAN_BASS].NumOfInstruments;
						data++;

						// Kits
						mask = setInstrumentByNum(&RobotInfo[MUSICIAN_DRUMS], SETINS_BYINDEX | SETINS_SHOWHIDDEN | (MIDITHREADID << 24) | pgm);
					}
					else
						mask = setInstrumentByNum(&RobotInfo[MUSICIAN_BASS], SETINS_BYINDEX | SETINS_SHOWHIDDEN | (MIDITHREADID << 24) | pgm);
				}
				else
					mask = changePadInstrument(pgm | ((uint32_t)MIDITHREADID << 24));
			}
			else
				mask = setInstrumentByNum(&RobotInfo[MUSICIAN_SOLO], SETINS_BYINDEX | SETINS_SHOWHIDDEN | (MIDITHREADID << 24) | pgm);
#ifndef NO_SONGSHEET_SUPPORT
		}
		else
			mask = selectSongSheet(pgm + 1, MIDITHREADID);
#endif
	}
	else
		mask = change_style(pgm, 0, MIDITHREADID);

#ifndef BB_NO_GUI
	if (PendingPtr)
	{
		PendingPtr[2] = pgm;
		mask = data;
	}
#endif
	return mask;
}



// Cancel any tap tempo in progress
uint32_t cancel_midi_taptempo(void)
{
	if (NumOfTaps)
	{
		NumOfTaps = 0;
#ifndef BB_NO_GUI
		if (isMainScreen()) return CTLMASK_TEMPO;
#endif
	}

	return 0;
}


static uint32_t do_drum_note(register SOUNDDEVMIDIIN *, register unsigned char);
static uint32_t do_bass_note(register SOUNDDEVMIDIIN *);
static uint32_t individualCtlr(register ROBOT_INFO *, register SOUNDDEVMIDIIN *);
static uint32_t findMidiSysCmd(register unsigned char, unsigned char *);
static ACTIONINSTANCE * findMidiCmd(unsigned char *, register unsigned char);

#ifndef NO_SEQ_IN_SUPPORT
static const unsigned char	SeqStatus[] = {0x90, 0x80, 0xA0, 0x00, 0xB0, 0xC0, 0xD0, 0xE0};
#endif

/******************** midiInThread() **********************
 * A secondary thread that handles MIDI controller input.
 * Supports both ALSA Seq API, and RawMidi API. Only one of
 * those 2 is used at any given time.
 */

static void * midiInThread(void * arg)
{
	register SOUNDDEVMIDIIN *	midiDev;
	unsigned char					runningCount;

	midiDev = (SOUNDDEVMIDIIN *)arg;
	midiDev->RunningStatus = 0x90;
	runningCount = 2;

	// Set the priority to slightly less than audio thread (AudioPlay.c), but same
	// as Beat Play thread (AccompSeq.c), and higher than gui thread
	set_thread_priority();

//	arg = GuiWinSignal(GuiApp, 0, 0);
	midiDev->MidiInSigHandle = arg = (void *)MIDITHREADID;

	for (;;)
	{
		unsigned char *	inBufEnd;

		// Wait for some midi input from controller
		epoll_wait(midiDev->MidiEventHandle, &midiDev->Event, 1, -1);

		// Main thread wants us to terminate?
		if (/* midiDev->Event.data.fd == midiDev->MidiEventQueue && */ (midiDev->Info.DevFlags & DEVFLAG_QUIT)) break;

		// If an ALSA SEQ device, convert its dreadful data format into standard MIDI msgs
#ifndef NO_SEQ_IN_SUPPORT
		if (midiDev->Info.DevType == DEVTYPE_SEQ)
		{
			snd_seq_event_t *ev;

			inBufEnd = &midiDev->InputBuffer[0];
			do
			{
				if (snd_seq_event_input((snd_seq_t *)midiDev->Info.Handle, &ev) < 0) break;

				if (ev->type >= SND_SEQ_EVENT_START && ev->type <= SND_SEQ_EVENT_STOP)
					*inBufEnd++ = SysStatus[ev->type - SND_SEQ_EVENT_START];
				if (ev->type >= SND_SEQ_EVENT_NOTEON && ev->type <= SND_SEQ_EVENT_PITCHBEND)
				{
					*inBufEnd++ = SeqStatus[ev->type - SND_SEQ_EVENT_NOTEON] | ev->data.control.channel;
					if (ev->type <= SND_SEQ_EVENT_KEYPRESS)
					{
						*inBufEnd++ = ev->data.note.note;
						*inBufEnd++ = ev->data.note.velocity;
					}
					else if (ev->type <= SND_SEQ_EVENT_CHANPRESS)
					{
						if (ev->type < SND_SEQ_EVENT_PGMCHANGE)
							*inBufEnd++ = (unsigned char)ev->data.control.param;
						*inBufEnd++ = (unsigned char)ev->data.control.value;
					}
					else
					{
						register unsigned short		val;

						val = ev->data.control.value + 8192;
						*inBufEnd++ = (unsigned char)(val >> 7);
						*inBufEnd++ = (unsigned char)(val & 0x7F);
					}
				}

				snd_seq_free_event(ev);
			} while (inBufEnd < &midiDev->InputBuffer[32 - 3]);
		}
		else
#endif
		{
			register int				count;

			if ((count = snd_rawmidi_read((snd_rawmidi_t *)midiDev->Info.Handle, &midiDev->InputBuffer[0], sizeof(midiDev->InputBuffer))) < 0) count=0;
			inBufEnd = &midiDev->InputBuffer[count];
		}

		{
		unsigned char *				inBuf;
		register unsigned char		status;

		inBuf = &midiDev->InputBuffer[0];
next_in:
		while (inBuf < inBufEnd)
		{
			// Move the byte to the head of the buffer, so when we have a complete msg,
			// the 2 or 3 bytes are RunningStatus/Data1/InputBuffer[0]
			midiDev->InputBuffer[0] = status = *inBuf++;

			// Status byte?
			if (status & 0x80)
			{
				// Is it MIDI System realtime/common/exclusive msg?
				if (status >= 0xF0)
				{
					// Ignore active sense
					if (status == 0xFE) goto next_in;

					if (status != 0xF0 && status != 0xF7)
					{
						register uint32_t		mask;

						// Let other threads know that I'm awake and processing midi input
						if (__atomic_or_fetch(&midiDev->Info.Lock, MIDITHREADID, __ATOMIC_RELAXED) != MIDITHREADID) goto next_byte;

						// Does some thread want to siphon this msg?
						if (midiDev->SiphonFunc) goto siphon;
resumeSys:
#ifndef NO_MIDICLOCK_IN
						if (is_midiclock())
						{
							mask = CLOCKTHREADID;
							switch (status)
							{
								case 0xf8:
								{
									advance_midiclock();
									goto next_byte;
								}
								case 0xfa:
								case 0xfb:
									goto start;
								case 0xfc:
									goto stop;
							}
						}
#endif
						// Ignore MIDI Clock
						if (status == 0xF8) goto next_byte;

						// Has the user mapped this msg to some action?
#ifndef BB_NO_GUI
						if ((mask = findMidiSysCmd(status, 0)))
							requestGuiUpdate(mask, MIDITHREADID);
						else
#else
						if (!(mask = findMidiSysCmd(status, 0)))
						{
#endif
						// If MIDI Start,Stop,Continue, then implement it when
						// using internal clock, unless user assigned it otherwise
						// above
#ifndef NO_MIDICLOCK_IN
						if (!is_midiclock())
#endif
						{
							mask = MIDITHREADID;
							switch (status)
							{
								case 0xfa:
								case 0xfb:
								{
start:							start_play(0, mask);
									goto next_byte;
								}
								case 0xfc:
								{
stop:								stop_play(0, mask);
									goto next_byte;
								}
							}
#ifdef BB_NO_GUI
							}
#endif
						}
					}

					// We have no further use for realtime/common/exclusive msgs,
					// so skip any following data bytes (except wrt realtime msgs)
					if (midiDev->InputBuffer[0] < 0xF8) midiDev->RunningStatus = 0;
next_byte:
					// Let other threads know I'm done processing midi, and going to sleep
					__atomic_and_fetch(&midiDev->Info.Lock, ~MIDITHREADID, __ATOMIC_RELAXED);
				}
				else
				{
					// We have the start of a midi msg.

					// Update running status, and the count of data bytes we expect will follow
					midiDev->RunningStatus = status;
					runningCount = (status >= 0xC0 && status <= 0xDF ? 1 : 2);
				}

				goto next_in;
			}

			// Get any Midi data byte(s)

			// Are we ignoring this msg? (status == 0)
			if ((status = midiDev->RunningStatus))
			{
				// Check if we are now starting a new msg via running status
				if (!runningCount) runningCount = (status >= 0xC0 && status <= 0xDF ? 1 : 2);

				// Do we have a complete MIDI msg?
				if (--runningCount)
				{
					// Not yet finished fetching this midi msg. Store first data byte
					// and then proceed to retrieve the next byte
					midiDev->Data1 = midiDev->InputBuffer[0];
				}
				else
				{
					// We got a complete MIDI msg now. Proceed to process it
					if (status >= 0xC0 && status <= 0xDF) midiDev->Data1 = midiDev->InputBuffer[0];

					// Change note-off to note-on 0 vel, retaining midi chan
					if (status < 0x90)
					{
						status |= 0x90;
						midiDev->InputBuffer[0] = 0;
					}

					if (__atomic_or_fetch(&midiDev->Info.Lock, MIDITHREADID, __ATOMIC_RELAXED) != MIDITHREADID) goto next_byte;

					// ====================== MIDI callback ======================
					// Does another thread want to siphon this msg? If so, call that siphon function. It
					// will do something with this midi msg, then report back what it wants us to do
					if (midiDev->SiphonFunc)
					{
						register MIDIINSIPHON *	func;

siphon:				if ((func = midiDev->SiphonFunc(arg, status >= 0xF0 ? &midiDev->InputBuffer[0] : &midiDev->RunningStatus)) != (MIDIINSIPHON *)-1)
						// RETURN: -1 means siphon this message, 1 means process the message as usual, 0 or
						// a ptr to some MIDIINSIPHON means to change the state of siphon (where 0 is remove
						// siphon)
						{
							if (func == (MIDIINSIPHON *)1)
							{
								// Other thread wants us to proceed with processing the msg
								// as we normally would
								if (status > 0xF0) goto resumeSys;
								goto resume;
							}

							// Other thread wants us to remove/change its siphon handler
							midiDev->SiphonFunc = func;
						}

						// Other thread wants us to skip processing this msg. (ie The thread stole
						// this msg from us)
						goto next_byte;
					}

					// =======================================
					// Master chan Command Note mode, and note, handling
					// =======================================
					{
					register uint32_t			mask;
					register unsigned char	chan;

resume:			chan = status & 0x0f;
					mask = 0;

					// If wind or drum pad model, then we deduce the chord from the message's data val
					#if !defined(NO_DRUMPAD_MODEL) || !defined(NO_WINDCTL_MODEL)
					if ((AppFlags & (APPFLAG_DRUMPAD|APPFLAG_WINDCTL)) && (MasterMidiChan > 15 || MasterMidiChan == chan))
					{
						if (ChordTrigger == (status & 0xf0)) goto ctl;
						if ((status & 0xf0) == 0xB0 && ChordTrigger == midiDev->Data1)
						{
							midiDev->Data1 = midiDev->InputBuffer[0];
ctl:						chan = (midiDev->Data1 % 12) + 24;
							if (chan < 28) chan += 12;
							midiDev->Data1 /= 12;
							mask = pickChord(chan, midiDev->Data1, MIDITHREADID);
							#ifndef BB_NO_GUI
							if (PendingPtr) mask = 0x90;
							goto saveview;
							#else
							goto next_byte;
							#endif
						}
					}
					#endif
					{
					register ACTIONINSTANCE *	entry;

					if (status < 0xA0)
					{
						// If master channel is "Auto" or "Basic", then chords/cmds depend upon the Cmd Switch
						// Note, and Split Note
						mask = 0;
						if (MasterMidiChan > 15)
						{
							// User sets up "Setup -> Commands -> Switch Note" to designate a
							// note that switches the Master chan between invoking assigned actions, or playing chords
							if (midiDev->Data1 == CmdSwitchNote)
							{
								// The switch note is being released?
								if (!midiDev->InputBuffer[0])
								{
									// If always on, just drop out of browse mode
									if (AppFlags4 & APPFLAG4_CMD_ALWAYS_ON)
										MidiCmdMode = ~0x01;
									else
									{
										// Has browsing occurred?
										if (MidiCmdMode & 0x04)
										{
											// Yes, so we simply end browsing mode, but don't end
											// Command Note mode. If no feedback, we need to clear
											// the menubar
											MidiCmdMode = 0x01;
										}

										// If not CMD_ALWAYS_ON, we switch in/out of Command Note mode. Otherwise, we just switch browsing
										if ((MidiCmdMode ^= 0x03))
										{
											if (!(AppFlags4 & APPFLAG4_CMD_NOSTATUSBAR)) goto next_byte;
										}
									}
								}

								else
									MidiCmdMode |= 0x01;

								status = MidiCmdMode ? 0xC1 : 0xC0;
								#ifndef BB_NO_GUI
								set_cmd_menubar();
								goto saveview;
								#else
								NumOfTaps = 0;
								goto next_byte;
								#endif
							}

							mask = MidiCmdMode;
						}

						// If master chan = 1 to 16, then notes on this channel always play only chords,
						// and solo chan is always the solo patch (plus split/layer) only
						// If master chan = 1 to 15 (0x0 to 0xE), then notes on Master Chan + 1 always issue note cmds
						else if (MasterMidiChan == chan) goto mchrds;
						else if (chan != MasterMidiChan + 1) goto robotnote;
						else mask = 0x80000002;

						// ===================================
						// If we're in Command Note mode, notes below CmdSwitchNote (or above CmdSwitchNote+88) are handled normally
						// Unless master chan != Auto/Basic).
						if (mask && midiDev->Data1 > CmdSwitchNote && midiDev->Data1 < CmdSwitchNote + 88)
						{
							entry = (ACTIONINSTANCE *)(&CommandKeyAssigns[((midiDev->Data1 - 1) - CmdSwitchNote) * 3]);

							// This note has an assigned action? If not, handled normally
							if (entry->CatIndex != 0xFF)
							{
								// If browsing (command switch note-off not yet received), always display the description, but
								// don't execute the command. If statusbar on, display the description, and execute the
								// command. If a user panel is not being displayed, we ignore issuing the cmd or displaying
								// the description
								#ifndef BB_NO_GUI
								if ((mask & 0x01) || !(AppFlags4 & APPFLAG4_CMD_NOSTATUSBAR))
								{
									if (midiDev->Data1 != BrowsedNote)
									{
										BrowsedNote = midiDev->Data1;
										if (isMainScreen())
										{
											makeCmdStr(&ActionCategory[entry->CatIndex], &DescBuf[0], entry->Action);
											if (entry->Action >= ACTION_FADER) sprintf(&DescBuf[strlen(&DescBuf[0])], "%u", entry->LastValue);
											setMainSignal(CTLMASK_CMDNOTEBROWSE, MIDITHREADID);
										}
									}
								}
								#endif

								if (!(mask & 0x01) &&
									(entry->Action >= ACTION_FADER || midi_btn(entry, midiDev->InputBuffer[0] ? 127 : 0)))
								{
									status = midiDev->Data1 - CmdSwitchNote;	// 0-based index
									goto notecmd;
								}

								goto next_byte;
							}
						}

						// ===================================
						// Cancel any tap tempo in progress
mchrds:				mask = cancel_midi_taptempo();

						// If the Master chan is set to "Auto" (16) or "Basic" (17), then all received
						// note events are automatically routed to the Human Solo chan, and all
						// other (non-note) evts handled globally (as if received on the Master chan)
						if (MasterMidiChan > 15)
						{
							chan = RobotInfo[MUSICIAN_SOLO].MidiChan;
							status = (status & 0xf0) | chan;

							// For "Basic", chords are not triggered by notes. Controller plays solo patch only,
							// possibly with split bass and pad layer
							if (MasterMidiChan > 16 ||

								// If "Auto" with split on, don't play rubato chords when play is stopped
								(!BeatInPlay && (AppFlags & (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO)))) goto robotnote;
						}

						// Check for chord triggering
						if ((mask |= do_master_note(&midiDev->Data1, status)) & 0x80000000)
						{
							#ifndef BB_NO_GUI
							mask &= 0x7fffffff;
							if ((MidiViewInPtr = PendingPtr)) goto sigview;
							goto sigmain;
							#else
							goto next_byte;
							#endif
						}

						// If not a chord trigger, or note command, then "Auto" and "Basic" use this
						// note to play the solo instrument
						if (MasterMidiChan > 15) goto robotnote;

						// All other Master MIDI chans ignore this note
						goto next_byte;
					}

					// Not a note

					// ================================================
					// See if this midi msg is mapped to an action. If so, execute it
					// ================================================
					if ((chan & ChansInUseForCmds) && (entry = findMidiCmd(&midiDev->Data1, status)))
					{
#ifndef BB_NO_GUI
						if (entry == (ACTIONINSTANCE *)-1)
							status = 0;
						else
						{
							// If MIDI Test screen is being shown, then there are no gui ctls displayed that
							// need updating. Instead, we need to store the index of the ACTIONINSTANCE we just
							// executed, as well as the midi msg that triggered it
							status = (unsigned char)(entry - EntryList[1]) + 1;
#else
						if (entry != (ACTIONINSTANCE *)-1)
						{
#endif
							register ACTION_FUNC *	func;

notecmd:					func = ActionCategory[entry->CatIndex].Func;
							mask = func(entry->Action & (~ACTION_RANGELIMIT), entry->LastValue, MIDITHREADID);

							// If not TAP tempo, abort any current tap processing
							if (func != &tempoHandler || entry->Action != (ACTION_INCBUTTON|ACTION_2))
								mask |= cancel_midi_taptempo();
						}

saveview:
#ifndef BB_NO_GUI
						if ((MidiViewInPtr = PendingPtr))
						{
sigview:					MidiViewInPtr[3] = status;
							setMainSignal(CTLMASK_MIDIVIEWMSG, MIDITHREADID);
							mask = 0;
						}
sigmain:				if (mask) requestGuiUpdate(mask, MIDITHREADID);
#endif
						goto next_byte;
					}
					} // register ACTIONINSTANCE *	entry;

					// ================================================
					// Master chan handling of non-note event
					// ================================================
					if (MasterMidiChan > 15 || MasterMidiChan == chan)
					{
						switch (status >> 4)
						{
							case 0x0B:
								mask = do_master_ctrl(&midiDev->Data1);
								break;

							// For program change on the Master chan, select among styles,
							// songsheets, patches, pads, basses, and drum kits in that order
							case 0x0C:
								mask = do_master_pgm(midiDev->Data1);

							// Note: no default handling for AFT, PRESS, and PWL on Master channel
						}

						// -1 means "I didn't handle it. Check the individual robot handlers
						if (mask != (uint32_t)-1)
						{
final:					status = (unsigned char)mask;
							mask |= cancel_midi_taptempo();
							goto saveview;
						}

						mask = cancel_midi_taptempo();
					}

					// ===========================
					// Non-note for Drums/Bass/Guitar/Pad/Solo
					// ===========================
					if (!(chan & ChansInUseForRobots)) goto next_byte;
					{
					register ROBOT_INFO *	robotInfo;

					robotInfo = &RobotInfo[0];
					do
					{
						if (robotInfo->MidiChan == chan && robotInfo->PlayDev)
						{
							switch (status >> 4)
							{
								case 0x0B:
								{
									mask = individualCtlr(robotInfo, midiDev);
									break;
								}

								// Pgm Change
								case 0x0C:
								{
									mask = setInstrumentByNum(robotInfo, 0x00ffff00 | (MIDITHREADID << 24) | midiDev->Data1);
#ifndef BB_NO_GUI
									if (PendingPtr) mask = 0xBF;
#endif
//									break;
								}
							}
						}
					} while (++robotInfo <= &RobotInfo[MUSICIAN_SOLO]);
					}

					if (mask) goto final;

					// ===========================
					// Note handling for Drums/Bass/Guitar/Pad/Solo
					// ===========================
					{
					register ROBOT_INFO *	robotInfo;

robotnote:		robotInfo = &RobotInfo[MUSICIAN_DRUMS];
					do
					{
						// Determine who it's for: Drummer, Bass, Guitar, Pad, and/or Human

						// For drums, we allow controller, and poly aftertouch, msgs to trigger drum notes, since
						// lots of electronic pads offer this option. The exception is MIDI bank select controllers
						// (#0 and #32), which we use in conjunction with MIDI program change to select kits
						if (status < (robotInfo->Musician ? 0xA0 : 0xC0) &&

							// If a musician is disabled ("Playback Device = Off"), his instrument doesn't play at all
							robotInfo->PlayDev)
						{
							if (robotInfo->Musician == MUSICIAN_SOLO)
							{
								// If Master chan is AUTO, then we must honor the SplitPoint, unless FULL/GTR modes
								if (robotInfo->MidiChan == chan && ((AppFlags & (APPFLAG_GTRCHORD|APPFLAG_FULLKEY)) ||
									midiDev->Data1 >= ((AppFlags & APPFLAG_2KEY) ? SplitPoint+1 : SplitPoint)))
								{
									// Output to MIDI module or internal synth
									if (!midiDev->InputBuffer[0])
										stopSoloNote(midiDev->Data1  | (MIDITHREADID << 24) | (MUSICIAN_SOLO << 16));
									else
										startSoloNote(midiDev->Data1 | (((uint32_t)apply_vel_curve(midiDev->InputBuffer[0])) << 8) | (MIDITHREADID << 24) | (MUSICIAN_SOLO << 16));

									mask |= 0x88;
								}
							}

							else if ((MasterMidiChan > 15 || robotInfo->MidiChan == chan) &&

									// A robot's instrument can be played live only if that robot is muted, or play has stopped
									(!BeatInPlay || (TempFlags & (APPFLAG3_NODRUMS << robotInfo->Musician))))
							{
								// If same channel as solo (or Master=AUTO), then we must honor the SplitPoint
								if (chan == RobotInfo[MUSICIAN_SOLO].MidiChan)
								{
									if (!robotInfo->Musician)
									{
										// Note # within the lower split range (Setup -> Human -> Controller -> Split)?
										if (midiDev->Data1 < SplitPoint &&

											// ..."Setup -> Human -> Solo Instrument -> Lower Split" == "Drums"
											(AppFlags & (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO)) == (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO))
										{
											goto play_dr;
										}
									}
									else if (robotInfo->Musician == MUSICIAN_BASS)
									{
										// Bass Split is where the lower note range of the user's controller plays one of the bass
										// patches, while the upper range simultaneously plays other patches. Typically this is useful to a
										// keyboardist who wants to play "left-hand bass" (instead of using BackupBand's robot bassist).

										// Note # within the split range?
										if (midiDev->Data1 < SplitPoint)
										{
											// "Lower Split" is "Bass", or "Legato Bass" (not "Off" or "Drums")?
											switch (AppFlags & (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO))
											{
												case APPFLAG_BASS_ON:
												case APPFLAG_BASS_LEGATO:
												{
													// Apply velocity curve
													midiDev->InputBuffer[0] = apply_vel_curve(midiDev->InputBuffer[0]);
													goto play_ba;
												}
											}
										}
									}
									else if (midiDev->Data1 >= ((AppFlags & APPFLAG_2KEY) ? SplitPoint+1 : SplitPoint))
									{
										if ((AppFlags4 & APPFLAG4_UPPER_PAD) && robotInfo->Musician == MUSICIAN_PAD) goto play_pad;
									}
								}

								else switch (robotInfo->Musician)
								{
									case MUSICIAN_DRUMS:
play_dr:								mask |= do_drum_note(midiDev, status);
										break;
									case MUSICIAN_BASS:
play_ba:								mask |= do_bass_note(midiDev);
										break;
									case MUSICIAN_PAD:
									{
										// The background pad can be played by either a robot musician, or the user. When played by the
										// robot, he simply holds sustained chords. When played by the user, the pad patch (ie, strings,
										// brass, or organ) plays the same notes as (doubles) whatever other patch the user is playing
										// on the upper range of his controller. Typically this is used to "layer" sounds, such as strings
										// beneath piano. The user chooses who plays the background pad by setting "Setup -> Human ->
										// Upper Layer" to either "Pad" (user) or "Off" (robot).
										//
										// Regardless of who plays it, the background pad itself is turned on/off via the four buttons
										// labeled "None", "Strings", "Brass", and "Organ" on the main screen (under "Background pad").
play_pad:							if (!midiDev->InputBuffer[0])
											stopSoloNote(midiDev->Data1 | (MIDITHREADID << 24) | (MUSICIAN_PAD << 16));
										else
											startSoloNote(midiDev->Data1 | (((uint32_t)apply_vel_curve(midiDev->InputBuffer[0])) << 8) | (MIDITHREADID << 24) | (MUSICIAN_PAD << 16));
										mask |= 0x84;
									}
								}
							}
						}
					} while (++robotInfo <= &RobotInfo[MUSICIAN_SOLO]);
					}

#ifndef BB_NO_GUI
					if (!PendingPtr) mask = 0;
#endif
					goto final;
					} // resume:
				}	// Completed midi msg
			}	// Ignoring msg
		} // while (inBuf < inBufEnd)
		}
	} // for (;;)

//	GuiWinSignal(GuiApp, arg, 0);

	__atomic_and_fetch(&midiDev->Info.Lock, ~MIDITHREADID, __ATOMIC_RELAXED);
	midiDev->MidiInThread = 0;
	return 0;
}




static uint32_t do_drum_note(register SOUNDDEVMIDIIN * midiDev, register unsigned char status)
{
	register unsigned char	noteNum;

	noteNum = midiDev->Data1;
	if (status < 0xB0)
	{
		if (status >= 0xA0)
		{
			status = PLAYZONEFLAG_TOUCH_TRIGGER;
			goto drum;
		}

		// For drums, the "Internal Synth" ignores Note-off, and note #0 has a reserved use in startDrumNote()
		if (midiDev->InputBuffer[0] && midiDev->Data1)
		{
			midiDev->InputBuffer[0] |= addToHistory(midiDev);
			status = 0;
drum:		if ((AppFlags & (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO)) == (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO))
				noteNum += (34 - BassOct);
			if (!startDrumNote((uint32_t)noteNum | ((uint32_t)midiDev->InputBuffer[0] << 8) | ((uint32_t)status << 16) | ((uint32_t)MIDITHREADID << 24))) goto good;
		}
	}

	else switch (noteNum)
	{
		// Bank select doesn't trigger notes
//		case 0:
//		case 7:
//		case 32:
//			break;

		// Pedal CC? Tell startDrumNote to do some intelligent modeling
		// of hihat behavior
		case 4:
			noteNum = 0;

		// All other controllers trigger notes
		default:
			if (!startDrumNote((uint32_t)noteNum | ((uint32_t)midiDev->InputBuffer[0] << 8) | ((uint32_t)PLAYZONEFLAG_CC_TRIGGER << 16) | ((uint32_t)MIDITHREADID << 24)))
good:			return 0x81;
	}

	return 0;
}






static uint32_t do_bass_note(register SOUNDDEVMIDIIN * midiDev)
{
	register unsigned char noteNum;

	// Apply user's "key transpose" setting
	noteNum = midiDev->Data1 + (setTranspose(0xFE, 0 /* MIDITHREADID */) + (28 - BassOct));

	if (midiDev->InputBuffer[0])
		startBassNote(noteNum, midiDev->InputBuffer[0], MIDITHREADID);

	// Ignore ntf if legato bass
	else if (!(AppFlags & APPFLAG_BASS_LEGATO))
		stopBassNote(noteNum, MIDITHREADID);

	// Just siphoned this note for bass
	return 0x82;
}





static uint32_t individualCtlr(register ROBOT_INFO * robotInfo, register SOUNDDEVMIDIIN * midiDev)
{
	register uint32_t	mask;

	mask = 0;
	switch (midiDev->Data1)
	{
		case 0:
		case 32:
		{
			// Save bank select controller for the above musician
			robotInfo->BankNums[(midiDev->Data1 ? 1 : 0)] = midiDev->InputBuffer[0];
#ifndef BB_NO_GUI
			if (PendingPtr) mask = 0xB5;
#endif
			goto sendmidi;
		}

		case 0x07:
		{
			// Volume
			mask = set_instrument(robotInfo, (ACTION_FADER+2)|ACTION_SCALE, midiDev->InputBuffer[0], MIDITHREADID);
#ifndef BB_NO_GUI
			if (PendingPtr) mask = 0xB6;
#endif
			break;
		}

		case 11:
		{
			// Save expression controller for the above musician
			set_expression(robotInfo, midiDev->InputBuffer[0]);
#ifndef BB_NO_GUI
			if (PendingPtr) mask = 0xB7;
#endif
			break;
		}

		case 64:
		{
			mask = set_sustain(robotInfo, midiDev->InputBuffer[0] > 63 ? ROBOTINFO_SUSPEDAL : 0, MIDITHREADID);
#ifndef BB_NO_GUI
			if (PendingPtr) mask = 0xB8;
#endif
			break;
		}

		case 65:
		{
			set_legato(robotInfo, midiDev->InputBuffer[0] > 63 ? ROBOTINFO_LEGPEDAL : 0, MIDITHREADID);
#ifndef BB_NO_GUI
			if (PendingPtr) mask = 0xAA;
#endif
			break;
		}

		default:
		{
			register SOUNDDEV *		sounddev;

sendmidi:
			sounddev = robotInfo->PlayDev;

			// Output to external MIDI software/hardware if chosen by user
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
			if (sounddev->DevType >= DEVTYPE_RAWMIDI)
#endif
			{
				register uint32_t		args;

				args = midiDev->RunningStatus;
				args |= (args >= 0xC0 && args <= 0xDF) ? 0x00800000 : ((uint32_t)midiDev->InputBuffer[0] << 16);
				args |= ((uint32_t)midiDev->Data1 << 8);
				sendMidiMsg(robotInfo, MIDITHREADID, args);
			}
#endif
			break;
		}
	}

 	return mask;
}




/****************** findMidiSysCmd() ****************
 * Looks through the list of assignable actions for
 * one that is assigned to the specified MIDI realtime
 * message.
 *
 * RETURN: A bitmask of CTLID_xxx values for gui ctls
 * whose value has changed.
 *
 * Note: A realtime message can be mapped to more than
 * 1 action.
 */

static uint32_t findMidiSysCmd(register unsigned char status, unsigned char * op)
{
	register uint32_t		mask;

	if (op) *op = 0xFF;
	mask = 0;

	// Realtime/common support only Pedal, OnOffSwitch, On, or Off modes, and status matches
	// either Msg.Midi.Low (On) or Msg.Midi.High (Off)
	if (status > 0xF8)
	{
		register ACTIONINSTANCE *	entry;

		entry = EntryList[1];
		while ((char *)entry < (char *)EntryList[1] + EntryListSize[1])
		{
			register unsigned char val;

			if (entry->Midi.High == status)
			{
				if ((entry->Action & 0x03) == ACTION_PEDAL)
				{
					val = 0;
					goto found;
				}
			}
			if (status == entry->Midi.Low)
			{
				val = 1;
				switch (entry->Action & 0x03)
				{
					case ACTION_ONOFFSWITCH:
					{
 						val = entry->LastValue ^ 1;
						break;
					}

					case ACTION_DECBUTTON:
						val = 0;
    			}

found:		if (op)
				{
					*op = (unsigned char)(entry - EntryList[1]);
					break;
				}

				entry->LastValue = val;
				mask |= ActionCategory[entry->CatIndex].Func(entry->Action, val, MIDITHREADID);
			}

			entry++;
		}
	}

	return mask;
}


static unsigned char midi_btn(register ACTIONINSTANCE * entry, register unsigned char val)
{
	// Values < 64 = Off (0), above 63 = On (1)
	if (val < 64)
	{
		// Only ACTION_PEDAL actions use off value. Other actions react only to on
		if ((entry->Action & 0x03) != ACTION_PEDAL) return 0;
		goto off;
	}

	val = 1;
	switch (entry->Action & 0x03)
	{
		case ACTION_ONOFFSWITCH:
		{
			// An ONOFFSWITCH action flips the previously received value
			val = entry->LastValue ^ 1;
			break;
		}

		case ACTION_DECBUTTON:
		{
			// A DECBUTTON reacts only to an on value, but considers it as off
off:		val = 0;
		}
	}

	// Save the value so caller can pass it to the action's handler. Also
	// ONOFFSWITCH will need it
	entry->LastValue = val;
	return 1;
}



/****************** findMidiCmd() ****************
 * Looks through the list of assignable actions for
 * one that is assigned to the received MIDI message.
 *
 * RETURN: Ptr to the ACTIONINSTANCE for the
 * matching action, or 0 if no match.
 */

static ACTIONINSTANCE * findMidiCmd(unsigned char * msg, register unsigned char status)
{
	register ACTIONINSTANCE *	entry;

	if ((entry = EntryList[1]))
	{
		register char *			end;
		register unsigned char	cmd, id;

		end = ((char *)EntryList[1] + EntryListSize[1]);

		// Pgm/ChanPress match only the status and data1 value. MIDI cmd ID = 0.
		// PitchWhl matches only status and MSB value. MIDI cmd ID = 0.
		id = msg[0];
		cmd = msg[1];
		if (status >= 0xC0)
		{
			id = 0;
			cmd = msg[0];
		}

		while ((char *)entry < end)
		{
			if (entry->Midi.Status == status && entry->Midi.Id == id)
			{
				// ========================
				// An action that uses a range of values (fader)
				if (entry->Action >= ACTION_FADER)
				{
					// Pgm Change and Channel Pressure can optionally have a low/high range
					if (!(entry->Action & ACTION_RANGELIMIT)) goto used;

					if	(cmd >= entry->Midi.Low && cmd <= entry->Midi.High)
					{
						if (ActionCategory[entry->CatIndex].Properties & ACTIONPROP_SCALE_0) cmd -= entry->Midi.Low;
						goto used;
					}

					// If we didn't match the range, then keep checking the assigns in
					// case there's some other one that falls within our desired range
				}

				// =======================
				// Assigning to On/Off btn/pedal, or toggle switch. (ie, value must
				// be translated to 0 or 1)
				else
				{
					// If user chose a range limit (Pgm and Chan Press only), then
					// ignore any data value outside the range. Then scale the range
					// around 64 (64 is center of range)
					if (entry->Action & ACTION_RANGELIMIT)
					{
						if	(cmd > entry->Midi.High || cmd < entry->Midi.Low) goto next;
						cmd = (64 - ((entry->Midi.High - entry->Midi.Low) / 2)) + (cmd - entry->Midi.Low);
					}

					if (midi_btn(entry, cmd))
used:					return entry;
					return (ACTIONINSTANCE *)-1;
				}
			}

next:		++entry;
		} // while
	}	// Not NTN

	// No assignment
	return 0;
}








#ifndef BB_NO_GUI

// ===========================================
// MIDI Input Viewer
// ===========================================

static void midiViewPause(register unsigned char pauseFlag)
{
	midiViewClear();
	if (pauseFlag) MidiViewFlags |= MIDIVIEW_PAUSED;
}

void startMidiTest(void)
{
	GuiMsgFunc = &handleMidiView;
	init_midiview(0);
	GuiApp->SelectedCtl = &ReturnCtl.Ctl;
	GuiApp->SelectedSubCtl = 0;
	GuiApp->WinInfo.Options = GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL|GUIWIN_OPT_CUSTOM_DRAWING;
	GuiApp->WinInfo.ControlsList = &PlayCtl.Ctl;
	init_setup_panel(GUI_WIN_SET_CONTROLS|GUI_WIN_SET_FOCUS|GUI_WIN_SET_OPTIONS);
}

static int32_t getClockLabel(void * appdata, GUIAPPHANDLE app)
{
	if (GuiApp->Command & GUICMD_GET_STR_WIDTH)
		GuiApp->Buffer = &MidiClockShow[0];
	else if (GuiApp->Command & GUICMD_GET_STR)
	{
		register char *	str;

		str = (char *)GuiApp->Buffer;
		strcpy(str, &MidiClockShow[0]);
		str[TestNumBeats] = 0;
	}

	return 0;
}

void updateMidiClock(void)
{
	if (MidiInSoundDev.SiphonFunc == midiViewSiphon)
		ctl_update_full_ctl(&ClockDspCtl.Ctl);
}

void updateMidiView(void)
{
	if (MidiInSoundDev.SiphonFunc == midiViewSiphon || MidiInSoundDev.SiphonFunc == midiAssignSiphon)
		ctl_redraw_evts();
}

static uint32_t updateMidiViewStop(register GUICTL * ctl)
{
	if (MidiInSoundDev.SiphonFunc == midiViewSiphon)
		ctl_update_full_ctl(&PlayCtl.Ctl);
	return 0;
}

/******************* isValidAssign() *********************
 * Called by Midi in thread to check if the received
 * midi msg can be assigned to the currently selected
 * action (Msg.Action).
 */

static int isValidAssign(register unsigned char * msg)
{
	register unsigned char	status;

	status = msg[0];

	if (status >= 0xA0)
	{
		// A system realtime msg?
		if (status >= 0xF0)
		{
			// Realtime is allowed only if the action isn't via a FADER.
			// Plus we support only some realtime
			if (Msg.Action < ACTION_FADER)
			{
				register const unsigned char *	ptr;

				ptr = &SysStatus[0];
				while (*ptr)
				{
					if (*ptr++ == status) goto good;
				}
			}

			goto bad;
		}

good:
		return 1;
	}
bad:
	return 0;
}

void storeMsgForView(register unsigned char * msg)
{
	register unsigned char *	ptr;
	register unsigned char 		status;

	// Clear the buffer?
	if (!(ptr = MidiViewInPtr))
	{
		// Store a 0 uint32_t to mark the circular buffer's "start" position
		ptr = TempBuffer;
		storeLong(0, ptr + 1020);
	}
	else
	{
		// Inc to next location in buffer
		ptr += 4;

		// Roll over circular buffer?
		if (ptr >= TempBuffer + 1024) ptr = TempBuffer;
	}

	storeLong(0, ptr);		// Not yet determined if we react to this msg

	// Change note-off to note-on 0 vel, retaining chan
	status = *msg++;
	if (status < 0x90) status |= 0x90;
	ptr[0] = status;

	if (status < 0xf0)
	{
		ptr[1] = *msg++;
		if (status >= 0xC0 && status < 0xE0)
		{
			ptr[2] = ptr[1];
		}
		else if (status < 0xc0) ptr[2] = *msg;
	}

	// Update recording location
	PendingPtr = ptr;
}

/************** midiAssignSiphon() ****************
 * Called by MIDI In thread for each incoming MIDI
 * msg, when entering a MIDI command assignment.
 */

static void * midiAssignSiphon(register void * signalHandle, register unsigned char * msg)
{
	if (!(MidiViewFlags & MIDIVIEW_PAUSED) && isValidAssign(msg))
	{
		storeMsgForView(msg);

		// Update playback location to after the last received MIDI msg
		MidiViewInPtr = PendingPtr;

		// Signal GUI thread to display the received msg
		setMainSignal(CTLMASK_MIDIVIEWMSG, MIDITHREADID);
	}

	return (void *)-1;
}

/************** midiViewSiphon() ****************
 * Called by MIDI In thread for each incoming MIDI
 * msg, when testing/viewing MIDI input.
 */

static void * midiViewSiphon(register void * signalHandle, register unsigned char * msg)
{
	// If MIDI clock, just advance the clock countoff
	if (*msg == 0xf8)
	{
		if (++TestNumTicks >= 24)
		{
			TestNumTicks = 0;
			if (++TestNumBeats >= 5) TestNumBeats = 1;
			setMainSignal(CTLMASK_MIDIVIEWCLOCK, MIDITHREADID);
		}
	}
	else
		storeMsgForView(msg);

	return (MIDIINSIPHON *)1;
}

static char * copyRobotInfo(register char *, register unsigned char);

static int32_t drawMidiEvts(void * appdata, GUIAPPHANDLE app)
{
	register unsigned char *	ptr;
	unsigned char					viewFlags;
	uint16_t							fontHeight, charWidth;
	register unsigned short		y;
	register GUIAREA *			area;

	if (!(GuiApp->Command & GUICMD_DRAW)) goto out;

	area = GuiApp->Area;

	ViewNumOfLines = viewFlags = 0;

	fontHeight = GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT);

	y = app->SelectedCtl->Height;

	if ((ptr = MidiViewInPtr) && y >= fontHeight)
	{
		// Start listing events from the bottom of the window (ie, last received
		// evt at the bottom)
		y += (area->Box.Top - fontHeight);

		charWidth = GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH);

		while (getLong(ptr) && y >= area->Box.Top)
		{
			register unsigned char 		data;
			register char *				str;
			unsigned short					x;

			x = area->Box.Left;

			// Highlight the currently selected event
			if (ptr == MidiViewCurrPtr)
			{
				GUIBOX	box;

				viewFlags = 0x80;
				box.X = x;
				box.Y = y;
				box.Width = ActionWidth - 1;
				box.Height = fontHeight;
				GuiWinRect(GuiApp, &box, GUICOLOR_DARKGRAY | GUIBORDERCOLOR(GUICOLOR_BLACK));
			}

			// Display the next event

			// If test view, and the event does nothing, draw in faint color
			viewFlags &= 0x80;
			if (!ptr[3] && MidiInSoundDev.SiphonFunc == &midiViewSiphon) viewFlags |= GUICOLOR_GRAY;

			str = &GuiBuffer[0];
			data = ptr[0];
			if (data < 0xf0)
			{
				if (data < 0xB0)
				{
					if (data < 0xA0)
					{
						if (!(viewFlags & 0x7f)) viewFlags |= (ptr[2] ? GUICOLOR_RED : GUICOLOR_GRAY);
						str = copystr(str, ptr[2] ? "On  " : "Off ");
					}
					else
					{
						if (!(viewFlags & 0x7f)) viewFlags |= GUICOLOR_ORANGE;
						str = copystr(str, "Aft ");
					}
					numToPitch(str, ptr[1]);
				}
				else
				{
					if (!(viewFlags & 0x7f)) viewFlags |= (GUICOLOR_GOLD + ((data >> 4) - 0x0B));
					if (data < 0xc0 && CtlrNames->SelectMask && (str = (char *)getGmCtl(ptr[1]))) goto name;
					str = (char *)get_status_str(data);
					if ((data >= 0xC0 && data <= 0xDF) || data >= 0xE0)
					{
						viewFlags |= 0x40;
name:					strcpy(&GuiBuffer[0], str);
					}
					else
						sprintf(&GuiBuffer[0], "%s %u", str, ptr[1]);
				}

				str = &GuiBuffer[0];
			}
			else
			{
				viewFlags |= GUICOLOR_GOLD;
				str = (char *)getSysLabel(data);
			}

			GuiTextSetColor(GuiApp, viewFlags & 0x1F);
			GuiTextDraw(GuiApp, x, y, str);

			str = &GuiBuffer[0];
			x += ActionWidth;
			if (data < 0xF0)
			{
				sprintf(str, "Chan %2u Value %3u", (data & 0x0F) + 1, ptr[(viewFlags & 0x40) ? 1 : 2]);
				GuiTextDraw(GuiApp, x, y, str);
			}

			// Print info on what BackupBand does with this msg if Test (not Cmd Assign) screen
			if (MidiInSoundDev.SiphonFunc == &midiViewSiphon)
			{
				register unsigned char	flag;

				x += ActionWidth + (charWidth << 2);
				flag = ptr[3];

				if (!flag)
					GuiTextDraw(GuiApp, x, y, (data >= 0xB0 || CmdSwitchNote > 127) ? "<ignored>" : "<Unassigned note command>");

				else if (flag < 0x80)
				{
					ACTIONINSTANCE *	entry;

					if (ptr[0] < 0xA0)
						entry = (ACTIONINSTANCE *)(&CommandKeyAssigns[(flag - 1) * 3]);
					else
						entry = EntryList[1] + flag - 1;
					makeCmdStr(&ActionCategory[entry->CatIndex], str, entry->Action);
					GuiTextDraw(GuiApp, x, y, str);
				}

				// Ctlr on Master chan
				if (flag >= 0xA6 && flag <= 0xB3)
				{
					register const char *	temp;

					if (flag != 0xB3) str = copystr(str, "Sets ");
					temp = &DefCtlMsgs[0];
					flag -= 0xA6;
					while (flag--)
					{
						while (*temp++);
					}
					strcpy(str, temp);

					goto show;
				}

				// Program Change
				if (flag == 0xBF)
				{
					register const char *	temp;

					str = copystr(str, "Selects ");

					data &= 0x0f;
					flag=0;
					do
					{
						if (RobotInfo[flag].MidiChan == data)
						{
							if (str[-1] != ' ')
							{
								*str++ = ',';
								*str++ = ' ';
							}
							temp = "<no instrument>";
							if (setInstrumentByNum(&RobotInfo[flag], ((uint32_t)RobotInfo[flag].BankNums[0] << 8) | SETINS_NO_LSB | SETINS_QUERYONLY | (GUITHREADID << 24) | ptr[1]))
								temp = NamePtr;

							{
							register char	chr;

							while ((chr = *temp++))
							{
								if (chr == '_') chr = ' ';
								*str++ = chr;
							}
							}

							str = copystr(copystr(str, " for "), getMusicianName(flag));
						}
					} while (++flag <= MUSICIAN_SOLO);

					goto show;
				}

				if (flag >= 0xB5 && flag <= 0xBE)
				{
					register const char *	temp;

					str = copystr(str, "Sets ");

					temp = &IndividualCtlStrs[0];
					flag -= 0xB5;
					while (*temp && flag--)
					{
						while (*temp++);
					}
					while ((*str++ = *temp++));

					data &= 0x0f;
					temp = 0;
					flag=0;
					do
					{
						if (RobotInfo[flag].MidiChan == data)
						{
							const void * pgmPtr;

							while ((pgmPtr = getNextInstrument(pgmPtr, flag)) && data--);
							strcpy(str, pgmPtr ? getInstrumentName(pgmPtr) : "<none>");
							if (!temp)
							{
								strcpy(str - 1, " for");
								str += 3;
							}
							else
								*str++ = ',';
							*str++ = ' ';
							temp = getMusicianName(flag);
							while ((*str++ = *temp++));
							--str;
						}
					} while (++flag <= MUSICIAN_SOLO);

					goto show;
				}

				if (flag >= 0x81 && flag <= 0x9F)
				{
					if (flag & 0x10)
						str = copystr(str, "Plays chords");

					if (flag & 0x01)
						str = copyRobotInfo(str, MUSICIAN_DRUMS);

					if (flag & 0x02)
						str = copyRobotInfo(str, MUSICIAN_BASS);

					if (flag & 0x04)
						str = copyRobotInfo(str, MUSICIAN_PAD);

					if (flag & 0x08)
						str = copyRobotInfo(str, MUSICIAN_SOLO);
				}

				// For program change, if control chan matches this chan, then select among styles,
				// songsheets, patches, pads, basses, and drum kits in that order
				if (flag >= 0xA0 && flag <= 0xA5)
				{
					register unsigned char	musician;
					data = ptr[2];
					str = copystr(str, "Selects ");

					flag -= 0xA0;
					switch (flag)
					{
						case 5:
						{
							musician = MUSICIAN_DRUMS;
							goto fpgm;
						}
						case 4:
						{
							register const void * pgmPtr;

							musician = MUSICIAN_BASS;
fpgm:						pgmPtr = 0;
							while ((pgmPtr = getNextInstrument(pgmPtr, musician)) && data--);
							strcpy(str, pgmPtr ? getInstrumentName(pgmPtr) : "<none>");
							break;
						}

						case 3:
						{
							strcpy(str, (const char *)getPadCached(data));
							break;
						}

						case 2:
						{
							musician = MUSICIAN_SOLO;
							goto fpgm;
						}

						case 1:
						{
							register void * song;

							song = 0;
							while ((song = getNextSongSheet(song)) && data--);
							strcpy(str, (song ? getSongSheetName(song) : "<none>"));
							break;
						}

						case 0:
						{
							change_style(data, str, MIDITHREADID);
//							break;
						}
					}

					// Replace underscores with spaces
					while (*str)
					{
						if (*str == '_') *str = ' ';
						str++;
					}
					*str++ = ' ';

					{
					register const char *	temp;

					temp = &PgmTypes[0];
					while (flag--)
					{
						while (*temp++);
					}
					strcpy(str, temp);
					}
					goto show;
				}

				if (flag >= 0xc0 && flag <= 0xc1)
				{
					GuiTextSetColor(GuiApp, GUICOLOR_LIGHTBLUE);
					str = copystr(copystr(str, " ============= Command notes o"), flag == 0xc0 ? "ff" : "n");
				}

show:			if (str > GuiBuffer) GuiTextDraw(GuiApp, x, y, GuiBuffer);
			}

			ViewNumOfLines++;
			ptr -= 4;
			if (ptr < TempBuffer) ptr = TempBuffer + 1020;
			y -= fontHeight;
		}
	}

	if (!(viewFlags & 0x80)) MidiViewCurrPtr = 0;
out:
	return 0;
}

static char * beginInfo(register char * str)
{
	return copystr(str, (str == GuiBuffer ? "Plays " : ", "));
}

static char * copyRobotInfo(register char * str, register unsigned char robotNum)
{
	str = beginInfo(str);
	str = copystr(str, getMusicianName(robotNum));
	str = copystr(str, " on ");
	if (RobotInfo[robotNum].PlayDev)
	{
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
		if (RobotInfo[robotNum].PlayDev->DevType < DEVTYPE_RAWMIDI)
			str = copystr(str, "Synth");
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
		else
#endif
#endif
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
		{
			register const char *	ptr;

			ptr = RobotInfo[robotNum].PlayDev->DevName;
			ptr += strlen(ptr);
			ptr -= 2;
			str = copystr(str, "MIDI ");
			str = copystr(str, ptr);
		}
#endif
	}
	else
		str = copystr(str, "<nothing>");
	return str;
}

/*********** init_midiview() ************
 * Sets up the display of incoming MIDI msgs
 * in either the Test Setup, or Command
 * Assign, screens.
 *
 * assign = 0 if Test screen.
 */

static void init_midiview(register unsigned char assign)
{
	// Stop any accomp play
	abrupt_stop_play(GUITHREADID);

	// We need our temp buffer to store incoming MIDI data
	if (TempBuffer)
	{
		// Reset MIDI Clock display
		TestNumTicks = TestNumBeats = TestDrawBeats = 0;

		// Clear the MIDI msg display area
		midiViewClear();

		// Human-understandable MIDI Controller names
		CtlrNames = assign ? &CtrlNamesCtl2 : &CtrlNamesCtl;

		// Tell MIDI In thread to call our data storing function
		setMidiInSiphon(assign ? &midiAssignSiphon : &midiViewSiphon, 1);

		// Test screen has a Play btn
		if (!assign) set_play_btn(&PlayCtl.Ctl);
	}
}

/****************** midiViewClear() ****************
 * Clears the incoming midi msgs.
 */


static void midiViewClear(void)
{
	// No midi msgs displayed
	MidiViewInPtr = MidiViewCurrPtr = 0;
	MidiViewFlags = 0;

	clearMainWindow();
}

/************** handleMidiView() ******************
 * Called by GUI thread when user operates one of the
 * ctls associated with the midi input Test or Assign
 * screens.
 */

static void handleMidiView(void)
{
	register GUICTL * ctl;

	if (GuiApp->Command == (GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_SIGNAL))
		handleThreadMsg();

	else if (GuiMsgIsMouseLeftClick(GuiApp->Command) && (ctl = GuiApp->SelectedCtl))
	{
		if (ctl == &PlayCtl.Ctl)
			midiPlay(ctl);

		else if (!(GuiApp->Command & GUIMSG_TYPE_PRESET))
		{
			if (ctl->Ptr) ((VOIDRETFUNC)(ctl->Ptr))();
			if (ctl->Flags & DRAW_ON_UPDATE) ctl_update_full_ctl(ctl);
		}
	}
}

void midiviewDone(void)
{
	if (MidiInSoundDev.SiphonFunc == midiViewSiphon || MidiInSoundDev.SiphonFunc == midiAssignSiphon)
	{
		set_play_btn(0);
		setMidiInSiphon(MidiInSoundDev.SiphonFunc, 0);
		MidiViewInPtr = 0;
	}
}

#endif // NO_GUI









// ====================================
// MIDI IN device open/close
// ====================================


static void init_midi_port(register SOUNDDEVMIDIIN * sounddev)
{
	HHvalue = 0;
	endCmdMode();
#ifndef NO_MIDI_IN_SUPPORT
	memset(&sounddev->PlayingKeys[0], 0, sizeof(sounddev->PlayingKeys));
	memset(&sounddev->PlayingTimes[0], 0, sizeof(sounddev->PlayingTimes));
	sounddev->SiphonFunc = 0;
	sounddev->Info.Lock = 0;
	updChansInUse();
#endif
}




/******************** closeMidiIn() *******************
 * Stops MIDI In thread, and closes MIDI or SEQ in.
 *
 * NOTE: Does not free up MIDI Input resourses.
 */

void closeMidiIn(register SOUNDDEV * sounddev)
{
	// Was the device actually opened?
	if (sounddev->Handle)
	{
		#ifndef BB_NO_GUI
		// End any midi test display
		midiviewDone();
		#endif

		// Signal MIDI in thread to terminate
		if (((SOUNDDEVMIDIIN *)sounddev)->MidiInThread)
		{
			uint64_t		data;

			data = 0;
			sounddev->DevFlags |= DEVFLAG_QUIT;
			while (((SOUNDDEVMIDIIN *)sounddev)->MidiInThread && ++data < 10)
			{
				#pragma GCC diagnostic push
				#pragma GCC diagnostic ignored "-Wunused-result"
				write(((SOUNDDEVMIDIIN *)sounddev)->MidiEventQueue, &data, sizeof(data));
				#pragma GCC diagnostic pop
				usleep(1000);
			}
			sounddev->DevFlags &= ~DEVFLAG_QUIT;

			close(((SOUNDDEVMIDIIN *)sounddev)->MidiEventHandle);
			close(((SOUNDDEVMIDIIN *)sounddev)->MidiEventQueue);
		}

		// Close ALSA handle
		if (sounddev->DevType == DEVTYPE_SEQ)
			closeSeqDev(sounddev);
		else
			snd_rawmidi_close((snd_rawmidi_t *)sounddev->Handle);

		sounddev->Handle = 0;
	}
}





int openAllMidiIns(void)
{
	return openMidiIn(&MidiInSoundDev.Info);
}





/******************** openMidiIn() *******************
 * Opens MIDI input device, and starts MIDI In thread.

 * Supports both ALSA Seq API, and RawMidi API. Only one of
 * those 2 is used at any given time for a specific input.
 *
 * RETURN: 0 if success.
 *
 * NOTE: Displays an error msg.
 *
 * Caller must closeMidiIn() first.
 */

int openMidiIn(register SOUNDDEV * sounddev)
{
	register int					err;
	const char *					message;

	init_midi_port((SOUNDDEVMIDIIN *)sounddev);

	message = &NoController[0];

	// Is a MIDI Input dev chosen?
	if (sounddev->Alsa.Card != -1 && sounddev->DevType)
	{
		// User wants Alsa seq API? If so, create a "BackupBand MIDI In" port
#ifndef NO_SEQ_IN_SUPPORT
		if (sounddev->DevType == DEVTYPE_SEQ)
		{
			if (sounddev->Handle || (sounddev->Handle = openAlsaSeq(&WindowTitle[0])))
			{
				// Create our Seq port where we recieve MIDI msgs
				if ((sounddev->Alsa.Card = snd_seq_create_simple_port((snd_seq_t *)sounddev->Handle, "MIDI In",
						SND_SEQ_PORT_CAP_WRITE|SND_SEQ_PORT_CAP_SUBS_WRITE, SND_SEQ_PORT_TYPE_SOFTWARE|SND_SEQ_PORT_TYPE_SYNTHESIZER|SND_SEQ_PORT_TYPE_APPLICATION)) < 0)
					message = "Can't create software MIDI IN";
				else
				{
					// If a client app was specified, connect to it
					if (!sounddev->DevHash || snd_seq_connect_from((snd_seq_t *)sounddev->Handle, sounddev->Alsa.Card, sounddev->Alsa.Dev, sounddev->Alsa.SubDev) >= 0)
						goto handles;
 					message = "Can't connect to software MIDI IN";
				}
			}

			goto bad;
		}

		// Otherwise, connect to some hardware midi in
		else
#endif
		{
			snd_rawmidi_params_t *		params;

			makeAlsaCardName((char *)TempBuffer, sounddev);
			if ((err = snd_rawmidi_open((snd_rawmidi_t **)&sounddev->Handle, 0, (char *)TempBuffer, SND_RAWMIDI_NONBLOCK)) < 0)
			{
				if (err == -EBUSY) message = "Another program is using your MIDI input.";
				goto bad;
			}

			if (!snd_rawmidi_params_malloc(&params))
			{
				snd_rawmidi_params_current((snd_rawmidi_t *)sounddev->Handle, params);
				snd_rawmidi_params_set_avail_min((snd_rawmidi_t *)sounddev->Handle, params, 1);
				snd_rawmidi_params_set_no_active_sensing((snd_rawmidi_t *)sounddev->Handle, params, 1);
				snd_rawmidi_params((snd_rawmidi_t *)sounddev->Handle, params);
				snd_rawmidi_params_free(params);
			}
		}

#ifndef NO_SEQ_IN_SUPPORT
handles:
#endif
		{
		register int				numFds;
		struct pollfd *			fdArray;

		message =  "Error setting up MIDI In";

		fdArray = (struct pollfd *)TempBuffer;
#ifndef NO_SEQ_IN_SUPPORT
		if (sounddev->DevType == DEVTYPE_SEQ)
		{
			numFds = snd_seq_poll_descriptors_count((snd_seq_t *)sounddev->Handle, POLLIN);
			snd_seq_poll_descriptors((snd_seq_t *)sounddev->Handle, fdArray, numFds, POLLIN);
		}
		else
#endif
		{
			numFds = snd_rawmidi_poll_descriptors_count((snd_rawmidi_t *)sounddev->Handle);
			snd_rawmidi_poll_descriptors((snd_rawmidi_t *)sounddev->Handle, fdArray, numFds);
		}

		if ((((SOUNDDEVMIDIIN *)sounddev)->MidiEventQueue = eventfd(0, EFD_NONBLOCK)) >= 0)
		{
			if ((((SOUNDDEVMIDIIN *)sounddev)->MidiEventHandle = epoll_create(1 + numFds)) >= 0)
			{
				struct epoll_event	eventMsg;

				eventMsg.events = EPOLLIN;
				eventMsg.data.fd = ((SOUNDDEVMIDIIN *)sounddev)->MidiEventQueue;

				if (epoll_ctl(((SOUNDDEVMIDIIN *)sounddev)->MidiEventHandle, EPOLL_CTL_ADD, eventMsg.data.fd, &eventMsg) >= 0)
				{
					while (numFds--)
					{
						eventMsg.events = fdArray[numFds].events;
						eventMsg.data.fd = fdArray[numFds].fd;
						if (epoll_ctl(((SOUNDDEVMIDIIN *)sounddev)->MidiEventHandle, EPOLL_CTL_ADD, eventMsg.data.fd, &eventMsg) < 0) goto bad2;
					}

					// Start up a background thread to handle midi input
					if (!pthread_create(&((SOUNDDEVMIDIIN *)sounddev)->MidiInThread, 0, midiInThread, sounddev))
					{
						pthread_detach(((SOUNDDEVMIDIIN *)sounddev)->MidiInThread);
						return 0;
					}

					message = &NoMidiInThreadMsg[0];
				}

bad2:			close(((SOUNDDEVMIDIIN *)sounddev)->MidiEventHandle);
			}

			close(((SOUNDDEVMIDIIN *)sounddev)->MidiEventQueue);
		}
		}

bad:	((SOUNDDEVMIDIIN *)sounddev)->MidiInThread = 0;
		closeMidiIn(sounddev);
		show_msgbox(message);
		return -1;
	}

	return 0;
}





SOUNDDEV * getNextMidiInDev(register SOUNDDEV * sounddev)
{
	return &MidiInSoundDev.Info;
}

#endif // NO_MIDI_IN_SUPPORT





/*************** positionCmdAsnGui() ****************
 * Sets initial position/scaling of GUI ctls based
 * upon font size.
 */
#ifndef BB_NO_GUI

void positionCmdAsnGui(void)
{
	register const char *	str;
	register unsigned char	i;

	GuiApp->CreateFlags = 0;

#ifndef NO_SONGSHEET_SUPPORT
	GuiApp->SelectedCtl = SONGACTIONCTLS;
	GuiCtlScale(GuiApp);
#endif
#ifndef NO_MIDI_IN_SUPPORT
	GuiApp->SelectedCtl = &MidiStatusCtl.Ctl;
	GuiCtlScale(GuiApp);
	GuiApp->SelectedCtl = &MidiNoteNumCtl.Ctl;
	GuiCtlScale(GuiApp);
	GuiApp->SelectedCtl = &PlayCtl.Ctl;
	GuiCtlScale(GuiApp);
#endif
	GuiApp->SelectedCtl = &MouseBtnPickCtl.Ctl;
	GuiCtlScale(GuiApp);

	chooseActionsList(0);

	// Get width of longest action label (string). That should be
	// "Master Vol Down". Include padding
	str = &MiscStrs[(MiscStrs[0] & 0x0f) + 1];
	i = MASTERVOLDOWN;
	while (--i)
	{
		while (*str++);
	}
//	GuiApp->Window = MainWin;
	GuiApp->SelectedCtl = &SongListCtl.Ctl;
	GuiListInit(GuiApp, str);
	ActionWidth = SongListCtl.List.ColumnWidth + (GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH) << 1);
}

#endif
