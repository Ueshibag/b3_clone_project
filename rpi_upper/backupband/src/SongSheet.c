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

#ifndef NO_SONGSHEET_SUPPORT
#include "Main.h"
#include "Robots.h"
#include "MidiIn.h"
#include "MidiOut.h"
#include "AudioPlay.h"
#include "AccompSeq.h"
#include "StyleData.h"
#include "Setup.h"
#include "Prefs.h"
#include "FileLoad.h"
#include "SongSheet.h"
#include <errno.h>
#ifndef O_NOATIME
#define O_NOATIME        01000000
#endif

/*
Each event in a song sheet starts with a 2 byte ""header". If bit #7 set of the
first byte, then this is a measure start event, and a following byte is a measure
number, where 1 is the first measure. (A song is limited to 255 measures. A
measure # of 0 is used for special purposes).

Example:

unsigned char Measure1[] = {SONG_MEASURE_START, 0x01};	// Measure 1
unsigned char Measure400[] = {SONG_MEASURE_START, 0x90};	// Measure 144

Bits 0 to 6 of the first byte are the type mask. It can be any of the following OR'ed:

SONGMEAS_TIMESIG
This measure has a time signature. This is used only for display during song editing.
The next byte is the time sig where bits 0 to 4 are the numerator (where 0=1 and 1F=32)
and bits 5 and 6 are the beat where:

0 = quarter
1 = eighth
2 = sixteenth
3 = 32nd

SONGMEAS_MARK
This measure has a user defined label specified. The next byte is a single letter
label where 0 = 'A', 1 = 'B', etc.

SONGMEAS_FILL
This measure triggers a drum fill. There are no additional bytes.

SONGMEAS_STYLE
The next void * is a pointer to the Style. On disk, it's the nul-terminated
category name, followed by the style name.

SONGMEAS_VARIATION
The next byte is the variation number. 0 is verse, 1 is chorus, 2 is bridge, 3
is intro.

SONGMEAS_LOOP
Marks the start of a loop seq. The first byte is the measure number of the end
of the loop. (ie, the next measure after the loop). The bottom nibble of the
second byte is a count of how many times to loop, where 0 is infinite. The high
nibble is a "loop id" used with the SongSheet commands, where 0 is no id.

SONGMEAS_REPEAT
This measure is the start of a repeat section. A repeat section has 2 alternate
endings which can be repeated a total of 8 times. A SONG_REPEAT_TABLE follows.

=============

If bit #7 of the first byte is not set, then this is an event that can appear
anywhere in the measure (including at the start). The first byte is the PPQN clock upon
which the event occurs within the measure, where 0 is the measure start. For
example a ppqn of 24*3 (72) would be the third (quarter note) beat of the measure.

Note: Each quarter note is 24 ppqn. A measure is limited to 5 quarter
notes in length.

The next BYTE is the event type. It must be one of the following values:

SONGEVT_PATCH
An additional byte is which musician the instrument change is for. There
follows a void * to the INS_INFO. On disk, it's the musician number, followed
by the nul-terminated instrument name.

SONGEVT_VOL
The next BYTE is which musicians the vol change is for. There
follows a volume byte.

SONGEVT_TEMPO
The next byte is the bpm. 0 means default tempo of style. 0 to 20 are
ritard/accelerando.

SONGEVT_CHORD
The next byte is the chord. Top 4 bits is root note where 1 is E, and
12 is D#. Low 3 bits is Scale index 0 to 7. NOTEADD_SEVENTH and NOTEADD_NINETH
gotten from the event type. A 0 indicates no playing chord (ie, mute).
SONG_CHORD_ON set for playing chord.

All other type values are for issuing commands. The type is a category byte,
followed by an action byte, and a value byte. Total 3 bytes.
*/

#define SONG_MEASURE_START	0x80
#define SONGMEAS_TIMESIG	0x40
#define SONGMEAS_MARK		0x20
#define SONGMEAS_FILL		0x10
#define SONGMEAS_STYLE		0x08
#define SONGMEAS_VARIATION	0x04
#define SONGMEAS_LOOP		0x02
#define SONGMEAS_REPEAT		0x01

#define SONGEVT_CMD			0x00
#define SONGEVT_CHORD7		0x01
#define SONGEVT_CHORD9		0x02
#define SONGEVT_CHORD		0x20
#define SONGEVT_TEMPO		0x24
#define SONGEVT_VOL			0x40
#define SONGEVT_MUTE			0x80
#define SONGEVT_PATCH		0xC0

#define SONGEVT_MASK_ROBOT(type) (type & 0xC0)

#define SONG_CHORD_ON		0x08

#pragma pack(1)
typedef struct {
	unsigned char		ExitMeasure, Ending1Measure, Ending2Measure;
	unsigned char		Ending1Mask, Ending2Mask;
} SONG_REPEAT_TABLE;

typedef struct {
	unsigned char		ExitMeasure, Count;
} SONG_LOOP_POINT;

typedef struct {
	union {
	SONG_REPEAT_TABLE *	Table;			// Location within song data of SONG_LOOP_POINT or SONG_REPEAT_TABLE
	SONG_LOOP_POINT *		Loop;
	};
	unsigned short		StartOffset;		// Location (byte offset) within song data of loop/repeat start measure
	unsigned char		Type;					// 1=loop,0=repeat
	unsigned char		Count;				// Loop/repeat count
} SONG_STACKHEAD;

// These 2 are pushed on play routine's loop stack
typedef struct {
	SONG_STACKHEAD		Head;
	unsigned short		Ending2Offset;		// Location within song data of ending2 start measure
	unsigned short		ExitOffset;			// Location within song data of exit measure
} STACK_REPEAT;

typedef struct {
	SONG_STACKHEAD		Head;
} STACK_LOOP;

// Pushed on display grid's loop stack
typedef struct {
	unsigned char		ExitMeasure;
	unsigned char		StartMeasure;
	unsigned char		Type;
	union {
	unsigned char		Ending1Measure;
	unsigned char		Count;
	};
	unsigned char		Ending2Measure;
	unsigned char		Ending1Mask, Ending2Mask;
} STACK_DISPLAY;

typedef struct {
	unsigned char		EndMeasure, EndPpqn, CodaMeasureNum, EndVariation;
} SONGTIMES;

typedef struct _SONGSHEET {
	struct _SONGSHEET *		Next;

	// Byte size of Data[]
	unsigned short				Size;

	// The coda points to the seq played when play is stopping
	SONGTIMES					Time;

	// The song data. Nul-term song name follows
	unsigned char				Data[1];
} SONGSHEET;

typedef struct {
	unsigned char	Measure, Ppqn;
} EVENT_TIME;

#pragma pack()

// A linked list of all songsheets
static SONGSHEET *		SongSheetList = 0;

// Song sheet being played, or 0 if none
static SONGSHEET *		CurrentSongSheet = 0;

// Current event being played
static unsigned char *	SongEventPtr;

// Data start/end
static unsigned char *	SongStartPtr;
static unsigned char *	SongEndPtr;

// Where the ending seq begins
static unsigned char *	SongCodaPtr;

// The playback time of the current event
static EVENT_TIME			PlayEvent;

// For repeats/loops
static unsigned char *	LoopStackHead;
static unsigned char *	LoopStackPtr;

// Selecting style/variation
static STYLEPARAMS		MeasureParams;
static unsigned char		VariationNum;
void *						SelStyle;

uint16_t						SongNumOfItems;

static unsigned char		SongInstrumentFlags;
static unsigned char		SelTempo;

static SONGTIMES			Times;

static unsigned char		SongFlags;

///////////////////// Song Editor //////////////////////

#ifndef BB_NO_GUI
typedef void (*CTLDATAFUNC)(register GUICTL *);

static unsigned char *	PrevMeasPtr;

static uint32_t			LabelMask;

// For displaying repeats/loops
static unsigned char *	GridStackHead;
static unsigned char *	GridStackPtr;

// SelectedBox is the timestamp of the currently selected box on the event grid
static EVENT_TIME			SelectedBox;

// Pixel upper-left corner of the currently selected box on the event grid
static uint16_t			ClickX, ClickY, OldClickX, OldClickY;
static uint16_t			GridX2;

static uint16_t			RepeatSignWidth;
static uint16_t			MeasureNumWidth;

// width/height of each grid box
static unsigned char		BoxSize, MaxBoxSize, YSpace;
// How many boxes in each quarter at current quantize
static unsigned char		BoxesPerBeat;

static unsigned char		SetFlags;
static unsigned char		LastVolume = 100;

#define MAX_CHORD_BUTTONS	8
static unsigned char		ChordButtons[] = {0x10,0x00,
0x31,0x02,
0x50,0x00,
0x51,0x00,
0x60,0x00,
0x80,0x00,
0x82,0x02,
0xA1,0x02};
static unsigned char SelChordbutton = 0;

// First/last measure displayed in the grid
static unsigned char 	TopMeasure;
static unsigned char		LastShownMeasure;

// For creating loops/repeats
static unsigned char 	StartMarker, EndMarker;
static unsigned char		NumLoops = 0;
static const char OpenLoopBrace[] = "{";
static const char RepeatCloseSign[] = ":||";
static const char RepeatOpen[] = "||:";

// For quantizing events to 24 PPQN
static const unsigned char BoxesInQuarter[] = {24,  1, 3|0x80,   2, 3, 4, 6, 8};
static const unsigned char PpqnPerBox[] = 	 { 1, 24, 4,		 12, 8, 6, 4, 3};
static const char	ResolutionsStr[] = {'O','f','f',0,'Q','u','a','r','t','e','r',0,'Q','u','a','r','t','e','r',' ','t','r','i','p','l','e','t',0,
													'E','i','g','h','t','h',0,'8','t','h',' ','t','r','i','p','l','e','t',0,'S','i','x','t','e','e','n','t','h',0,
													'1','6','t','h',' ','t','r','i','p','l','e','t',0,'3','2','n','d',0};
static const unsigned char	QuantizeKeys[] = {1,3,4,5,0xff,6,0xff,7,0};

// Skeleton for "Setup -> Editor -> Song -> New"
static const unsigned char Skeleton[] = {SONG_MEASURE_START|SONGMEAS_VARIATION, 1, 3 /* Intro */,
	SONG_MEASURE_START|SONGMEAS_FILL, 4,
	SONG_MEASURE_START|SONGMEAS_VARIATION|SONGMEAS_LOOP, 5, 29, 0 /* Infinite */, 0 /* Verse */,
	SONG_MEASURE_START|SONGMEAS_FILL, 12,
	SONG_MEASURE_START|SONGMEAS_VARIATION, 13, 1 /* CHORUS */,
	SONG_MEASURE_START|SONGMEAS_FILL, 28};
#endif // NO_GUI

// Selecting which type of evt is currently displayed on the grid
#define SEL_TYPE_CHORD	0
#define SEL_TYPE_TEMPO	1
#define SEL_TYPE_VOL		2
#define SEL_TYPE_MUTE	3
#define SEL_TYPE_PATCH	4
#define SEL_TYPE_CMD		5
#define SEL_TYPE_VARI	6
#define SEL_TYPE_STYLE	7
#define SEL_TYPE_FILL	8
#define SEL_TYPE_MARK 	9
#define SEL_TYPE_TIMESIG 10
static const char TypeBytes[] = {SONGEVT_CHORD, SONGEVT_TEMPO, SONGEVT_VOL, SONGEVT_MUTE, SONGEVT_PATCH, SONGEVT_CMD,
											SONGMEAS_VARIATION, SONGMEAS_STYLE, SONGMEAS_FILL, SONGMEAS_MARK, SONGMEAS_TIMESIG};
#ifndef BB_NO_GUI
static const char	SongTypesStr[] = "Chords\0Tempo\0Volume\0Mute\0Instrument\0Command\0Variation\0Style\0Fill\0Marker\0Time Sig";

// Chord evts
static const char	ChordTypes[] = {'M',0,'m',0,'7',0,'a','u','g',0,'d','i','m',0,'s','u','s',0,
										'M','a','j','/','r','o','o','t',0,'m','i','n','/','r','o','o','t',0};
static const char	ChordTypes2[] = {'M','a','j',0,'M','i','n',0,'D','o','m',' ','7','t','h',0,'A','u','g',0,'D','i','m',0,'S','u','s',0,
										'M','a','j','/','r','o','o','t',0,'M','i','n','/','r','o','o','t',0};
static const char SizeChord[] = "G#min7/root";

// Labels
static const char		EndStr[] = "End";
static const char 	AssignStr[] = "Assign";
static const char 	DeleteStr[] = "Delete\0Insert\0Paste";
static const char		DoneStr[] =  "Done";
static const char		NoneStr[] =  "None";

static unsigned char test_end_limit(register uint32_t);
static void updateSongGrid2(void);
static int32_t songedit_drawing(void *, GUIAPPHANDLE);
static void ctl_redraw(register GUICTL *);
static void ctl_insert_variation(register GUICTL *);
static void ctl_insert_event(register GUICTL *);
static void pop_gridloops(register unsigned char);
static void clear_gridloops(void);
static int32_t getNumLoopsLabel(void *, GUIAPPHANDLE);
static int32_t getLoopIdLabel(void *, GUIAPPHANDLE);
static int32_t getVarLabel(void *, GUIAPPHANDLE);
static void ctl_set_loopcount(register GUICTL *);
static unsigned char * push_gridLoops(register unsigned char *);
static int32_t getChordBtnLabel(void *, GUIAPPHANDLE);
static void ctl_set_quantize(register GUICTL *);
static int32_t quantize_label(void *, GUIAPPHANDLE);
static void ctl_delete_event(register GUICTL *);
static void ctl_insert_measure(register GUICTL *);
static void ctl_delete_measure(register GUICTL *);
static void ctl_insert_chord(register GUICTL *);
static void ctl_sel_chord(register GUICTL *);
static void ctl_no_chord(register GUICTL *);
static void ctl_assign_chord(register GUICTL *);
static void setup_chords(register GUICTL *);
static void ctl_set_songtype(register GUICTL *);
static void ctl_set_startmark(register GUICTL *);
static void ctl_set_endmark(register GUICTL *);
static void ctl_set_ending(register GUICTL *);
static void ctl_remove_loop(register GUICTL *);
static void ctl_set_loop(register GUICTL *);
static unsigned char * find_measure(void);
static unsigned char * skip_measure_events(register unsigned char *, register unsigned char);
static unsigned char * skip_event(register unsigned char *);
static void ctl_set_loopid(register GUICTL *);
static void ctl_paste_measures(register GUICTL *);
static void ctl_insert_repeat(register GUICTL *);
static uint32_t updateSongStop(register GUICTL *);
static unsigned char * skip_measure(register unsigned char *);
static unsigned char * skip_to_measure_end(register unsigned char *, register unsigned char);
static void showSongEdit(void);
static uint32_t startSongPlay(register GUICTL *);

#endif

static void clear_playloops(void);
static uint32_t songInit(void);




#ifndef BB_NO_GUI

#define GUICFLAG_REDRAW_EVTDESC	GUICFLAG_APPUSE_AREA1
#define GUICFLAG_REDRAW_ARROWS	GUICFLAG_APPUSE_AREA2

static GUI_DEF_AREA(SongGridCtl, songedit_drawing) 0, .Ctl.LineNum=1};

// ====================
// Chords
// ====================
#define CHORDEVENTCTLS &ChordDelCtl.Ctl
#define ID_CHORD 0x10

static GUI_DEF_PUSH_CMD(ChordList2Ctl, getChordBtnLabel) GUICFLAG_SMALLTEXT|GUICFLAG_NOPADDING|GUICFLAG_NO_HIGHLIGHT,
	.Ctl.X=-1,.Ctl.Y=-1,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLUE << 4),
	.Ctl.IdNumber=4,
	.Ctl.Ptr=&ctl_insert_chord,
	.NumOfLabels=4,
GUI_NO_NEXT_CTL()

static GUI_DEF_PUSH_CMD(ChordList1Ctl, getChordBtnLabel) GUICFLAG_SMALLTEXT|GUICFLAG_NOPADDING|GUICFLAG_NO_HIGHLIGHT,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLUE << 4),
	.Ctl.IdNumber=0,
	.Ctl.Ptr=&ctl_insert_chord,
	.NumOfLabels=4,
GUI_NEXT_CTL(ChordList2Ctl)

static GUICTLVOIDFUNCPTR * SetupEditFunc[] = {&setup_chords, &ctl_no_chord};

static GUI_DEF_PUSH(ChordBtnSetupCtl, "Setup\0No chord") GUICFLAG_SMALLTEXT|GUICFLAG_VERTICAL|SETFUNC_ONLY_PTR,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLUE << 4),
	.Ctl.IdNumber=ID_CHORD,
	.Ctl.Ptr=&SetupEditFunc,
	.NumOfLabels=2,
GUI_NEXT_CTL(ChordList1Ctl)

static GUICTLVOIDFUNCPTR * DelInsEditFunc[] = {&ctl_delete_event, &ctl_insert_event};

static GUI_DEF_PUSH(ChordDelCtl, DeleteStr) GUICFLAG_SMALLTEXT|GUICFLAG_VERTICAL|SETFUNC_ONLY_PTR,
	.NumOfLabels=2,
	.Ctl.Ptr=&DelInsEditFunc,
GUI_NEXT_CTL(ChordBtnSetupCtl)

static GUI_DEF_GROUPBOX(SubGrpCtl, 0, ChordDelCtl) GUICFLAG_INVISIBLE,
  	.Ctl.LineNum=-1,
GUI_NEXT_CTL(SongGridCtl)









// ====================
// Asssign chords to buttons
// ====================

static void update_ctl(register GUICTL *);

#define ASSIGNCHORDBTNCTLS &ChordAsnList1Ctl.Ctl

static GUI_DEF_RADIO(ChordModesCtl, ChordTypes2) 0,
 	.Ctl.LineNum=-1,
 	.NumOfLabels=8,
 	.Select=1
GUI_NO_NEXT_CTL()

static GUI_DEF_CHECK(ChordAdd7Ctl, "Add 9th\0Add 7th") 0,
 	.Ctl.Ptr=&ctl_redraw,
 	.NumOfLabels=2,
GUI_NEXT_CTL(ChordModesCtl)

static GUI_DEF_ARROWS(ChordRootCtl, "E\0F\0F#\0G\0G#\0A\0A#\0B\0C\0C#\0D\0D#", "Root") 0,
	.Ctl.Ptr=&update_ctl,
	.Range.High=11,
GUI_NEXT_CTL(ChordAdd7Ctl)

static GUI_DEF_PUSH(ChordAssignBtnCtl, AssignStr) 0,
	.Ctl.Ptr=&ctl_assign_chord,
	.Ctl.LineNum=-1,
	.NumOfLabels=1,
GUI_NEXT_CTL(ChordRootCtl)

static GUI_DEF_PUSH_CMD(ChordAsnList2Ctl, getChordBtnLabel) GUICFLAG_SMALLTEXT|GUICFLAG_NOPADDING|GUICFLAG_NO_HIGHLIGHT,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLUE << 4),
	.Ctl.IdNumber=4,
	.Ctl.Ptr=&ctl_sel_chord,
	.NumOfLabels=4,
	.Ctl.Y=-1,.Ctl.X=-1,
GUI_NEXT_CTL(ChordAssignBtnCtl)

static GUI_DEF_PUSH_CMD(ChordAsnList1Ctl, getChordBtnLabel) GUICFLAG_SMALLTEXT|GUICFLAG_NOPADDING|GUICFLAG_NO_HIGHLIGHT,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLUE << 4),
	.Ctl.IdNumber=0,
	.Ctl.Ptr=&ctl_sel_chord,
	.NumOfLabels=4,
GUI_NEXT_CTL(ChordAsnList2Ctl)


// ====================
// Mute
// ====================
#define MUTECTLS &MuteDelCtl.Ctl
static GUI_DEF_RADIO(MuteEnableCtl, "Off\0On") 0,
 	.Ctl.Ptr=&ctl_redraw,
 	.NumOfLabels=2,
 	.Select=1,
GUI_NO_NEXT_CTL()

static GUI_DEF_CHECK(MutePlayerCtl, "Drums\0Bass\0Guitar\0Pad") 0,
 	.Ctl.Ptr=&ctl_redraw,
 	.NumOfLabels=4,
GUI_NEXT_CTL(MuteEnableCtl)

static GUI_DEF_PUSH(MuteDelCtl, DeleteStr) GUICFLAG_SMALLTEXT|GUICFLAG_VERTICAL|SETFUNC_ONLY_PTR,
	.NumOfLabels=2,
	.Ctl.Ptr=&DelInsEditFunc,
GUI_NEXT_CTL(MutePlayerCtl)



// ====================
// Instrument
// ====================
#define MUSICIANCTLS &PlayerDelCtl.Ctl

static GUI_DEF_RADIO(PlayerListCtl, 0) 0,
 	.Ctl.Ptr=&ctl_redraw,
 	.NumOfLabels=4,
 	.Select=3,
GUI_NO_NEXT_CTL()

static GUI_DEF_PUSH(PlayerDelCtl, DeleteStr) GUICFLAG_SMALLTEXT|GUICFLAG_VERTICAL|SETFUNC_ONLY_PTR,
	.NumOfLabels=2,
	.Ctl.Ptr=&DelInsEditFunc,
GUI_NEXT_CTL(PlayerListCtl)



// ====================
// Generic
// ====================
#define OTHERCTLS &SongInsEvtCtl.Ctl

static GUI_DEF_PUSH(SongInsEvtCtl, DeleteStr) GUICFLAG_SMALLTEXT|GUICFLAG_VERTICAL|SETFUNC_ONLY_PTR,
	.NumOfLabels=2,
	.Ctl.Ptr=&DelInsEditFunc,
GUI_NO_NEXT_CTL()


// ====================
// Variation
// ====================
#define VARIATIONCTLS &VariationDelCtl.Ctl

static GUI_DEF_PUSH_CMD(VariationChoiceCtl, getVarLabel) GUICFLAG_SMALLTEXT|GUICFLAG_NO_HIGHLIGHT,
	.NumOfLabels=4,
	.Select=1,
	.Ctl.Ptr=&ctl_insert_variation,
GUI_NO_NEXT_CTL()


static GUICTLVOIDFUNCPTR * VarInsEditFunc[] = {&ctl_delete_event, &ctl_insert_variation};

static GUI_DEF_PUSH(VariationDelCtl, DeleteStr) GUICFLAG_SMALLTEXT|GUICFLAG_VERTICAL|SETFUNC_ONLY_PTR,
	.NumOfLabels=2,
	.Ctl.Ptr=&VarInsEditFunc,
GUI_NEXT_CTL(VariationChoiceCtl)
;



// ====================
// Main screen
// ====================


// ===============
GUIBOX					ArrowsBox;

#define Quantize SongEdQuantCtl.Ctl.IdNumber
#define MAINSCREENCTLS &SongEdDone.Ctl

static GUI_DEF_PUSH(SongEdEndCtl, 0) GUICFLAG_NOPADDING|GUICFLAG_NOSTRINGS,
 	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLACK << 4),
 	.Ctl.IdNumber=2,
 	.NumOfLabels=7,
 	.Ctl.Ptr=&ctl_set_ending,
GUI_NO_NEXT_CTL()

static GUI_DEF_PUSH(SongEdRepCtl, "Insert\nRepeat") 0,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLACK << 4),
	.NumOfLabels=1,
	.Ctl.Ptr=&ctl_insert_repeat,
GUI_NEXT_CTL(SongEdEndCtl)

static GUI_DEF_GROUPBOX(SongEdRepGrpCtl, "Repeat", SongEdRepCtl) GUICFLAG_NOPADDING, GUI_NEXT_CTL(SubGrpCtl)

//======================
static GUI_DEF_PUSH(SongEdRemLoopCtl, "Remove\nLoop") GUICFLAG_NOPADDING,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLACK << 4),
	.NumOfLabels=1,
	.Ctl.Ptr=&ctl_remove_loop
GUI_NO_NEXT_CTL()

static GUI_DEF_PUSH(SongEdSetLoopCtl, "Create\nLoop") 0,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLACK << 4),
	.NumOfLabels=1,
	.Ctl.Ptr=&ctl_set_loop,
GUI_NEXT_CTL(SongEdRemLoopCtl)

static GUI_DEF_ARROWS_CMD(SongEdLoopIdCtl, getLoopIdLabel, "ID") GUICFLAG_NOPADDING,
 	.Range.High=15,
 	.Ctl.Ptr=&ctl_set_loopid,
GUI_NEXT_CTL(SongEdSetLoopCtl)

static GUI_DEF_ARROWS_CMD(SongEdLoopCntCtl, getNumLoopsLabel, "Play") GUICFLAG_NOPADDING,
 	.Range.High=15,
 	.Ctl.Ptr=&ctl_set_loopcount,
GUI_NEXT_CTL(SongEdLoopIdCtl)

static GUI_DEF_PUSH(SongEdEMarkCtl, "End\nMarker") GUICFLAG_NOPADDING,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLACK << 4),
	.NumOfLabels=1,
	.Ctl.Ptr=&ctl_set_endmark,
GUI_NEXT_CTL(SongEdLoopCntCtl)

static GUI_DEF_PUSH(SongEdSMarkCtl, "Start\nMarker") 0,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLACK << 4),
	.NumOfLabels=1,
	.Ctl.Ptr=&ctl_set_startmark,
GUI_NEXT_CTL(SongEdEMarkCtl)

static GUI_DEF_GROUPBOX(SongEdLoopGrpCtl, "Loop", SongEdSMarkCtl) 0,	.Ctl.LineNum=-1, GUI_NEXT_CTL(SongEdRepGrpCtl)


// ===============
static GUI_DEF_CHECK(SongEdMeasNumCtl, "Numbers") 0,
 	.Ctl.Ptr=&updateSongGrid2,
	.NumOfLabels=1,
	.SelectMask=1
GUI_NO_NEXT_CTL()

static GUICTLVOIDFUNCPTR * MeasEditFunc[] = {&ctl_delete_measure, &ctl_insert_measure, &ctl_paste_measures};

static GUI_DEF_PUSH(SongEdMeasDelCtl, DeleteStr) GUICFLAG_SMALLTEXT|SETFUNC_ONLY_PTR,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLACK << 4),
	.NumOfLabels=3,
	.Ctl.Ptr=&MeasEditFunc,
GUI_NEXT_CTL(SongEdMeasNumCtl)

static GUI_DEF_GROUPBOX(SongEdMeasGrpCtl, "Measure", SongEdMeasDelCtl) 0, GUI_NEXT_CTL(SongEdLoopGrpCtl)

// ====================
static GUI_DEF_PUSH_CMD(SongEdQuantCtl, quantize_label) GUICFLAG_NOPADDING,
	.Ctl.Color=GUICOLOR_GRAY | (GUICOLOR_BLACK << 4),
	.Ctl.Ptr=&ctl_set_quantize,
	.NumOfLabels=1,
	.Ctl.IdNumber=5,
GUI_NEXT_CTL(SongEdMeasGrpCtl)

static GUI_DEF_ARROWS(SongEdSelTypeCtl, SongTypesStr, "Events") 0,
	.Ctl.Ptr=&ctl_set_songtype,
	.Range.High=10,
GUI_NEXT_CTL(SongEdQuantCtl)

static GUICTLFUNCS PlayFuncs = {&updateSongStop, &startSongPlay};
static GUI_DEF_PUSH(SongEdPlayFromCtl, "Play\nFrom") GUICFLAG_NO_HIGHLIGHT|GUICFLAG_ON_ONLY|GUICFLAG_NOPADDING,
	.Ctl.Ptr=&PlayFuncs,
	.NumOfLabels=1,
GUI_NEXT_CTL(SongEdSelTypeCtl)

static GUI_DEF_PUSH_CMD(SongEdPlayCtl, play_button_label) GUICFLAG_NO_HIGHLIGHT|GUICFLAG_ON_ONLY|GUICFLAG_NOPADDING,
	.Ctl.Ptr=&PlayFuncs,
	.NumOfLabels=1,
GUI_NEXT_CTL(SongEdPlayFromCtl)

static GUI_DEF_PUSH(SongEdDone, DoneStr) 0,
	.NumOfLabels=1,
GUI_NEXT_CTL(SongEdPlayCtl)


// ====================
// Song save
// ====================
static GUI_DEF_EDIT(SongSaveCtl, "Name:", 0) GUICFLAG_REPORT_DONE|GUICFLAG_X_EXPAND, .MaxChars=52,
GUI_NO_NEXT_CTL()













///////////////////// Song Editor //////////////////////

static void update_loop_ctls(uint32_t delFlag)
{
	register GUICTL *			nextCtl;
	register unsigned char	color, flag;

	flag = 0;
	color = GUICOLOR_GRAY | (GUICOLOR_BLACK << 4);
	nextCtl = 0;
	if (StartMarker)
	{
		nextCtl = &SongEdEMarkCtl.Ctl;
		color = GUICOLOR_LIGHTGOLD | (GUICOLOR_BLACK << 4);
	}
	if (SongEdSMarkCtl.Ctl.Next != nextCtl || SongEdSMarkCtl.Ctl.Color != color)
	{
		SongEdSMarkCtl.Ctl.Color = color;
		SongEdSMarkCtl.Ctl.Next = nextCtl;
		flag = 1;
	}

	color = GUICOLOR_GRAY | (GUICOLOR_BLACK << 4);
	nextCtl = 0;
	if (EndMarker)
	{
		nextCtl = &SongEdLoopCntCtl.Ctl;
		color = GUICOLOR_LIGHTGOLD | (GUICOLOR_BLACK << 4);
	}
	if (SongEdEMarkCtl.Ctl.Next != nextCtl || SongEdEMarkCtl.Ctl.Color != color)
	{
		SongEdEMarkCtl.Ctl.Color = color;
		SongEdEMarkCtl.Ctl.Next = nextCtl;
		flag = 1;
	}

	if (flag) ctl_update_full_ctl(&SongEdLoopGrpCtl.Ctl);

	GuiCtlUpdate(GuiApp, MainWin, &SongEdRemLoopCtl.Ctl, delFlag);
}

static void hide_loop_ctls(void)
{
	StartMarker = EndMarker = 0;
	update_loop_ctls(GUIUPDATE_HIDE);
}

/**************** ctl_remove_loop() *******************
 * Called when user clicks the "Remove Loop" button.
 * Removes the SONGMEAS_LOOP from the measure where the
 * Location Marker is placed. Removes only the
 * loop info -- not the looped measures themselves.
 */

static void ctl_remove_loop(register GUICTL *ctl)
{
	register unsigned char *	ptr;

	ptr = find_measure();

	if (ptr < SongEndPtr && ptr[1] == SelectedBox.Measure && (ptr[0] & SONGMEAS_LOOP))
	{
		ptr[0] &= ~SONGMEAS_LOOP;
		ptr += ((ptr[0] & SONGMEAS_REPEAT) ? sizeof(SONG_REPEAT_TABLE) + 2 : 2);
		memmove(ptr, ptr + sizeof(SONG_LOOP_POINT), SongEndPtr - (ptr + sizeof(SONG_LOOP_POINT)));
		SongEndPtr -= (sizeof(SONG_LOOP_POINT));
		hide_loop_ctls();
		updateSongGrid2();
	}
}

static unsigned char clip_measure(register unsigned char measure)
{
	if (measure > EndMarker) measure = EndMarker;
	return (measure - StartMarker) + SelectedBox.Measure;
}

/************* test_markers() **************
 * Tests that Start and End Markers are set.
 */

static unsigned char test_markers(register const char * msg)
{
	if (!StartMarker || !EndMarker || StartMarker == EndMarker)
	{
		show_msgbox(msg);
		return 0;
	}

	if (EndMarker < StartMarker)
	{
		register unsigned char	temp;

		temp = EndMarker;
		EndMarker = StartMarker;
		StartMarker = temp;
	}

	return 1;
}


/******************** ctl_paste_measures() ***************
 * Called when user clicks the "Measure Paste" button.
 * Pastes the measures between the Start and End Markers
 * to the measure before where the Location Marker is
 * placed.
 */

static void ctl_paste_measures(register GUICTL * ctl)
{
	if (test_markers("You must first set the Start and End markers around the measures to be copied."))
	{
		unsigned char		temp;

		temp = SelectedBox.Measure;
		if (SelectedBox.Ppqn) SelectedBox.Measure++;

		if (SelectedBox.Measure >= StartMarker && SelectedBox.Measure < EndMarker)
			show_msgbox("The Location marker can't be between the Start and End markers.");
		else if (test_end_limit(EndMarker - StartMarker))
		{
			register unsigned char *	ptr;
			register unsigned char *	toPtr;
			register unsigned char		adj;

			clear_gridloops();

			ptr = SongStartPtr;
			while (ptr < SongEndPtr && StartMarker > ptr[1]) ptr = skip_measure(ptr);

			adj = EndMarker - StartMarker;
			if (test_end_limit(adj))
			{
				Times.EndMeasure += adj;
				if (Times.CodaMeasureNum >= SelectedBox.Measure) Times.CodaMeasureNum += adj;

				// Copy the paste excerpt to GuiApp->String, adjusting all measure #'s
				toPtr = (unsigned char *)&GuiApp->String[0];
				while (ptr < SongEndPtr && EndMarker > ptr[1])
				{
					register unsigned char type;

					*toPtr++ = type = *ptr++;
					*toPtr++ = clip_measure(*ptr++);
					if (type & SONGMEAS_REPEAT)
					{
						register SONG_REPEAT_TABLE *	table;

						memcpy(toPtr, ptr, sizeof(SONG_REPEAT_TABLE));
						ptr += sizeof(SONG_REPEAT_TABLE);
						table = (SONG_REPEAT_TABLE *)toPtr;
						table->ExitMeasure = clip_measure(table->ExitMeasure);
						table->Ending1Measure = clip_measure(table->Ending1Measure);
						table->Ending2Measure = clip_measure(table->Ending2Measure);
						if (table->ExitMeasure > table->Ending2Measure &&
							table->Ending2Measure > table->Ending1Measure)
						{
							toPtr += sizeof(SONG_REPEAT_TABLE);
						}
					}
					if (type & SONGMEAS_LOOP)
					{
						if (ptr[0] <= EndMarker)
						{
							*toPtr++ = clip_measure(ptr[0]);
							*toPtr++ = ptr[1];
						}

						ptr += sizeof(SONG_LOOP_POINT);
					}
					if (type & SONGMEAS_VARIATION) *toPtr++ = *ptr++;
					if (type & SONGMEAS_STYLE)
					{
						*((void **)toPtr) = *((void **)ptr);
						ptr += sizeof(void *);
						toPtr += sizeof(void *);
					}
					if (type & SONGMEAS_MARK)
						*toPtr++ = *ptr++;
					if (type & SONGMEAS_TIMESIG)
						*toPtr++ = *ptr++;
					SongEventPtr = ptr;
					while (ptr < SongEndPtr && !(ptr[0] & 0x80)) ptr = skip_event(ptr);
					memcpy(toPtr, SongEventPtr, ptr - SongEventPtr);
					toPtr += (ptr - SongEventPtr);
				}

				// Locate the insert point
				ptr = find_measure();

				// Insert GuiApp->String and adjust SongEndPtr
				{
				register uint32_t	size;

				size = (toPtr - (unsigned char *)&GuiApp->String[0]);
				if (ptr < SongEndPtr)
					memmove(ptr + size, ptr, SongEndPtr - ptr);
				memcpy(ptr, &GuiApp->String[0], size);
				SongEndPtr += size;
				ptr += size;
				}

				// Adjust remaining events measure #'s
				while (ptr < SongEndPtr)
				{
					register unsigned char type;

					type = *ptr++;
					*ptr++ += adj;
					if (type & SONGMEAS_REPEAT)
					{
						register SONG_REPEAT_TABLE *	table;

						table = (SONG_REPEAT_TABLE *)ptr;
						table->ExitMeasure += adj;
						table->Ending1Measure += adj;
						table->Ending2Measure += adj;
						ptr += sizeof(SONG_REPEAT_TABLE);
					}
					if (type & SONGMEAS_LOOP)
					{
						ptr[0] += adj;
						ptr += sizeof(SONG_LOOP_POINT);
					}
					ptr = skip_to_measure_end(ptr, type);
				}

				hide_loop_ctls();
				updateSongGrid2();
			}
		}

		SelectedBox.Measure = temp;
	}
}

/***************** ctl_set_ending() ******************
 * Called when user clicks one of the ending (numeric)
 * buttons in the "Repeat" group of ctls. This adds an
 * iteration to the desired ending.
 */

static void ctl_set_ending(register GUICTL * ctl)
{
	register unsigned char *	ptr;
	register unsigned char		mask;

	mask = 0x02 << GuiApp->SelectedSubCtl;

	ptr = find_measure();

	// Make sure the Location marker is within a REPEAT ending
	if (ptr >= SongEndPtr || GridStackPtr == GridStackHead || (((STACK_DISPLAY *)GridStackPtr)->Type &&
		(SelectedBox.Measure < ((STACK_DISPLAY *)GridStackPtr)->Ending1Measure ||
		SelectedBox.Measure >= ((STACK_DISPLAY *)GridStackPtr)->ExitMeasure)))
	{
		show_msgbox("You must first select a measure in the desired repeat ending.");
	}
	else
	{
		register unsigned char		measure, flag;
		register unsigned char *	ptr2;

		flag = (SelectedBox.Measure < ((STACK_DISPLAY *)GridStackPtr)->Ending2Measure);

		// Find the SONG_REPEAT_TABLE for this repeat
		measure = SelectedBox.Measure;
		SelectedBox.Measure = ((STACK_DISPLAY *)GridStackPtr)->StartMeasure;
		ptr = find_measure();
		SelectedBox.Measure = measure;

		ptr += 2;
		if (flag)
		{
			ptr2 = &((SONG_REPEAT_TABLE *)ptr)->Ending2Mask;
			ptr = &((SONG_REPEAT_TABLE *)ptr)->Ending1Mask;
		}
		else
		{
			ptr2 = &((SONG_REPEAT_TABLE *)ptr)->Ending1Mask;
			ptr = &((SONG_REPEAT_TABLE *)ptr)->Ending2Mask;
		}

		ptr[0] ^= mask;
		ptr2[0] &= ~ptr[0];
		updateSongGrid2();
	}
}

/**************** test_end_limit() *************
 * Checks that some edit won't cause the limit of
 * 255 measures to be exceeded.
 */

static unsigned char test_end_limit(register uint32_t amt)
{
	amt += ((uint32_t)Times.EndMeasure);
	if (amt > 255)
	{
		show_msgbox("There's a limit of 255 measures.");
		return 0;
	}

	return 1;
}

/**************** verify_nested() *************
 * Checks that some edit won't cause the limit of
 * 10 nested loops/repeats to be exceeded.
 */

static unsigned char verify_nested(void)
{
	if (((GridStackHead - GridStackPtr)/sizeof(STACK_DISPLAY))+1 >= 10)
	{
		show_msgbox("There's a limit of 10 loops/repeats inside of others.");
		return 0;
	}

	return 1;
}

static void inc_measures(register unsigned char amt)
{
	register unsigned char *	ptr;

	ptr = SongStartPtr;
	while (ptr < SongEndPtr)
	{
		register unsigned char	type;

		type = ptr[0];
		if (ptr[1] >= SelectedBox.Measure) ptr[1] += amt;
		ptr += 2;

		if (type & SONGMEAS_REPEAT)
		{
			if (((SONG_REPEAT_TABLE *)ptr)->ExitMeasure >= SelectedBox.Measure) ((SONG_REPEAT_TABLE *)ptr)->ExitMeasure += amt;
			if (((SONG_REPEAT_TABLE *)ptr)->Ending1Measure >= SelectedBox.Measure) ((SONG_REPEAT_TABLE *)ptr)->Ending1Measure += amt;
			if (((SONG_REPEAT_TABLE *)ptr)->Ending2Measure >= SelectedBox.Measure) ((SONG_REPEAT_TABLE *)ptr)->Ending2Measure += amt;
			ptr += sizeof(SONG_REPEAT_TABLE);
		}

		if (type & SONGMEAS_LOOP)
		{
			if (ptr[0] >= SelectedBox.Measure) ptr[0] += amt;
			ptr += sizeof(SONG_LOOP_POINT);
		}

		// Skip the remaining measure events
		ptr = skip_to_measure_end(ptr, type);
	}
}

/******************* ctl_insert_repeat() ******************
 * Called when user clicks "Insert Repeat" button. Inserts
 * loop info around the measures between the Start and End
 * Markers. Does not add ned measure..
 */

static void ctl_insert_repeat(register GUICTL * ctl)
{
	// We're going to insert 3 measures. There's a limit of 255 measures total
	if (test_end_limit(3))
	{
		register unsigned char		temp;

		temp = SelectedBox.Measure;
		if (SelectedBox.Ppqn) SelectedBox.Measure++;

		if (SelectedBox.Measure > Times.CodaMeasureNum)
			show_msgbox("A repeat can't be inserted into the end measures.");
		else
		{
			register unsigned char *	ptr;

			// Advance to the Location marker pushing/popping loops to that point
			ptr = find_measure();

			// Make sure the insert point isn't within another repeat's endings
			{
			register STACK_DISPLAY *	point;

			point = (STACK_DISPLAY *)GridStackPtr;
			if (point < (STACK_DISPLAY *)GridStackHead && !point->Type && SelectedBox.Measure > point->Ending1Measure)
			{
				show_msgbox("You can't insert a repeat inside another repeat's ending.");
				goto out;
			}
			}

			// Check nested limit
			if (verify_nested())
			{
				// Inc the song's length by 3 meas
				Times.EndMeasure += 3;
				Times.CodaMeasureNum += 3;

				// Inc the measure # of all measures >= the insert point, and adj loops/repeats
				inc_measures(3);

				// Insert (at Location marker) 1 measure + SONG_REPEAT_TABLE that spans 3 measures
				memmove(ptr + 2 + sizeof(SONG_REPEAT_TABLE), ptr, SongEndPtr - ptr);
				SongEndPtr += (2 + sizeof(SONG_REPEAT_TABLE));

				ptr[0] = SONG_MEASURE_START|SONGMEAS_REPEAT;
				ptr[1] = SelectedBox.Measure;
				{
				register SONG_REPEAT_TABLE * table;

				table = (SONG_REPEAT_TABLE *)(ptr + 2);

				table->ExitMeasure = SelectedBox.Measure + 3;
				table->Ending1Measure = SelectedBox.Measure + 1;
				table->Ending2Measure = SelectedBox.Measure + 2;
				table->Ending1Mask = 0x01;
				table->Ending2Mask = 0x02;
				}

				// Clear the markers. We don't use them
				hide_loop_ctls();

				updateSongGrid2();
			}
		}

out:	SelectedBox.Measure = temp;
	}
}

/*************** ctl_set_loopcount() *************
 * Called when user operates the "Loop count" arrow
 * ctl.
 */

static void ctl_set_loopcount(register GUICTL * ctl)
{
	if (!ctl)
	{
		ctl = &SongEdLoopCntCtl.Ctl;
		((GUICTL_ARROWS *)ctl)->Value = NumLoops >> 4;
	}

	// Set the global "NumLoops". We'll use that value if/when
	// the user clicks "Create loop"
	NumLoops = ((GUICTL_ARROWS *)ctl)->Value | (NumLoops & 0xF0);
	ctl_update_full_ctl(ctl);
}

/*************** ctl_set_loopid() *************
 * Called when user operates the "Loop ID" arrow
 * ctl.
 */

static void ctl_set_loopid(register GUICTL * ctl)
{
	if (!ctl)
	{
		ctl = &SongEdLoopIdCtl.Ctl;
		((GUICTL_ARROWS *)ctl)->Value = NumLoops >> 4;
	}

	NumLoops = (((GUICTL_ARROWS *)ctl)->Value << 4) | (NumLoops & 0x0F);
	ctl_update_full_ctl(ctl);
}

static int32_t getNumLoopsLabel(void * appdata, GUIAPPHANDLE app)
{
	register unsigned char	loops;
	register char *			ptr;

	ptr = (char *)app->Buffer;

	if (app->Command & GUICMD_GET_STR_WIDTH)
	{
		loops = 15;
		goto inf;
	}

	if (app->Command & GUICMD_GET_STR)
	{
		if (!(loops = (NumLoops & 0x0F)))
			strcpy(ptr, "Infinite");
		else
inf:		sprintf(ptr, "%u times", loops);
	}

	return 0;
}


static int32_t getLoopIdLabel(void * appdata, GUIAPPHANDLE app)
{
	register unsigned char	id;
	register char *			ptr;

	ptr = (char *)app->Buffer;

	if (app->Command & GUICMD_GET_STR_WIDTH)
		goto no;
	if (app->Command & GUICMD_GET_STR)
	{
		if (!(id = (NumLoops >> 4)))
no:		strcpy(ptr, &NoneStr[0]);
		else
			sprintf(ptr, "%u", id);
	}

	return 0;
}

static int32_t getVarLabel(void * appdata, GUIAPPHANDLE app)
{
	register unsigned char	num;

	if (GuiApp->Command & GUICMD_GET_STR_WIDTH)
	{
		num = VARIATION_BRIDGE;
		goto wide;
	}

	if (GuiApp->Command & GUICMD_GET_STR)
	{
		num = GuiApp->StrCount;
		GuiApp->SelectedCtl->Color = (VariationChoiceCtl.Select == num ? GUICOLOR_LIGHTGOLD | (GUICOLOR_BLACK << 4) : GUICOLOR_GRAY | (GUICOLOR_BLACK << 4));
wide:	GuiApp->Buffer = getVariationName(num);
	}

	return 0;
}

/*************** ctl_set_startmark() *************
 * Called when user clicks the "Start marker" button.
 */

static void ctl_set_startmark(register GUICTL * ctl)
{
	// Set the global "StartMarker". We'll use that value if/when
	// the user clicks "Create loop"
	StartMarker = SelectedBox.Measure;

	// If Start and End on same measure, unset the markers
	if (SelectedBox.Measure == EndMarker && !SelectedBox.Ppqn) hide_loop_ctls();
	else
	{
		register unsigned char *	ptr;
		register unsigned char		temp;

		// If the start marker is clicked on a measure that already has a loop,
		// display its settings for editing (instead of creating a new loop)
		temp = SelectedBox.Measure;
		if (SelectedBox.Ppqn) SelectedBox.Measure++;
		ptr = SongStartPtr;
		while (ptr < SongEndPtr && SelectedBox.Measure > ptr[1])
			ptr = skip_measure(ptr);
		if (ptr < SongEndPtr && (ptr[0] & SONGMEAS_LOOP))
		{
			ptr = skip_measure_events(ptr, SONGMEAS_LOOP);
			EndMarker = ptr[0];
			NumLoops = ptr[1];
			ctl_set_loopcount(0);
			ctl_set_loopid(0);
		}
		else
			ptr = 0;
		SelectedBox.Measure = temp;
		update_loop_ctls(ptr == 0 ? GUICFLAG_HIDE : 0);
	}

	updateSongGrid2();
}

/*************** ctl_set_endmark() *************
 * Called when user clicks the "End marker" button.
 */

static void ctl_set_endmark(register GUICTL * ctl)
{
	register unsigned char	temp;

	// Set the global "EndMarker". We'll use that value if/when
	// the user clicks "Create loop"
	if (StartMarker)
	{
		temp = SelectedBox.Measure;

		// If the last box in the measure, move the end marker to
		// the downbeat of the next measure
		if (SelectedBox.Ppqn) ++SelectedBox.Measure;

		// Swap markers if end < start
		if (StartMarker > temp)
		{
			EndMarker = StartMarker;
			StartMarker = SelectedBox.Measure;
		}
		else
		{
			EndMarker = SelectedBox.Measure;

			// Cancel if end == start
			if (StartMarker == EndMarker) goto out;
		}

		// Loops must not cross into the End measure
		if (StartMarker < Times.CodaMeasureNum)
		{
			if (EndMarker > Times.CodaMeasureNum) goto bad;
		}
		else if (EndMarker < Times.CodaMeasureNum)
		{
bad:		show_msgbox("A loop can't cross into the End measure.");
			goto out;
		}

		update_loop_ctls((SongEdRemLoopCtl.Ctl.Flags & GUICFLAG_HIDE) == GUICFLAG_HIDE);
	}
	else
out:	hide_loop_ctls();
	SelectedBox.Measure = temp;
	updateSongGrid2();
}

static unsigned char * skip_to_measure_end(register unsigned char * ptr, register unsigned char type)
{
	// Skip to end of measure
	if (type & SONGMEAS_VARIATION) ptr++;
	if (type & SONGMEAS_STYLE) ptr += sizeof(void *);
	if (type & SONGMEAS_MARK) ptr++;
	if (type & SONGMEAS_TIMESIG) ptr++;
	while (ptr < SongEndPtr && !(ptr[0] & 0x80)) ptr = skip_event(ptr);

	return ptr;
}

static unsigned char verify_loop(register unsigned char * ptr)
{
	register STACK_DISPLAY *	point;

	// Limit of 10 nested loops due to our loop stack size. Make sure
	// another loop won't exceed the limit
	if (!verify_nested()) goto out;

	// Is there a loop/repeat on the stack?
	point = (STACK_DISPLAY *)GridStackPtr;
	if (point < (STACK_DISPLAY *)GridStackHead)
	{
		// Make sure the end marker is not beyond the previously pushed GridStackPtr's exit. For a repeat section, embedded
		// loops/repeats can't appear in the Endings, so the first ending's start measure is the end boundary
		if (EndMarker > (point->Type ? point->ExitMeasure : point->Ending1Measure))
		{
err:		sprintf((char *)SongEndPtr, "The End marker overlaps the %s between measures %u and %u.", point->Type ? "loop" : "repeat", point->StartMeasure, point->ExitMeasure);
			show_msgbox((char *)SongEndPtr);
out:		clear_gridloops();
			return 0;
		}
	}

	// Ignore any existing loop at the StartMarker
	if (ptr < SongEndPtr && ptr[1] == StartMarker) ptr = skip_measure(ptr);

	// Move to the measure containing the EndMarker, pushing/popping loops/repeats up to that point. We
	// don't need info on any of the previous loops, because we've already checked that our new loop fits inside
	// all loops that start at/before StartMarker. Now we need to make sure all loops that start between the
	// Start/End markers also end between those 2 points. Otherwise some loop would
	// "partially overlap" the new loop. And that makes the looping logic break
	clear_gridloops();

	while (ptr < SongEndPtr && EndMarker > ptr[1])
	{
		register unsigned char type;

		type = ptr[0];
		pop_gridloops(ptr[1]);

		// If this measure has loops push them. Ignore any existing loop at the StartMarker since we're
		// going to overwrite it
		ptr = push_gridLoops(ptr);

		// Skip to end of measure
		ptr = skip_to_measure_end(ptr, type);
	}

	if (!verify_nested()) goto out;

	// Any overlap?
	point = (STACK_DISPLAY *)GridStackPtr;
	if (point < (STACK_DISPLAY *)GridStackHead && EndMarker < point->ExitMeasure) goto err;

	// The new loop is good
	return 1;
}





/******************* ctl_set_loop() ******************
 * Called when the user clicks the "Create loop" button.
 * Inserts a loop between the Start and End markers.
 * Error-checks for legal settings.
 */

static void ctl_set_loop(register GUICTL * ctl)
{
	register unsigned char *	ptr;
	register unsigned char *	loop;
	unsigned char					temp;

	loop = 0;

	// Check that the markers are set
	temp = SelectedBox.Measure;
	if (!StartMarker) StartMarker = SelectedBox.Measure;

	// Locate to the start marker, pushing/popping loops
	SelectedBox.Measure = StartMarker;
	ptr = find_measure();

	// Check if there's already a loop/repeat starting on
	// the same measure
	if (ptr < SongEndPtr && ptr[1] == StartMarker)
	{
		register SONG_REPEAT_TABLE *	repeat;

		loop = ptr + 2;
		if (ptr[0] & SONGMEAS_REPEAT)
		{
			repeat = (SONG_REPEAT_TABLE *)loop;
			loop += sizeof(SONG_REPEAT_TABLE);
		}

		// There can't be 2 SONG_LOOP_POINTs starting on the same measure. If there's already
		// a loop here, just update its endmarker/count
		if (ptr[0] & SONGMEAS_LOOP)
		{
			// If only the loop cnt is changed, then no need to error-check loop end
			if (!EndMarker || EndMarker == loop[0])
			{
				ptr = loop + 1;
				goto upd;
			}
		}

		// If there's a repeat on this same meas, make sure the new loop is either
		// fully inside the repeat's body (not its endings), or fully outside
		if (ptr[0] & SONGMEAS_REPEAT)
		{
			if (!EndMarker || StartMarker >= EndMarker) goto err;
			if (EndMarker < repeat->ExitMeasure)
			{
				if (EndMarker > repeat->Ending1Measure)
				{
					show_msgbox("The End marker can't be placed inside of a repeat ending. It must be moved before, or after the repeats.");
					goto out;
				}

				// Fully inside. Modify existing loop, or insert new
				if (ptr[0] & SONGMEAS_LOOP)
				{
					ptr = loop;
					goto upd2;
				}

				goto insert;
			}
		}
	}

	if (!StartMarker || !EndMarker || StartMarker >= EndMarker)
err:	show_msgbox("You must first set the Start and End markers around the measures to be looped.");
	else
	{
		if (verify_loop(ptr))
		{
			if (loop)
			{
insert:		ptr[0] |= SONGMEAS_LOOP;
				ptr = loop;

				memmove(ptr + sizeof(SONG_LOOP_POINT), ptr, SongEndPtr - ptr);
				SongEndPtr += sizeof(SONG_LOOP_POINT);
			}
			else
			{
				memmove(ptr + 2 + sizeof(SONG_LOOP_POINT), ptr, SongEndPtr - ptr);
				SongEndPtr += (2 + sizeof(SONG_LOOP_POINT));
				*ptr++ = SONG_MEASURE_START | SONGMEAS_LOOP;
				*ptr++ = StartMarker;
			}

upd2:		*ptr++ = EndMarker;
upd:		*ptr = NumLoops;

			clear_gridloops();
			hide_loop_ctls();
			updateSongGrid2();
		}

out:	SelectedBox.Measure = temp;
	}
}



















/***************** edSongFilter() ****************
 * Disables MIDI input while the song editor screen
 * is displayed.
 */

#ifndef NO_MIDI_IN_SUPPORT
static void * edSongFilter(register void * signalHandle, register unsigned char * msg)
{
	// Ignore midi input
	return (void *)-1;
}
#endif

static void ctl_redraw(register GUICTL * ctl)
{
	clearMainWindowNoSize();
}

static void formatChordName(char * buffer, register unsigned char chord, register unsigned char flags)
{
	register char *				ptr;
	register const char *		str;
	register unsigned char		note;

	//chord &= ~SONG_CHORD_ON;
	note = (chord >> 4) + (4 - 1);
	if (note >= 12) note -= 12;
	ptr = numToNoteName(buffer, note);
	str = &ChordTypes[0];
	chord &= 0x07;
	if (chord != 2 || !flags)
	{
		if (chord || flags)
		{
			while (chord--)
			{
				while (*str++);
			}
			while ((*ptr++ = *str++));
			ptr--;
		}
	}
	if (flags)
	{
		if (flags & 0x01)
			flags = '9';
		else
			flags = '7';
		*ptr++ = flags;
	}

	*ptr = 0;
}

static int32_t getChordBtnLabel(void * appdata, GUIAPPHANDLE app)
{
	register unsigned char *	buttons;

	if (app->Command & GUICMD_GET_STR_WIDTH)
	{
		app->Buffer = &SizeChord[0];
	}

	else if (app->Command & GUICMD_GET_STR)
	{
		register unsigned char	num;

		num = (GuiApp->SelectedCtl->IdNumber & 0x0f) + GuiApp->StrCount;
		GuiApp->SelectedCtl->Color = (num == SelChordbutton ? GUICOLOR_LIGHTGOLD | (GUICOLOR_BLUE << 4) : GUICOLOR_GRAY | (GUICOLOR_BLUE << 4));
		buttons = &ChordButtons[num << 1];
		formatChordName((char *)app->Buffer, buttons[0], buttons[1]);
	}

	return 0;
}

static void ctl_set_quantize(register GUICTL * ctl)
{
	if (ctl) ++Quantize;
	if (Quantize > 7) Quantize = 0;
	BoxesPerBeat = BoxesInQuarter[Quantize];
	SelectedBox.Ppqn = 0;
	updateSongGrid2();
	ctl_update_full_ctl(&SongEdQuantCtl.Ctl);
}

/******************* quantize_label() ********************
 * Updates the Quantize button label.
 *
 * app = 0 if caller wants longest label.
 */

static int32_t quantize_label(void * appdata, GUIAPPHANDLE app)
{
	register unsigned char	labelNum;
	register const char *	ptr;
	register char *			to;

	if (app->Command & GUICMD_GET_STR_WIDTH)
	{
		labelNum = 2;
		goto wide;
	}

	if (app->Command & GUICMD_GET_STR)
	{
		labelNum = Quantize;
wide:	to = (char *)app->Buffer;
		ptr = "Quantize";
		while ((*to++ = *ptr++));
		to[-1] = '\n';
		ptr = &ResolutionsStr[0];
		while (labelNum--)
		{
			while (*ptr++);
		}
		strcpy(to, ptr);
	}

	return 0;
}


static unsigned char * skip_measure(register unsigned char * ptr)
{
	if (ptr < SongEndPtr)
	{
		if (ptr[0] & SONG_MEASURE_START) goto f1;
		while (ptr < SongEndPtr && !(ptr[0] & SONG_MEASURE_START))
f1:		ptr = skip_event(ptr);
	}
	return ptr;
}

static void push_gridRepeat(register SONG_REPEAT_TABLE * ptr, register unsigned char measureNum)
{
	register STACK_DISPLAY *		point;

	point = (STACK_DISPLAY *)GridStackPtr;

	// If the loops are already on the stack, don't push them again
	if ((unsigned char *)point == GridStackHead || point->StartMeasure != measureNum || point->Type)
	{
		--point;
		point->ExitMeasure = ptr->ExitMeasure;
		point->StartMeasure = measureNum;
		point->Type = 0;	// Type
		point->Ending1Measure = ptr->Ending1Measure;
		point->Ending2Measure = ptr->Ending2Measure;
		point->Ending1Mask = ptr->Ending1Mask;
		point->Ending2Mask = ptr->Ending2Mask;
		GridStackPtr = (unsigned char *)point;
	}
}

static void push_gridLoop(register SONG_LOOP_POINT * ptr, register unsigned char measureNum)
{
	register STACK_DISPLAY *		point;

	GridStackPtr -= sizeof(STACK_DISPLAY);
	point = (STACK_DISPLAY *)GridStackPtr;

	point->ExitMeasure = ptr->ExitMeasure;
	point->StartMeasure = measureNum;
	point->Type = 1;	// Type
	point->Count = ptr->Count;
}

/***************** push_gridLoops() *****************
 * Pushes any loops in the specified measure onto the
 * GUI thread's loop stack. This stack is used to display
 * loops only.
 */

static unsigned char * push_gridLoops(register unsigned char * ptr)
{
	register unsigned char type, measureNum;

	type = *ptr++;
	measureNum = *ptr++;

	// Push any REPEAT section on the stack first
	if (type & SONGMEAS_REPEAT)
	{
		SONG_REPEAT_TABLE *		table;

		table = (SONG_REPEAT_TABLE *)ptr;
		ptr += sizeof(SONG_REPEAT_TABLE);

		// If there's a LOOP section also, push it on the stack
		// first if the LOOP's exit point > the REPEAT's exit
		if ((type & SONGMEAS_LOOP) && ptr[0] > table->Ending1Measure)
		{
//			if (GridStackPtr == GridStackHead || !((STACK_DISPLAY *)GridStackPtr)->Type || ((STACK_DISPLAY *)GridStackPtr)->StartMeasure != measureNum)
				push_gridLoop((SONG_LOOP_POINT *)ptr, measureNum);
			type &= ~SONGMEAS_LOOP;
			ptr += sizeof(SONG_LOOP_POINT);
		}

		push_gridRepeat(table, measureNum);
	}

	// If there's a LOOP section, push it on the stack
	if (type & SONGMEAS_LOOP)
	{
//		if (GridStackPtr == GridStackHead || !((STACK_DISPLAY *)GridStackPtr)->Type || ((STACK_DISPLAY *)GridStackPtr)->StartMeasure != measureNum)
			push_gridLoop((SONG_LOOP_POINT *)ptr, measureNum);
		ptr += sizeof(SONG_LOOP_POINT);
	}

	return ptr;
}

static void pop_gridloops(register unsigned char measureNum)
{
	register unsigned char *		point;

	point = GridStackPtr;
	while (point < GridStackHead && measureNum >= ((STACK_DISPLAY *)point)->ExitMeasure)
	{
		((STACK_DISPLAY *)point)->StartMeasure = 0;
		point += sizeof(STACK_DISPLAY);
	}
	GridStackPtr = point;
}

static void clear_gridloops(void)
{
	GridStackHead = GridStackPtr = TempBuffer + TempBufferSize;
}





/**************** find_measure() ***************
 * Locates the start of the desired measure (number)
 * and indicates if it's within a repeat/loop section.
 * Also returns a ptr to the previous measure's start.
 */

static unsigned char * find_measure(void)
{
	register unsigned char *	prev;
	register unsigned char *	ptr;

	clear_gridloops();
	prev = 0;
	ptr = SongStartPtr;

	// Is this measure before the desired start location?
	while (ptr < SongEndPtr && SelectedBox.Measure > ptr[1])
	{
		register unsigned char type;

		// Yes. Save it potentially as the measure immediately before the desired start
		prev = ptr;

		// Pop loops that have ended before this measure
		pop_gridloops(ptr[1]);

		// If this measure has a loop and/or repeat, push them on the grid stack
		type = ptr[0];
		ptr = push_gridLoops(ptr);

		// Skip the remaining measure events
		ptr = skip_to_measure_end(ptr, type);
	}

	// We found the desired start. Pop any loops before it
	if (ptr < SongEndPtr) pop_gridloops(SelectedBox.Measure);

	// Save prev meas ptr for caller
	PrevMeasPtr = prev;

	return ptr;
}





/************************ getEventChoice() ********************
 * For normal events (SONGEVT_xxx), returns an event type mask
 * based upon how the user has set the "Events" ARROW control.
 */

static unsigned char getEventChoice(register unsigned char useMusician)
{
	register unsigned char	choice;

	if ((choice = SongEdSelTypeCtl.Value) < SEL_TYPE_VARI)
	{
		if (choice == SEL_TYPE_MUTE) choice = SONGEVT_MUTE | (useMusician ? MutePlayerCtl.SelectMask | (MuteEnableCtl.Select << 4) : 0);
		else if (choice >= SEL_TYPE_VOL && choice <= SEL_TYPE_PATCH) choice = TypeBytes[choice] | (useMusician ? PlayerListCtl.Select : 0);
		else choice = TypeBytes[choice];
	}
	else
		choice = 0;
	return choice;
}





/**************** ctl_delete_event() *******************
 * Called when user clicks the "Delete" button for the
 * currently selected event.
 */

static void ctl_delete_event(register GUICTL * ctl)
{
	register unsigned char *	ptr;
	unsigned char *				start;

	start = ptr = find_measure();
	if (ptr < SongEndPtr && SelectedBox.Measure == ptr[1])
	{
		register unsigned char	type, choice;

		type = SongEdSelTypeCtl.Value;
		choice = TypeBytes[type];

		// Deleting a meas evt? Note: LOOP/REPEAT not deleted here
		if (type >= SEL_TYPE_VARI)
		{
			type = ptr[0];

			// Meas evt always ppqn=0
			if (!(type & choice) || SelectedBox.Ppqn) goto out;

			// Remove the evt. Only 1 instance (per meas) allowed of each
			// type of measure evt
			type &= ~choice;
			if (!(choice & SONGMEAS_FILL))
			{
				ptr = skip_measure_events(ptr, choice);
				choice = (choice == SONGMEAS_STYLE ? sizeof(void *) : 1);
				memmove(ptr, ptr + choice, SongEndPtr - (ptr + choice));
				SongEndPtr -= choice;
			}
			start[0] = type;
		}
		else
		{
			goto begin;

			while (ptr < SongEndPtr && !(ptr[0] & SONG_MEASURE_START) && ptr[0] < SelectedBox.Ppqn + PpqnPerBox[Quantize])
			{
				if (ptr[0] >= SelectedBox.Ppqn)
				{
					register unsigned char	type;
					register unsigned char	size;

					type = ptr[1];
					size = 2;
					if (type < SONGEVT_CHORD)
					{
						// A category and action byte, plus a possible value byte
						size = 2 + 2;
						type = SONGEVT_CMD;
					}
					else if (type < SONGEVT_VOL)
					{
						if (type < SONGEVT_TEMPO) type = SONGEVT_CHORD;
two:					size = 1 + 2;
					}
					else if (type >= SONGEVT_VOL)
					{
						type &= 0xC0;
						if (type < SONGEVT_MUTE) goto two;
						if (type >= SONGEVT_PATCH)
							size = sizeof(void *) + 2;
					}

					if (choice == type)
					{
						memmove(ptr, ptr + size, SongEndPtr - (ptr + size));
						SongEndPtr -= size;
					}
					else
						ptr += size;
				}
				else
begin:			ptr = skip_event(ptr);
			}
		}

		updateSongGrid2();
	}
out:
	return;
}

static void inc_location(register unsigned char * measure)
{
	if (measure[0] >= SelectedBox.Measure) measure[0]++;
}

/**************** ctl_insert_measure() *************
 * Inserts 1 measure before the Location marker on the
 * event grid. (The Location marker should be either on
 * the first box of the measure after the insert,
 * or the last box of the measure before the insert).
 */

static void ctl_insert_measure(register GUICTL * ctl)
{
	if (test_end_limit(1))
	{
		register unsigned char		temp;

		temp = SelectedBox.Measure;
		if (SelectedBox.Ppqn) SelectedBox.Measure++;

		find_measure();

		if (SelectedBox.Measure != Times.EndMeasure || Times.EndMeasure != Times.CodaMeasureNum)
			inc_location(&Times.CodaMeasureNum);

		// Inc the song's length by 1 meas
		Times.EndMeasure++;

		// Inc any measure #'s >= the insert point
		inc_location(&StartMarker);
		inc_location(&EndMarker);

		// Inc the measure # of all measures >= the insert point
		inc_measures(1);

		updateSongGrid2();

		SelectedBox.Measure = temp;
	}
}

static void initSongVars(void)
{
	BoxesPerBeat = 2;
	LabelMask = 0;
	Quantize = 3;
}

static void initSongGridVars(void)
{
	TopMeasure = SelectedBox.Measure = 1;
//	LastShownMeasure = 255;
	SelectedBox.Ppqn = StartMarker = EndMarker = 0;
//	OldClickX = OldClickY = ClickX = ClickY = -1;
}

/**************** resetGridPosition() *****************
 * Resets the current editing (grid selection marker)
 * position to the beginning of the song.
 */

static void resetGridPosition(void)
{
	initSongGridVars();
	clear_gridloops();
	hide_loop_ctls();
}

static unsigned char dec_location(register unsigned char measure)
{
	if (measure > 1)
	{
		if (measure > SelectedBox.Measure) measure--;
		if (measure > Times.EndMeasure) measure = Times.EndMeasure;
	}
	return measure;
}

static unsigned char verify_fit(register unsigned char * ptr)
{
	register STACK_DISPLAY *	point;

	// Is there a loop on the stack?
	point = (STACK_DISPLAY *)GridStackPtr;
	if (point < (STACK_DISPLAY *)GridStackHead)
	{
		// Make sure the exit point is not beyond the previously pushed loop's exit. For a repeat section, embedded
		// loops/repeats can't appear in the Endings, so the first ending's start measure is the end boundary
		if (ptr[0] > (point->Type ? point->ExitMeasure : point->Ending1Measure)) return 0;
	}

	return 1;
}

/**************** ctl_delete_measure() *************
 * Deletes 1 measure at the Location marker on the
 * event grid. (The Location marker is within the
 * measure being deleted).
 */

static void ctl_delete_measure(register GUICTL * ctl)
{
	register unsigned char *	ptr;
	register unsigned char *	to;

	if (Times.EndMeasure > 2)
	{
		StartMarker = SelectedBox.Measure;

		// Dec the end by 1 measure. Make sure Location marker < than
		// the new end point
		if (SelectedBox.Measure >= --Times.EndMeasure)
		{
			if (SelectedBox.Measure > Times.EndMeasure)
			{
				SelectedBox.Measure = Times.EndMeasure;
				SelectedBox.Ppqn = Times.EndPpqn;
			}
			if (SelectedBox.Ppqn > Times.EndPpqn)
				SelectedBox.Ppqn = Times.EndPpqn;
		}

		// Make sure coda isn't beyond the end, and adjust it if it's after
		// Location marker
		Times.CodaMeasureNum = dec_location(Times.CodaMeasureNum);

		clear_gridloops();

		ptr = to = SongStartPtr;
		while (ptr < SongEndPtr)
		{
			unsigned char *			temp;
			register unsigned char	type, measure;

			SongCodaPtr = (unsigned char *)-1;
again:	type = ptr[0];
			if ((measure = ptr[1]) > 1)
			{
				// Pop loops that have ended before this measure
				pop_gridloops(measure - 1);
			}

			// If this meas is before the delete point, then its meas # doesn't need
			// adjusting (although its loops may, below).
			//
			// If this meas = the delete point, then it's the meas we're deleting. In
			// this case, we delete all its events except for its loops. We move the
			// loops into the next meas, effectively chopping one meas off the front.
			// 2 caveats: The loop could shrink into nothing. Or the next meas may
			// have loops already. We can't have two repeats, or two loops, starting on the
			// same measure. In either case, we delete the loop(s) from the deleted measure.
			if (measure == SelectedBox.Measure)
			{
				temp = skip_measure(ptr);
				if (temp >= SongEndPtr) break;

				// If deleted meas has no loops, skip to the next meas
				if (!(type & (SONGMEAS_LOOP|SONGMEAS_REPEAT)))
				{
					ptr = temp;
					goto again;
				}

				// If the next meas isn't consecutive, then no loop conflicts. We just need to
				// copy over any loop/repeat, but otherwise del other events
				if (temp[1] > measure + 1)
					SongCodaPtr = 0;
				else
				{
					unsigned char *	copy;
					unsigned char		skip;

					skip = temp[0];
					temp += 2;

					copy = SongEndPtr;
					*copy++ = skip | (type & (SONGMEAS_LOOP|SONGMEAS_REPEAT));
					*copy++ = measure;

					if (type & SONGMEAS_REPEAT)
					{
						memcpy(copy, ptr, sizeof(SONG_REPEAT_TABLE));
						ptr += sizeof(SONG_REPEAT_TABLE);
					}
					if (skip & SONGMEAS_REPEAT)
					{
						memcpy(copy, temp, sizeof(SONG_REPEAT_TABLE));
						temp += sizeof(SONG_REPEAT_TABLE);
					}
					if (SongEndPtr[0] & SONGMEAS_REPEAT) copy += sizeof(SONG_REPEAT_TABLE);

					if (type & SONGMEAS_LOOP)
						memcpy(copy, ptr, sizeof(SONG_LOOP_POINT));
					if (skip & SONGMEAS_LOOP)
					{
						memcpy(copy, temp, sizeof(SONG_LOOP_POINT));
						temp += sizeof(SONG_LOOP_POINT);
					}

					SongCodaPtr = temp;
					ptr = SongEndPtr;
					type = ptr[0];
				}
			}

			if (measure > SelectedBox.Measure) measure--;

			//
			if (measure >= Times.EndMeasure) break;
			temp = to;
			to[1] = measure;
			to += 2;
			ptr += 2;

			if (type & SONGMEAS_REPEAT)
			{
				register unsigned char	measure2;

				// Adj the Ending1 measure
				measure = dec_location(((SONG_REPEAT_TABLE *)ptr)->Ending1Measure);

				// Adj the Ending2 measure. If it's now <= Ending1, then this
				// repeat has collapsed beyond its minimal size of 2 measures,
				// and must be deleted
				measure2 = dec_location(((SONG_REPEAT_TABLE *)ptr)->Ending2Measure);
				if (measure2 <= measure)
				{
del:				type &= ~SONGMEAS_REPEAT;

					// If there's also a SONGMEAS_LOOP, delete that if its ExitMeasure < this repeat
					if ((type & SONGMEAS_LOOP) && ((SONG_LOOP_POINT *)(ptr + sizeof(SONG_REPEAT_TABLE)))->ExitMeasure <= measure)
					{
						type &= ~SONGMEAS_LOOP;
						ptr += sizeof(SONG_LOOP_POINT);
					}
				}
				else
				{
					((SONG_REPEAT_TABLE *)ptr)->Ending1Measure = measure;
					((SONG_REPEAT_TABLE *)ptr)->Ending2Measure = measure2;

					// Adj the Exit measure. If it's now <= Ending2, then this
					// repeat must be deleted
					measure = dec_location(((SONG_REPEAT_TABLE *)ptr)->ExitMeasure);
					if (measure <= measure2) goto del;
					((SONG_REPEAT_TABLE *)ptr)->ExitMeasure = measure;

					// Make sure this loop fits inside the last loop/repeat pushed
					// on the stack. If not, it has collapsed into nothing
					if (!verify_fit(ptr)) goto del;

					memcpy(to, ptr, sizeof(SONG_REPEAT_TABLE));
					to += sizeof(SONG_REPEAT_TABLE);
				}
				ptr += sizeof(SONG_REPEAT_TABLE);

			}

			if (type & SONGMEAS_LOOP)
			{
				measure = dec_location(((SONG_LOOP_POINT *)ptr)->ExitMeasure);
				if (measure <= temp[1] || !verify_fit(ptr))
				{
					type &= ~SONGMEAS_LOOP;
				}
				else
				{
					*to++ = measure;
					*to++ = ptr[1];
				}
				ptr += sizeof(SONG_LOOP_POINT);
			}

			temp[0] = type;

			// If this measure has a loop and/or repeat, push them on the grid stack
			push_gridLoops(temp);

			if (SongCodaPtr && SongCodaPtr != (unsigned char *)-1) ptr = SongCodaPtr;

			// Skip to next measure
			temp = ptr;
			ptr = skip_to_measure_end(ptr, type);

			// Copy the remaining measure events
			if (ptr > temp && SongCodaPtr)
			{
				memcpy(to, temp, ptr - temp);
				to += (ptr - temp);
			}
		}

//		if (StartMarker == SelectedBox.Measure && SelectedBox.Measure) SelectedBox.Measure--;

		SongEndPtr = to;

		// We don't need the markers
		hide_loop_ctls();
		updateSongGrid2();
	}
}




/***************** skip_measure_events() ***************
 * Skips over all SONGMEAS_xxx events to the desired measure
 * event. If "seektype" is 0, skips over all measure
 * events to the first regular event, or next measure.
 *
 * ptr =		Start of measure.
 * seektype = SONGMEAS_xxx type to find, or 0.
 */

static unsigned char * skip_measure_events(register unsigned char * ptr, register unsigned char seektype)
{
	register unsigned char	type, mask;

	type = ptr[0] & ~(SONG_MEASURE_START);
	ptr += 2;

	if (!(seektype & SONGMEAS_FILL))
	{
		mask = 0x01;
		while (type && mask != seektype)
		{
			if (type & mask)
			{
				if (mask & SONGMEAS_REPEAT)
					ptr += sizeof(SONG_REPEAT_TABLE);
				if (mask & SONGMEAS_LOOP)
					ptr += sizeof(SONG_LOOP_POINT);
				if (mask & (SONGMEAS_VARIATION|SONGMEAS_MARK|SONGMEAS_TIMESIG))
					ptr++;
				if (mask & SONGMEAS_STYLE)
					ptr += sizeof(void *);
				type &= ~mask;
			}

			mask <<= 1;
		}
	}

	return ptr;
}
















/********************* insert_event() *****************
 * Called when user clicks an Insert event button.
 *
 * flag =	1 if measure evt, or 0 for normal.
 * type =	type value (ie, SONGEVT_ or SONGMEAS_)
 * extra =	How many data byte follow the type value.
 *
 * RETURN: Ptr to where to store the data bytes, or
 * > SongEndPtr if an error.
 */

static unsigned char * insert_event(register unsigned char flag, register unsigned char type, unsigned char extra)
{
	register unsigned char *	ptr;

	// Caller set this to insert point
	ptr = PrevMeasPtr;

	// If there isn't an evt already on the same measure, then we need to add
	// a measure mark as well as an event
	if (ptr >= SongEndPtr || SelectedBox.Measure != ptr[1])
	{
		// A measure event?
		if (flag)
		{
			memmove(ptr + 1 + 1 + extra, ptr, SongEndPtr - ptr);
			SongEndPtr += (2 + extra);
			*ptr++ = SONG_MEASURE_START | type;
			*ptr++ = SelectedBox.Measure;
		}
		else
		{
			memmove(ptr + 1 + 1 + 1 + 1 + extra, ptr, SongEndPtr - ptr);
			SongEndPtr += 2;
			*ptr++ = SONG_MEASURE_START;
			*ptr++ = SelectedBox.Measure;
addevt:	SongEndPtr += (2 + extra);
			*ptr++ = SelectedBox.Ppqn;
			*ptr++ = type;
		}
	}
	else
	{
		// There's already a measure mark for this measure #, so we don't
		// need to insert one.
		// Check if there's already the desired event type on the same clock
		// tick. If so, just update its value. If not, add a new event
		if (flag)
		{
			ptr = skip_measure_events(ptr, type);
			if (extra && (ptr >= SongEndPtr || !(PrevMeasPtr[0] & type)))
			{
				memmove(ptr + extra, ptr, SongEndPtr - ptr);
				SongEndPtr += extra;
			}
			PrevMeasPtr[0] |= type;
		}
		else
		{
			unsigned char * equalptr;

			equalptr = 0;
			for (;;)
			{
				ptr = skip_event(ptr);
				if (ptr >= SongEndPtr || (ptr[0] & SONG_MEASURE_START)) goto insert;

				if (SelectedBox.Ppqn <= ptr[0])
				{
					if (SelectedBox.Ppqn < ptr[0])
					{
						// Put chord event last on any given beat, so that vol, instrument,
						// and other events on the same beat get implemented first
						if (equalptr && (type < SONGEVT_CHORD || type >= SONGEVT_TEMPO)) ptr = equalptr;
insert:				memmove(ptr + 1 + 1 + extra, ptr, SongEndPtr - ptr);
						goto addevt;
					}

					if (!equalptr) equalptr = ptr;

					flag = ptr[1];

					if (flag < SONGEVT_CHORD)
					{
						if (ptr[2] != SongEventPtr[0]) flag = 0xFF;
					}
					else if (flag < SONGEVT_TEMPO)
					{
						// Any chord evt matches another chord event
						if (type < SONGEVT_TEMPO) ptr[1] = flag = type;
					}
					else if (flag >= SONGEVT_MUTE && type <= SONGEVT_PATCH)
					{
						// Mute matches on/off, but not musicians
						flag &= ~0x0F;
					}
					if (type == flag)
					{
						// A duplicate event. Overwrite the old value
						ptr += 2;
						break;
					}
				}
			}
		}
	}

	return ptr;
}




/*************** ctl_no_chord() *****************
 * Called when user clicks the "No chord" insert
 * button.
 */

static void ctl_no_chord(register GUICTL *ctl)
{
	register unsigned char *	ptr;

	PrevMeasPtr = ptr = find_measure();
	if ((ptr = insert_event(0, SONGEVT_CHORD, 1)) < SongEndPtr)
	{
		*ptr = 0;
		updateSongGrid2();
	}
}




/****************** save_chord() ******************
 * When editing an existing song, configures the 8
 * chord buttons initially with the chords found in
 * that song.
 */

static void save_chord(register unsigned char chord, register unsigned char flags)
{
	register unsigned char *	buttons;

	if (SelChordbutton < 7)
	{
		buttons = &ChordButtons[0];
		do
		{
			if (chord == buttons[0] && flags == buttons[1]) goto out;
			buttons += 2;
		} while (buttons < &ChordButtons[8*2]);

		buttons = &ChordButtons[SelChordbutton << 1];
		buttons[0] = chord;
		buttons[1] = flags;
		SelChordbutton++;
	}
out:
	return;
}

static void ctl_insert_chord(register GUICTL * ctl)
{
	register unsigned char		selChordbutton;

	selChordbutton = SelChordbutton;

	// Click on the "Insert event" btn (ctl=0), or click on a chord btn?
	if (ctl)
	{
		// Make sure "Chords" are being edited
		if (SongEdSelTypeCtl.Value)
		{
			ctl_set_songtype(0);
			ctl_update_full_ctl(&SongEdSelTypeCtl.Ctl);
		}

		// Is the same chord button clicked, or a different btn?
		selChordbutton = (ctl->IdNumber & 0x0F) + GuiApp->SelectedSubCtl;
		if (selChordbutton != SelChordbutton)
		{
			register unsigned char	upd;

			upd = (0x01 << SelChordbutton) | (0x01 << selChordbutton);
			SelChordbutton = selChordbutton;
			if (upd & 0x0f)
				GuiCtlUpdate(GuiApp, MainWin, &ChordList1Ctl.Ctl, GUIUPDATE_SELECTION | GUIUPDATE_SUB_MASK(upd & 0x0f));
			if (upd & 0xf0)
				GuiCtlUpdate(GuiApp, MainWin, &ChordList2Ctl.Ctl, GUIUPDATE_SELECTION | GUIUPDATE_SUB_MASK(upd >> 4));
		}

		PrevMeasPtr = find_measure();
	}

	// Insert a chord event
	{
	register unsigned char *	buttons;
	register unsigned char *	ptr;

	buttons = &ChordButtons[selChordbutton << 1];

	if ((ptr = insert_event(0, SONGEVT_CHORD|buttons[1], 1)) < SongEndPtr)
	{
		*ptr = buttons[0];
		updateSongGrid2();
	}
	}
}

static void ctl_insert_variation(register GUICTL * ctl)
{
	register unsigned char *	ptr;
	register unsigned char		var;

	PrevMeasPtr = find_measure();
	if ((ptr = insert_event(1, SONGMEAS_VARIATION, 1)) < SongEndPtr)
	{
		if (!(var = VariationChoiceCtl.Select)) var = VARIATION_INTRO + 1;
		*ptr = var - 1;
		updateSongGrid2();
		GuiCtlUpdate(GuiApp, MainWin, &VariationChoiceCtl.Ctl, GUIUPDATE_VALUE | GUIUPDATE_SUB_MASK(0xFF));
	}
}

static void insert_vol(void)
{
	register unsigned char *	ptr;

	if ((ptr = insert_event(0, SONGEVT_VOL | PlayerListCtl.Select, 1)) < SongEndPtr)
		*ptr = (unsigned char)LastVolume;
}

static void insert_patch_evt(void)
{
	register unsigned char *	ptr;

	if (GuiApp->SelectedCtl)
	{
		setInstrumentByNum(&RobotInfo[PlayerListCtl.Select], SETINS_BYINDEX|SETINS_SHOWHIDDEN|(GUITHREADID << 24) | GuiApp->ListValue);

		if ((ptr = insert_event(0, getEventChoice(1), sizeof(void *))) < SongEndPtr)
			*((void **)ptr) = RobotInfo[PlayerListCtl.Select].CurrentInstrument;
	}

	bannerShow(0);
	showSongEdit();
}

static void insert_style_evt(void)
{
	register unsigned char *	ptr;

	if (SelStyle)
	{
		if ((ptr = insert_event(1, SONGMEAS_STYLE, sizeof(void *))) < SongEndPtr)
			*((void **)ptr) = SelStyle;
	}

	bannerShow(0);
	showSongEdit();
}

/******************* ctl_insert_event() ******************
 * Called when the "Event -> Insert" button clicked or
 * INS key pressed.
 */

static void ctl_insert_event(register GUICTL * ctl)
{
	register unsigned char *	ptr;

	PrevMeasPtr = ptr = find_measure();

	switch (SongEdSelTypeCtl.Value)
	{
		case SEL_TYPE_CHORD:
			ctl_insert_chord(0);
			goto upd;

		case SEL_TYPE_TEMPO:
		{
			unsigned char	val;

			if (doTempoNumpad(0, &val))
			{
				if ((ptr = insert_event(0, SONGEVT_TEMPO, 1)) < SongEndPtr) *ptr = val;
			}
			showSongEdit();
			goto upd;
		}

		case SEL_TYPE_VOL:
		{
			if (!ctl)
				insert_vol();
			else
			{
				if (!doNumeric("Enter volume (0 to 100)", 0, 100) && GuiApp->NumpadValue <= 100)
				{
					LastVolume = (unsigned char)GuiApp->NumpadValue;
					insert_vol();
				}
//				showSongEdit();
			}
			goto upd;
		}

		case SEL_TYPE_MUTE:
		{
			insert_event(0, getEventChoice(1), 0);
			goto upd;
		}
		case SEL_TYPE_PATCH:
			ReturnFunc = &insert_patch_evt;
			present_patches(PlayerListCtl.Select);
			break;
		case SEL_TYPE_CMD:
			doSongActionAsn();
			break;
		case SEL_TYPE_VARI:
		{
			register unsigned char	variation;

			if (ptr[0] & SONGMEAS_VARIATION)
			{
				ptr = skip_measure_events(ptr, SONGMEAS_VARIATION);
				variation = *ptr + 1;
				if (variation > 3) goto var0;
			}
			else
			{
				ptr = insert_event(1, SONGMEAS_VARIATION, 1);
var0:			variation = 0;
			}
			if (ptr < SongEndPtr)
			{
				*ptr = variation;
				goto upd;
			}
			break;
		}
		case SEL_TYPE_STYLE:
			ReturnFunc = &insert_style_evt;
			present_styles();
			break;
		case SEL_TYPE_FILL:
			insert_event(1, SONGMEAS_FILL, 0);
upd:		updateSongGrid2();
			break;
		case SEL_TYPE_MARK:
		{
			register uint32_t			letter;
			register unsigned char	label;

			label = 0;
			letter = LabelMask;
			while ((letter & (0x00000001 << label)))
			{
				if (++label == 27) goto out;
			}
			letter |= (0x00000001 << label);

			if (ptr[0] & SONGMEAS_MARK)
			{
				ptr = skip_measure_events(ptr, SONGMEAS_MARK);
				letter &= ~(0x00000001 << *ptr);
			}

			if ((ptr = insert_event(1, SONGMEAS_MARK, 1)) < SongEndPtr)
			{
				*ptr = label;
				LabelMask = letter;
				goto upd;
			}
		}
	}

out:
	return;
}










/*************** setup_chords() ****************
 * Displays the screen that lets the user pick out
 * which 8 chords will be displayed on the 8 buttons
 * of the event edit screen.
 */
void update_ctl(register GUICTL *ctl)
{
	ctl_update_full_ctl(ctl);
}

static void ctl_sel_chord(register GUICTL * ctl)
{
	register unsigned char		selChordbutton;

	selChordbutton = SelChordbutton;

	// Is the same chord button clicked, or a different btn?
	selChordbutton = (ctl->IdNumber & 0x0F) + GuiApp->SelectedSubCtl;
	if (selChordbutton != SelChordbutton)
	{
		register unsigned char	upd;

		upd = (0x01 << SelChordbutton) | (0x01 << selChordbutton);
		SelChordbutton = selChordbutton;
		if (upd & 0x0f)
			GuiCtlUpdate(GuiApp, MainWin, &ChordAsnList1Ctl.Ctl, GUIUPDATE_SELECTION | GUIUPDATE_SUB_MASK(upd & 0x0f));
		if (upd & 0xf0)
			GuiCtlUpdate(GuiApp, MainWin, &ChordAsnList2Ctl.Ctl, GUIUPDATE_SELECTION | GUIUPDATE_SUB_MASK(upd >> 4));
	}
}

static void ctl_assign_chord(register GUICTL * ctl)
{
	unsigned char *	button;

	button = &ChordButtons[SelChordbutton << 1];
	button[0] = ((ChordRootCtl.Value + 1) << 4) | ChordModesCtl.Select;
	button[1] = ChordAdd7Ctl.SelectMask;
	GuiCtlUpdate(GuiApp, MainWin, (SelChordbutton >= 4 ? &ChordAsnList2Ctl.Ctl : &ChordAsnList1Ctl.Ctl), GUIUPDATE_VALUE | GUIUPDATE_SUB_MASK(0x0F));
}

static void chordsel_msg_handler(void)
{
	register GUICTL *		ctl;
	register uint32_t		msgType;

	msgType = GuiApp->Command;

	if ((ctl = GuiApp->SelectedCtl))
	{
		if (GuiMsgIsPreset(msgType))
		{
			if (GuiMsgIsMouseOn(msgType)) showSongEdit();
		}

		else if (GuiMsgIsValueChange(msgType) && ctl->Ptr) ((CTLDATAFUNC)(ctl->Ptr))(ctl);
	}
}

static void setup_chords(register GUICTL * ctl)
{
	GuiMsgFunc = &chordsel_msg_handler;

	GuiApp->WinInfo.Options = GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;
	GuiApp->WinInfo.ControlsList = ASSIGNCHORDBTNCTLS;
	GuiApp->WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW;
	GuiApp->Window = MainWin;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_CONTROLS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PRESET_LOWER);

	set_play_btn(0);

//	clearMainWindow();
}












void storeSongCmd(register unsigned char * msg)
{
	register unsigned char *	ptr;

	if (msg[0] != 0xff)
	{
		SongEventPtr = &msg[1];
		if ((ptr = insert_event(0, msg[0], 2)) < SongEndPtr) memcpy(ptr, &msg[1], 2);
	}
	showSongEdit();
}













/******************** song_edit_keypress() ********************
 * Handles user QWERTY keyboard input for event grid.
 */

static void song_edit_keypress(void)
{
	register uint32_t action;

	action = GuiMsgAction(GuiApp->Command);

	// If a function key, then use this to set the repeat
	if (action >= GUIMSG_ACTION_F1 && action <= GUIMSG_ACTION_F1 + SEL_TYPE_TIMESIG)
	{
		action -= GUIMSG_ACTION_F1;
		SongEdSelTypeCtl.Value = action;
		ctl_set_songtype(0);
	}

	else if (action >= '1' && action <= '9')
	{
		if (!BeatInPlay)
		{
			action -= '1';
			if (GuiApp->Qualifiers & (GUIMSG_FLAG_NUMPAD|GUIMSG_FLAG_CTRL))
			{
				action = QuantizeKeys[action];
				if (action != 0xff)
				{
					Quantize = action;
					ctl_set_quantize(0);
				}
			}
			else
			{
				if (action >= 8)
					ctl_no_chord(0);
				else
				{
					register GUICTL *		ctl;

					ctl = &ChordList1Ctl.Ctl;
					if (action >= 4)
					{
						ctl = &ChordList2Ctl.Ctl;
						action -= 4;
					}
					GuiApp->SelectedSubCtl = 4 - (4 - action);
					ctl_insert_chord(ctl);
				}
			}
		}
	}

	else switch (action)
	{
		case GUIMSG_ACTION_INSERT:
			ctl_insert_event(0);
			break;

		case GUIMSG_ACTION_DEL:
		{
			ctl_delete_event(0);
			break;
		}

		case GUIMSG_ACTION_PAGE_UP:
		{
			register unsigned char	amt;

			if (TopMeasure > 1)
			{
				amt = LastShownMeasure - TopMeasure;
				if (TopMeasure - 1 < amt)
				{
					SelectedBox.Measure = TopMeasure = 1;
					goto redraw2;
				}

				TopMeasure -= amt;
				LastShownMeasure -= amt;
				if (SelectedBox.Measure > TopMeasure) SelectedBox.Measure = TopMeasure;
				if (SelectedBox.Measure > LastShownMeasure) SelectedBox.Measure = LastShownMeasure;
				goto redraw2;
			}

			break;
		}

		case GUIMSG_ACTION_PAGE_DOWN:
		{
			register unsigned char	amt;

			amt = Times.EndMeasure - LastShownMeasure;
			if (!BeatInPlay && amt)
			{
				// Get page height in measures
				if (LastShownMeasure - TopMeasure < amt) amt = LastShownMeasure - TopMeasure;
				TopMeasure += amt;
				goto redraw2;
			}
			break;
		}

		case GUIMSG_ACTION_HOME:
		{
			if (!BeatInPlay)
			{
				resetGridPosition();
				goto redraw;
			}
			break;
		}

		case GUIMSG_ACTION_END:
		{
			register unsigned char	amt;

			amt = Times.EndMeasure - LastShownMeasure;
			if (!BeatInPlay && amt)
			{
				SelectedBox.Measure = Times.EndMeasure;
				SelectedBox.Ppqn = Times.EndPpqn;
				TopMeasure += amt;
redraw2:		if (SelectedBox.Measure < TopMeasure) SelectedBox.Measure = TopMeasure;
				LastShownMeasure = 0xff;
redraw:		updateSongGrid2();
			}
			break;
		}
/*
		case GUIMSG_ACTION_LEFT:
		{
			if (!BeatInPlay && SelectedBox.Measure > 1)
			{
				SelectedBox.Measure--;
				if (SelectedBox.Measure < TopMeasure) goto up;
				goto redraw;
			}
			break;
		}

		case GUIMSG_ACTION_RIGHT:
		{
			if (!BeatInPlay && SelectedBox.Measure < Times.EndMeasure)
			{
				SelectedBox.Measure++;
				if (SelectedBox.Measure > LastShownMeasure) goto down;
				goto redraw;
			}
			break;
		}

*/
		// ======= UP arrow key =======
		case GUIMSG_ACTION_UP:
		// ======= DOWN arrow key =======
		case GUIMSG_ACTION_DOWN:
		{
			register unsigned char *	ptr;

			ptr = find_measure();
			if (ptr < SongEndPtr && ptr[1] == SelectedBox.Measure)
			{
				register unsigned char		type;

				type = SongEdSelTypeCtl.Value;
				if (type >= SEL_TYPE_VARI)
				{
					if (!(ptr[0] & TypeBytes[type])) break;
					ptr = skip_measure_events(ptr, TypeBytes[type]);
					switch (type)
					{
						case SEL_TYPE_MARK:
						{
							register uint32_t			letter;

							type = ptr[0];
							letter = (0x00000001 << type);
							LabelMask &= ~letter;
							for (;;)
							{
								if (action == GUIMSG_ACTION_UP)
								{
									letter <<= 1;
									++type;

									if (letter == 0x04000000)
									{
										letter = 0x00000001;
										type = 0;
									}
								}
								else
								{
									letter >>= 1;
									if (!type)
									{
										type = 26;
										letter = 0x02000000;
									}
									type--;
								}

								if (!(LabelMask & letter)) break;
							}

							LabelMask |= letter;
							ptr[0] = type;
							goto redraw;
						}
					}
				}
				else
				{
					register unsigned char		mask;

					mask = (type >= SEL_TYPE_VOL) ? ~0x3F : 0xFF;

					for (;;)
					{
						ptr = skip_event(ptr);
						if (ptr >= SongEndPtr || (ptr[0] & SONG_MEASURE_START) || ptr[0] >= SelectedBox.Ppqn + PpqnPerBox[Quantize]) break;
						if (ptr[0] >= SelectedBox.Ppqn && (ptr[1] & mask) == TypeBytes[type])
						{
							ptr += 2;
							switch (type)
							{
								case SEL_TYPE_VOL:
								{
									if (action == GUIMSG_ACTION_UP)
									{
										if (ptr[0] < 100)
										{
											ptr[0]++;
											goto redraw;
										}
									}
									else
									{
										if (ptr[0])
										{
											ptr[0]--;
											goto redraw;
										}
									}
									break;
								}
							}

							break;
						}
					}
				}
			}

			break;
		}
		case GUIMSG_ACTION_SPACE:
			startSongPlay(0);
	}
}





static void update_event_ctls(void)
{
	register unsigned char *	ptr;
	register unsigned char		type;

	ptr = find_measure();

	type = TypeBytes[SongEdSelTypeCtl.Value];

	if (ptr < SongEndPtr && ptr[1] == SelectedBox.Measure)
	{
		if (type >= SEL_TYPE_VARI)
		{
			if (!(ptr[0] & type)) goto none;
			ptr = skip_measure_events(ptr, type);
		}
		else
		{
			register unsigned char		mask;

			mask = (type >= SONGEVT_VOL) ? ~0x3F : 0xFF;
			for (;;)
			{
				ptr = skip_event(ptr);
				if (ptr >= SongEndPtr || (ptr[0] & SONG_MEASURE_START) || ptr[0] >= SelectedBox.Ppqn + PpqnPerBox[Quantize]) goto none;
				if (ptr[0] >= SelectedBox.Ppqn && (ptr[1] & mask) == type)
				{
					ptr += 2;
					break;
				}
			}
		}
	}
	else
none:	ptr = 0;

	switch (SongEdSelTypeCtl.Value)
	{
//		case SEL_TYPE_VARI:
//			link = &VariationCtls[0];
//			break;

		case SEL_TYPE_MUTE:
			if (!ptr) type = 0;
			else type = ptr[-1];
			MutePlayerCtl.SelectMask = type & 0x0f;
			MuteEnableCtl.Select = ((type >> 4) & 0x01);
			ctl_update_full_ctl(&MutePlayerCtl.Ctl);
			ctl_update_full_ctl(&MuteEnableCtl.Ctl);
//			break;

//		case SEL_TYPE_PATCH:
//		case SEL_TYPE_VOL:
//			link = MUSICIANCTLS;
//			break;

//		case SEL_TYPE_CHORD:
//			link = CHORDEVENTCTLS;
//			break;

//		default:
//			goto out;
	}
//out:
	return;
}



/**************** ctl_set_songtype() *****************
 * Sets the extra guictls displayed depending upon which
 * type of event is being displayed/edited on the event grid.
 */

static void ctl_set_songtype(register GUICTL * ctl)
{
	register GUICTL *		link;

	// Caller wants to init to an event type displayed?
	if (!ctl)
	{
		GuiApp->SelectedCtl = &SongEdSelTypeCtl.Ctl;
		GuiApp->ArrowsValue = SongEdSelTypeCtl.Value;
		GuiCtlSetValue(GuiApp, GUICVALUE_CTL_CLICK);
	}

	switch (SongEdSelTypeCtl.Value)
	{
		case SEL_TYPE_VARI:
			link = VARIATIONCTLS;
			break;

		case SEL_TYPE_MUTE:
			link = MUTECTLS;
			break;

		case SEL_TYPE_PATCH:
		case SEL_TYPE_VOL:
			link = MUSICIANCTLS;
			break;

		case SEL_TYPE_CHORD:
			link = CHORDEVENTCTLS;
			break;

		default:
			link = OTHERCTLS;
	}

	// Link the editing ctls for the selected event type into main window
	SubGrpCtl.Child = link;

	ctl_update_full_ctl(&SubGrpCtl.Ctl);
	updateSongGrid2();

	update_event_ctls();
}

static void doSaveSongDlg(void);

static void edit_song_handler(void)
{
	register uint32_t			msgType;

	msgType = GuiApp->Command;

	if (msgType == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_DRAW))
	{
		register uint16_t	top, arrowsize;

//		GuiApp->Window = MainWin;

		arrowsize = GuiGetMetric(GuiApp, GUIMETRIC_ARROW);
		ArrowsBox.Right = GuiApp->DrawParams.FreeArea.Width;
		ArrowsBox.Left = ArrowsBox.Right - arrowsize;
		ArrowsBox.Top = top = GuiApp->DrawParams.FreeArea.Top;
		ArrowsBox.Bottom = ArrowsBox.Top + arrowsize;
		GuiTextSetColor(GuiApp, (TopMeasure < 2) ? GUICOLOR_GRAY : GUICOLOR_BLACK);
		GuiCtlDrawArrow(GuiApp, &ArrowsBox, GUIDRAW_ARROWUP);
		ArrowsBox.Top = ArrowsBox.Bottom + GuiGetMetric(GuiApp, GUIMETRIC_YBORDER);
		ArrowsBox.Bottom = ArrowsBox.Top + arrowsize;
		GuiTextSetColor(GuiApp, (LastShownMeasure >= Times.EndMeasure) ? GUICOLOR_GRAY : GUICOLOR_BLACK);
		GuiCtlDrawArrow(GuiApp, &ArrowsBox, GUIDRAW_ARROWDOWN);
		ArrowsBox.Top = top;
		goto out;
	}

	if (msgType == (GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_SIGNAL))
	{
		handleThreadMsg();
		goto out;
	}

	if (GuiMsgIsMouseOn(msgType))
	{
		register GUICTL * 	ctl;

		msgType &= GUIMSG_ACTION_MASK;

		// Click on the up or down scroll arrows
		if (GuiApp->Mouse.AbsX >= ArrowsBox.X && GuiApp->Mouse.AbsX < ArrowsBox.Width &&
			 GuiApp->Mouse.AbsY >= ArrowsBox.Y && GuiApp->Mouse.AbsY < ArrowsBox.Height)
		{
			GuiApp->Command = (GuiApp->Mouse.AbsY < ArrowsBox.Y + ((ArrowsBox.Height - ArrowsBox.Y)/2) ? GUIMSG_TYPE_KEY_ON|GUIMSG_ACTION_PAGE_UP : GUIMSG_TYPE_KEY_ON|GUIMSG_ACTION_PAGE_DOWN);
			goto key;
		}

		if ((ctl = GuiApp->SelectedCtl))
		{
			if (GuiCtlType(ctl) < GUI_LIST_TYPE)
			{
				if (msgType == GUIMSG_ACTION_CLICK)
				{
					if (ctl == &SongEdDone.Ctl)
					{
						doSaveSongDlg();
						goto out;
					}

					if (ctl->Ptr == &PlayFuncs)
						startSongPlay(ctl);

					// During play, only the "Stop Play" and Event Type ctls are functional
					else if (ctl->Ptr && (!BeatInPlay || ctl == &SongEdSelTypeCtl.Ctl))
					{
						register GUICTLVOIDFUNCPTR * 	func;

						if ((ctl->Flags & SETFUNC_ONLY_PTR) &&
							GuiCtlHasNumOfLabels(ctl) && ((GUICTL_PUSH *)ctl)->NumOfLabels > 1)
						{
							register GUICTLVOIDFUNCPTR **	ptr;

							ptr = ((GUICTLVOIDFUNCPTR **)(ctl->Ptr));
							func = ptr[GuiApp->SelectedSubCtl];
						}
						else
							func = (GUICTLVOIDFUNCPTR *)(ctl->Ptr);

						func(ctl);
					}
				}
			}

			// Click on song edit grid
			else if (ctl == &SongGridCtl.Ctl)
			{
				SetFlags = GuiApp->Qualifiers | (msgType == GUIMSG_ACTION_POPUPMENU ? 0x80 : 0);

				if (msgType == GUIMSG_ACTION_CLICK || msgType == GUIMSG_ACTION_POPUPMENU)
				{
					OldClickX = ClickX;
					OldClickY = ClickY;
					ClickX = GuiApp->Mouse.X + ctl->X;
					ClickY = GuiApp->Mouse.Y + ctl->Y;
					GuiCtlUpdate(GuiApp, MainWin, ctl, GUIUPDATE_SELECTION);

					// Tell grid drawing function to update the current measure #
					SelectedBox.Measure = 0;
				}
			}
		}
	}

	else if (GuiMsgIsKeyOn(msgType))
key:	song_edit_keypress();

out:
	return;
}




#pragma pack(1)
typedef struct {
	GUIAREA *			Area;
	GUICHECKBOX			Check;
	GUIBOX				Box;
	EVENT_TIME			BoxTime;
	unsigned char		DisplayFlags;
	unsigned char		NextEvtMeasure;
} SONGVARS;
#pragma pack()



static unsigned char isSelectedBox(register EVENT_TIME * boxTime)
{
	return (SelectedBox.Measure == boxTime->Measure && SelectedBox.Ppqn >= boxTime->Ppqn && SelectedBox.Ppqn < boxTime->Ppqn + PpqnPerBox[Quantize]) ? 1 : 0;
}



static void add_to_desc(const char *, register SONGVARS *);
static char * get_desc_buffer(register SONGVARS *);

static unsigned char * collect_other_events(register unsigned char * ptr, register SONGVARS * var)
{
	register unsigned char	choice, type;

	// If a particular evt is selected for display, and it appears on the current beat (box),
	// then display its value. Note: Depending upon quantization, we may need to display more
	// than 1 evt per box
	choice = getEventChoice(0);

	while (ptr < SongEndPtr && !(ptr[0] & SONG_MEASURE_START) && ptr[0] < var->BoxTime.Ppqn + PpqnPerBox[Quantize])
	{
		unsigned char		evttime;

		evttime = *ptr++;

		type = *ptr++;
		if (type < SONGEVT_CHORD)
		{
			// SONGEVT_CMD
			ptr += 2;
			if (choice == SONGEVT_CMD)
			{
				var->Area->ItemIndex = (makeSongCmdStr(ptr - 3, get_desc_buffer(var)) - &GuiApp->String[0]);
				goto print_it;
			}
		}

		else if (type < SONGEVT_VOL)
		{
			if (type < SONGEVT_TEMPO)
			{
				// SONGEVT_CHORD
				register unsigned char	chord;

				chord = *ptr++;
				if (choice == SONGEVT_CHORD)
				{
					if (chord)
					{
						formatChordName((char *)SongEndPtr, chord, type & 0x03);
						goto copy;
					}

					add_to_desc("No chord", var);
					goto print_it;
				}
			}

			// SONGEVT_TEMPO
			else
			{
				type = *ptr++;
				if (choice == SONGEVT_TEMPO)
				{
					if (type >= 20)
					{
						sprintf((char *)SongEndPtr, "%u BPM", type);
						goto copy;
					}

					if (type)
					{
						add_to_desc(type >= 10 ? "Accel." : "Rit.", var);
						goto print_it;
					}

					add_to_desc("Style BPM", var);
					goto print_it;
				}
			}
		}
		else if (type >= SONGEVT_VOL)
		{
			switch (SONGEVT_MASK_ROBOT(type))
			{
				case SONGEVT_PATCH:
				{
					if (choice == SONGEVT_PATCH)
					{
						add_to_desc(getInstrumentName(*((void **)ptr)), var);
						ptr += sizeof(void *);
						goto print_it;
					}

					ptr += sizeof(void *);
					break;
				}

				case SONGEVT_VOL:
				{
					register unsigned char	vol;

					vol = *ptr++;
					if (choice == SONGEVT_VOL)
					{
						sprintf((char *)SongEndPtr, "%c%u", *getMusicianName(type & 0x1f), vol);
copy:					add_to_desc((char *)SongEndPtr, var);
						goto print_it;
					}

					break;
				}

				case SONGEVT_MUTE:
				{
					if (choice == SONGEVT_MUTE)
					{
						register unsigned char	musicianNum;
						register char *			str;

						str = get_desc_buffer(var);
						strcpy(str, (type & (ACCOMP_ON >> 2)) ? "On" : "Off");
						str += (str[2] ? 3 : 2);
						type &= 0x0f;
						musicianNum = 0;
						while (type)
						{
							if (type & (0x01 << musicianNum))
							{
								*str++ = ' ';
								strcpy(str, getMusicianName(musicianNum));
								str += strlen(str);
							}

							type &= ~(0x01 << musicianNum);
							musicianNum++;
						}

						var->Area->ItemIndex = (str - &GuiApp->String[0]);

						var->DisplayFlags |= 0x80;

						// Fill in the grid box
print_it:			var->Check.HollowBox = 0;

						var->DisplayFlags++;

						// If this evt isn't exactly on the downbeat of the grid's box, show an X in the box
						if (evttime != var->BoxTime.Ppqn) var->Check.XColor = GUICOLOR_BLACK;
					}

					break;
				}
			}
		}
	}

	return ptr;
}

static char * get_desc_buffer(register SONGVARS * var)
{
	register char *		to;

	to = &GuiApp->String[0] + var->Area->ItemIndex;
	if (var->Area->ItemIndex)
	{
		if (!var->Area->XPos) var->Area->XPos = var->Area->ItemIndex;
		*to++ = ',';
		*to++ = ' ';
		var->Area->ItemIndex += 2;
	}

	return to;
}

static void add_to_desc(const char * str, register SONGVARS * var)
{
	register char *		to;

	to = get_desc_buffer(var);
	while ((*to++ = *str++));
	to--;
	var->Area->ItemIndex = (to - &GuiApp->String[0]);
}

static int32_t draw_loop_open(register STACK_DISPLAY * point, register int32_t x, register int32_t y)
{
	if (point->Type)
	{
		GuiTextDraw(GuiApp, x, y, &OpenLoopBrace[0]);
		x += GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH);
	}
	else
	{
		GuiTextDraw(GuiApp, x, y, &RepeatOpen[0]);
		x += RepeatSignWidth + (GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH) >> 1);
	}
	return x;
}

/****************** collect_events() ****************
 * Determines whether there are any of the desired
 * events (chosen via the event types GUICTL) at a
 * particular box on the grid (at BoxTime). If so,
 * informs caller to fill in the box with a blue
 * color, and perhaps also an X if the events don't
 * fall exactly on the beat.
 */

static unsigned char * collect_events(register unsigned char * ptr, register SONGVARS * var)
{
	unsigned char		type;

	type = ptr[0];
	if (type & SONG_MEASURE_START)
	{
		register unsigned char	val, choice;

		// Did we hit the next measure? If so, update meas #
		var->NextEvtMeasure = ptr[1];
		if (var->BoxTime.Measure != ptr[1]) goto out;

		// Push any loops in this measure
		ptr = push_gridLoops(ptr);

		// Process meas evts. If a particular meas evt is selected for display, and it appears on the
		// current beat (box), then display its value
		if ((choice = SongEdSelTypeCtl.Value) >= SEL_TYPE_VARI && choice < SEL_TYPE_MARK)
		{
			choice = TypeBytes[choice];
			if (choice & type) var->Check.HollowBox = 0;
		}
		else
			choice = 0;

		if (type & SONGMEAS_VARIATION)
		{
			val = *ptr++ + 1;
			if (choice & SONGMEAS_VARIATION)
			{
				if (val > 3) val = 0;
				add_to_desc(getVariationName(val), var);
				if (BoxSize < MeasureNumWidth) var->Area->ItemIndex = 1;
			}
		}

		if (type & SONGMEAS_STYLE)
		{
			if (choice & SONGMEAS_STYLE) add_to_desc(getStyleName(*((void **)(ptr))), var);
			ptr += sizeof(void *);
			GuiApp->String[var->Area->ItemIndex] = 0;
		}

		if (type & SONGMEAS_MARK)
			var->Area->YPos = *ptr++ + 'A';

		if (type & SONGMEAS_TIMESIG)
		{
			val = *ptr++;
		}
	}

	if (var->NextEvtMeasure == var->BoxTime.Measure)
		ptr = collect_other_events(ptr, var);
out:
	return ptr;
}

/************** draw_select_marker() ***************
 * Draws the "Location marker" (a green box) where
 * the user has set that marker upon the event grid.
 */

static void draw_select_marker(register SONGVARS * var)
{
	// Save the pixel position of box for redrawing
	ClickX = var->Box.X = var->Check.X;
	ClickY = var->Box.Y = var->Check.Y - var->Box.Height;

	var->Box.Width = BoxSize;
	GuiWinRect(GuiApp, &var->Box, GUICOLOR_GREEN | GUIBORDERCOLOR(GUICOLOR_BLACK));
}

static void color_spacing(register SONGVARS * var)
{
	if (!var->DisplayFlags)
	{
		register uint32_t	temp;

		temp = var->Box.Width;
		var->Box.Width = MeasureNumWidth;
		GuiWinRect(GuiApp, &var->Box, GUICOLOR_VIOLET | GUIBORDERCOLOR(GUICOLOR_BLACK));
		var->DisplayFlags = 1;
		GuiTextSetColor(GuiApp, GUICOLOR_BLACK);
		var->Box.Width = temp;
	}
}

#define TIME_SIG	4

/***************** songedit_drawing() ***************
 * Draws the event grid of the song edit screen.
 */

static int32_t songedit_drawing(void * appdata, GUIAPPHANDLE app)
{
	SONGVARS							var;
	uint32_t							measureWidth;
	register unsigned char *	ptr;
	register GUIAREA *			area;

	var.Area = area = GuiApp->Area;

	// If the window has been resized, return to the start of the song
	if (GuiApp->Command == GUICMD_RESIZE) resetGridPosition();

	if (!(GuiApp->Command & (GUICMD_RESIZE|GUICMD_DRAW))) goto out;

	GridX2 = 0;

	// Locate to the measure at the top of the grid, popping/pushing
	// loops/repeats on the loop start for the main drawing thread
	{
	register unsigned char	temp;

	temp = SelectedBox.Measure;
	var.BoxTime.Measure = SelectedBox.Measure = TopMeasure;
	ptr = find_measure();
	SelectedBox.Measure = temp;
	}

	// Get # of grid boxes in a measure based on timesig and quantization
	if (BoxesPerBeat & 0x80)
		measureWidth = (TIME_SIG >> 1) * 3;
	else
		measureWidth =	BoxesPerBeat * TIME_SIG;

	if (area->Box.Right - area->Box.Left < MeasureNumWidth + (16 * measureWidth))
	{
		memcpy(&var.Check, area, sizeof(GUIBOX));
		GuiTextDrawMsg(GuiApp, "You must increase the window size/resolution to view this quantize setting.", (GUIBOX *)&var.Check, GUICOLOR_BLUE|GUIDRAW_SMALLTEXT);
out:	return 0;
	}
	else
	{
		unsigned char		timeSig;
		unsigned char		padding;

		{
		register uint32_t	size;
		// Calc width of a box given window's current width
		var.Check.Height = ((area->Box.Right - area->Box.Left) - MeasureNumWidth);
		BoxSize = var.Check.Height / measureWidth;
		var.Check.Width = measureWidth;
		size = MeasureNumWidth;
		for (;;)
		{
			var.Check.Width += measureWidth;
			size += MeasureNumWidth;
			var.Box.Y = ((area->Box.Right - area->Box.Left) - size) / var.Check.Width;
			if (var.Box.Y < MaxBoxSize) break;
			BoxSize = var.Box.Y;
		}
		}
		if (BoxSize < 16) BoxSize = 16;

		// Calc width of a measure (ie at least 1 measure worth of boxes must fit on a line)
		measureWidth *= BoxSize;

		// Reduce box size by 1/4 to leave room for padding between boxes
		if ((BoxSize >> 2) > 4) padding = 8;
		else padding = (BoxSize >> 2);
		BoxSize -= padding;

		// Location marker not drawn yet
		var.Box.Width = 0;

		var.Check.HollowShadow = 1;
		var.Box.Height = GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT);
		var.Check.Y = area->Box.Top + var.Box.Height;
		var.Check.ShadowColor = GUICOLOR_BLACK;
		var.Check.BoxColor = GUICOLOR_LIGHTBLUE;
		var.Check.Width = var.Check.Height = BoxSize;

		timeSig = TIME_SIG;
		var.Check.X = area->Box.Left;
		while (var.BoxTime.Measure <= Times.EndMeasure)
		{
			// If we can't fit another complete measure on this line, advance to next line
			if (var.Check.X + measureWidth > area->Box.Right - area->Box.Left)
			{
//				if (var.Check.X == area->Box.Left) return;
				if (GridX2 < var.Check.X - padding) GridX2 = var.Check.X - padding;
				var.Check.Y += BoxSize + YSpace + var.Box.Height;
				if (var.Check.Y + BoxSize > area->Box.Bottom) break;

				var.Check.X = area->Box.Left;
			}

			// Update for next meas
			var.BoxTime.Ppqn = 0;
			var.Check.X += MeasureNumWidth;
			var.Box.Y = var.Check.Y - var.Box.Height;

			do
			{
				if ((SongGridCtl.Ctl.Flags & GUICFLAG_SEL_CHANGE) && OldClickY < var.Check.Y + BoxSize + YSpace && OldClickX < var.Check.X + BoxSize + padding)
				{
					GUIBOX	box;

					// Unhighlight current box
					box.X = OldClickX - 1;
					box.Y = OldClickY - 1;
					box.Height = var.Box.Height + 2;
					box.Width = BoxSize + 2;
					GuiWinRect(GuiApp, &box, GUICOLOR_BACKGROUND);
					OldClickX = OldClickY = -1;
				}

				// We need to update Location marker (to this event box) due to user click?
				if (!SelectedBox.Measure)
				{
					if (ClickY < var.Check.Y + BoxSize + YSpace && ClickX < var.Check.X + BoxSize + padding)
					{
						SongGridCtl.Ctl.Flags |= GUICFLAG_REDRAW_EVTDESC;
						SelectedBox.Measure = var.BoxTime.Measure;
						SelectedBox.Ppqn = var.BoxTime.Ppqn;

						update_event_ctls();

						// Ctrl + left/right = set Start/End marker
						if ((SetFlags & (0x80|GUIMSG_FLAG_CTRL)) == (0x80|GUIMSG_FLAG_CTRL)) ctl_set_endmark(&SongEdEMarkCtl.Ctl);
						else if (SetFlags & GUIMSG_FLAG_CTRL) ctl_set_startmark(&SongEdSMarkCtl.Ctl);

						// Shift + left/right = insert/delete event
						if ((SetFlags & (0x80|GUIMSG_FLAG_SHIFT)) == (0x80|GUIMSG_FLAG_SHIFT)) ctl_delete_event(0);
						else if (SetFlags & GUIMSG_FLAG_SHIFT) ctl_insert_event(0);

						// Alt + left/right = insert/delete measure
						if ((SetFlags & (0x80|GUIMSG_FLAG_ALT)) == (0x80|GUIMSG_FLAG_ALT)) ctl_delete_measure(0);
						else if (SetFlags & GUIMSG_FLAG_ALT) ctl_insert_measure(0);

						goto mark;
					}
				}

				// Draw the Location marker above this event box?
				else if (!var.Box.Width && isSelectedBox(&var.BoxTime))
mark:				draw_select_marker(&var);

				{
				// Get the description area. It's where the currently selected box's extra events are displayed.
				// Located on the right side of the window, between the scroll arrows (on top) and the grid (below)
				GUIBOX		descArea;

				descArea.X = SongEdRepGrpCtl.Ctl.X;
				descArea.Y = SubGrpCtl.Ctl.Y;
				descArea.Height = (SongGridCtl.Ctl.Y - YSpace) - descArea.Y;
				descArea.Width = MainWinArea.Width - descArea.X;

				// Blank desc area
				if (SongGridCtl.Ctl.Flags & GUICFLAG_REDRAW_EVTDESC)
				{
					SongGridCtl.Ctl.Flags &= ~GUICFLAG_REDRAW_EVTDESC;
					GuiWinRect(GuiApp, &descArea, 0);
				}

				descArea.Width += descArea.X;
				descArea.Height += descArea.Y;

				// If there are the desired type of events within the duration of this box,
				// then draw a colored box, perhaps also with a X
				area->YPos = var.Check.XColor = 0;
				var.Check.HollowBox = 1;
				if (ptr < SongEndPtr)
				{
					// Check for events of interest, and format (but don't yet display) output listing
					area->XPos = area->ItemIndex = var.DisplayFlags = 0;
					ptr = collect_events(ptr, &var);

					// Any event info to display?
					if (!area->XPos) area->XPos = area->ItemIndex;
					GuiApp->String[area->ItemIndex] = 0;
					if (GuiApp->String[0])
					{
						// For cmds, don't display on the grid -- Only in the description area. Too much text
						if (SongEdSelTypeCtl.Value == SEL_TYPE_CMD)
						{
							if (isSelectedBox(&var.BoxTime)) GuiTextDrawMsg(GuiApp, &GuiApp->String[0], &descArea, GUICOLOR_RED);
						}
						else
						{
							register char	chr;

							// For mute, display only "On" or "Off" above the grid box
							if (var.DisplayFlags & 0x80) area->XPos = (GuiApp->String[2] == ' ' ? 2 : 3);
							chr = GuiApp->String[area->XPos];
							GuiApp->String[area->XPos] = 0;

							// Display the first event over the grid box
							GuiTextSetColor(GuiApp, GUICOLOR_DARKGRAY);
							GuiTextDraw(GuiApp, var.Check.X, var.Box.Y, &GuiApp->String[0]);
							GuiApp->String[area->XPos] = chr;

							// If more than 1 event, draw all of them in the Desc area
							if (isSelectedBox(&var.BoxTime) && var.DisplayFlags > 1)
							{
								GuiTextDrawMsg(GuiApp, &GuiApp->String[0], &descArea, GUICOLOR_RED|GUIDRAW_SMALLTEXT);
								GuiTextSetLarge(app, MainWin);
							}
						}
					}
				}
				}

				// Is this the downbeat (first box) of the measure?
				if (!var.BoxTime.Ppqn)
				{
					register char *			str;
					register uint32_t			x;

					var.Box.X = x = var.Check.X - MeasureNumWidth;
					var.DisplayFlags = 0;

					// If the start marker is set here, draw the { in red
					if (StartMarker == var.BoxTime.Measure)
					{
						color_spacing(&var);
						GuiTextSetColor(GuiApp, GUICOLOR_RED);
						GuiTextDraw(GuiApp, x, var.Box.Y, &OpenLoopBrace[0]);
						x += GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH);
					}

					// Display any loop/repeat open braces, or any repeat endings
					{
					register STACK_DISPLAY *	point;

					point = (STACK_DISPLAY *)GridStackHead;
					while ((STACK_DISPLAY *)GridStackPtr <= --point)
					{
						register unsigned char		color;

						GuiTextSetColor(GuiApp, GUICOLOR_BLACK);

						// If loop start, display the open mark
						if (point->StartMeasure == var.BoxTime.Measure)
						{
							color_spacing(&var);
							x = draw_loop_open(point, x, var.Box.Y);
						}

						// If we're in a repeat, check if its Ending1 or Ending2 matches this meas #.
						// If so, then display the ending bracket [
						if (!point->Type)
						{
							if (point->Ending1Measure == var.BoxTime.Measure)
							{
								color = point->Ending1Mask;
								goto repEnding;
							}
							if (point->Ending2Measure == var.BoxTime.Measure)
							{
								register char	chr;

								color = point->Ending2Mask;
repEnding:					str = &GuiApp->String[0];
								*str++ = '[';
								chr = '1';

								while (color)
								{
									if (color & 0x01)
									{
										if (str - 1 > &GuiApp->String[0]) *str++ = ',';
										*str++ = chr;
									}

									chr++;
									color >>= 1;
								}
								*str = 0;

								color_spacing(&var);
								GuiTextDraw(GuiApp, x, var.Box.Y, &GuiApp->String[0]);
							}
						}
					}
					}

					x = var.Check.X - MeasureNumWidth;

					// No user-defined marker to show?
					if (!area->YPos)
					{
						// If the end, display "End"
						if (var.BoxTime.Measure == Times.CodaMeasureNum)
						{
							str = (char *)&EndStr[0];
							goto draw;
						}

						// User wants to show measure #'s?
						if (SongEdMeasNumCtl.SelectMask)
						{
							// Print the measure #
							str = &GuiApp->String[0];
							sprintf(str, "%u", var.BoxTime.Measure);
							x += GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH) * (var.BoxTime.Measure < 10 ? 2 : 1);
draw:						GuiTextSetColor(GuiApp, GUICOLOR_GRAY);
							GuiTextDraw(GuiApp, x, var.Check.Y + ((BoxSize - GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT)) >> 1), str);
						}
					}

					// Display user-assigned letter (marker) for this measure if any
					else
					{
						str = &GuiApp->String[0];
						str[0] = area->YPos;
						str[1] = 0;
						var.Box.X = x;
						var.Box.Y = var.Check.Y + ((BoxSize - GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT)) >> 1);
						x = var.Box.Width; //save
						var.Box.Width = GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH) * 2;
						GuiWinRect(GuiApp, &var.Box, GUICOLOR_DARKGREEN | GUIBORDERCOLOR(GUICOLOR_BLACK));
						GuiTextSetColor(GuiApp, GUICOLOR_RED);
						GuiTextDraw(GuiApp, var.Box.X, var.Box.Y, &GuiApp->String[0]);
						var.Box.Width = x; //restore
					}
				}

				// Draw the event box, possibly checked
				var.Check.ShadowColor = GUICOLOR_BLUE;
				if (BoxesPerBeat == 1)
				{
					if (!var.BoxTime.Ppqn) var.Check.ShadowColor = GUICOLOR_RED;
				}
				else if (!(var.BoxTime.Ppqn % 24))
					var.Check.ShadowColor = GUICOLOR_RED;
				GuiCtlDrawCheck(GuiApp, &var.Check);

				// If the end, finish up and make sure the Location marker is set
				if (var.BoxTime.Measure >= Times.EndMeasure && var.BoxTime.Ppqn >= Times.EndPpqn)
				{
					if (!SelectedBox.Measure)
					{
						SelectedBox.Measure = Times.EndMeasure;
						SelectedBox.Ppqn = Times.EndPpqn;
						draw_select_marker(&var);
					}

					var.Check.X += (uint32_t)BoxSize + (uint32_t)padding;
					break;
				}

				// next box location
				var.Check.X += (uint32_t)BoxSize + (uint32_t)padding;

				// Next box's time
				var.BoxTime.Ppqn += PpqnPerBox[Quantize];

				// Have we done a measure's worth of boxes at the current quantize setting?
			} while (var.BoxTime.Ppqn < (!(BoxesPerBeat & 0x80) ? (24 * timeSig) : 24));

			// Next measure
			var.BoxTime.Measure++;

			{
			register uint32_t			x;
			register char *			str;

			x = var.Check.X - padding;

			if (EndMarker == var.BoxTime.Measure)
			{
				x -= GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH);
				GuiTextSetColor(GuiApp, GUICOLOR_RED);
				GuiTextDraw(GuiApp, x, var.Box.Y, "}");
			}

			// If we're in a loop, check if its exit point matches the next meas #.
			// If so, then display the repeat close symbol before we draw the next
			// meas (ie, at the end of the current meas), and discard the STACK_DISPLAY
			str = &GuiApp->String[0];
			while (GridStackPtr < GridStackHead && ((STACK_DISPLAY *)GridStackPtr)->ExitMeasure <= var.BoxTime.Measure)
			{
				if (str != &GuiApp->String[0]) *str++ = ' ';
				if (((STACK_DISPLAY *)GridStackPtr)->Type)
					*str++ = '}';
				else
				{
					*str++ = ':';
					*str++ = '|';
					*str++ = '|';
				}

				GridStackPtr += sizeof(STACK_DISPLAY);
			}
			str[0] = 0;
			if (GuiApp->String[0])
			{
				area->ItemIndex = var.Box.Width;  //save
				var.Box.Width = GuiTextWidth(GuiApp, MainWin, &GuiApp->String[0]);
				var.Box.X = x - var.Box.Width;
				GuiWinRect(GuiApp, &var.Box, GUICOLOR_VIOLET | GUIBORDERCOLOR(GUICOLOR_BLACK));
				GuiTextSetColor(GuiApp, GUICOLOR_BLACK);
				GuiTextDraw(GuiApp, var.Box.X, var.Box.Y, &GuiApp->String[0]);
				var.Box.Width = area->ItemIndex; //restore
			}
			}
		}

		if (!GridX2) GridX2 = var.Check.X + BoxSize;
		LastShownMeasure = var.BoxTime.Measure - 1;
	}

	return 0;
}

static void showSongEdit(void)
{
	GuiApp->WinInfo.Options = GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_BACKGROUND_KEY|GUIWIN_OPT_BACKGROUND_CLICK|
			GUIWIN_OPT_ALL_MOUSEBTN|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_CUSTOM_DRAWING;
	GuiApp->SelectedCtl = GuiApp->WinInfo.ControlsList = MAINSCREENCTLS;
	GuiApp->SelectedSubCtl = 0;
	GuiMsgFunc = &edit_song_handler;
	init_setup_panel(GUI_WIN_SET_CONTROLS|GUI_WIN_SET_FOCUS|GUI_WIN_SET_OPTIONS);

	set_play_btn(&SongEdPlayCtl.Ctl);
}

static void doEdit(void)
{
	SongEndPtr = SongStartPtr + CurrentSongSheet->Size;
	initSongVars();
#ifndef NO_MIDI_IN_SUPPORT
	setMidiInSiphon(&edSongFilter, 1);
#endif
	showSongEdit();
	resetGridPosition();
	songInit();
}


/***************** songEdit() *************
 * Creates a new "skeleton" song in RAM, then
 * displays and operates the song edit screen.
 */

void songCreate(register unsigned char flag)
{
	CurrentSongSheet = (SONGSHEET *)TempBuffer;
	CurrentSongSheet->Next = (SONGSHEET *)-1;		// Indicates this is a temporary SONGSHEET -- not an already allocated one
	SongStartPtr = TempBuffer + sizeof(SONGSHEET) - 1;
	Times.EndVariation = 4;
	Times.EndPpqn = 0;

	if (flag)
	{
		Times.EndMeasure = 30;
		Times.CodaMeasureNum = 29;
		memcpy(SongStartPtr, &Skeleton[0], sizeof(Skeleton));
		CurrentSongSheet->Size = sizeof(Skeleton);
	}
	else
	{
		Times.EndMeasure = 3;
		Times.CodaMeasureNum = 2;
		CurrentSongSheet->Size = 0;
	}

	// Blank name
	CurrentSongSheet->Data[CurrentSongSheet->Size] = SetFlags = 0;
	doEdit();
}

/***************** songEdit() *************
 * Presents the names of all loaded songs so
 * the user can pick one to edit. Displays and
 * operates the song edit screen after user picks.
 */

static void song_edit(void)
{
	if (!CurrentSongSheet)
		enterSetupScreen();
	else
	{
		SongStartPtr = &CurrentSongSheet->Data[0];
		memcpy(TempBuffer, SongStartPtr, CurrentSongSheet->Size);
		memcpy(&Times, &CurrentSongSheet->Time.EndMeasure, sizeof(SONGTIMES));
		SongStartPtr = TempBuffer;
		SetFlags = 1;
		set_play_btn(&SongEdPlayCtl.Ctl);
		doEdit();
	}
}

static void showSongList(void);

void songEdit(void)
{
	CurrentSongSheet = 0;
	ReturnFunc = &song_edit;
	showSongList();
}

#endif // BB_NO_GUI















// =============================================
// Play a Song Sheet
// =============================================


void songLoopFlags(register unsigned char flag)
{
	SongFlags |= flag;
}

/****************** updateSongStop() ***************
 * Called by main thread after the beat thread stops
 * play.
 */

#ifndef BB_NO_GUI
static uint32_t updateSongStop(register GUICTL * ctl)
{
	// Update the Play/Stop button if we're in the song edit screen
	if (GuiMsgFunc == &edit_song_handler)
	{
		ctl_update_full_ctl(&SongEdPlayCtl.Ctl);
		updateSongGrid2();
	}
	return 0;
}
#endif




/******************* updateSongGrid() ******************
 * Forces redraw of the entire event grid, and the
 * selected event's description.
 */

#ifndef BB_NO_GUI
static void updateSongGrid2(void)
{
	SongGridCtl.Ctl.Flags |= GUICFLAG_REDRAW_EVTDESC;
	ctl_update_full_ctl(&SongGridCtl.Ctl);
}

void updateSongGrid(void)
{
	if (GuiMsgFunc == &edit_song_handler)
	{
		SelectedBox.Measure = PlayEvent.Measure;
		if ((LastShownMeasure < SelectedBox.Measure || TopMeasure > SelectedBox.Measure)) TopMeasure = SelectedBox.Measure;
//		SelectedBox.Ppqn = 0;
		updateSongGrid2();
	}
}
#endif




/**************** isSongsheetActive() ****************
 * Returns non-zero if a song is queued for play (ie,
 * we're in song mode).
 */

void * isSongsheetActive(void)
{
	return CurrentSongSheet;
}





/****************** songStart() ***************
 * Called by Beat Play thread (at start of play)
 * to play the events on the initial downbeat.
 *
 * NOTE: Does nothing if no song queued for play.
 */

uint32_t songStart(void)
{
	MeasureParams.Style = 0;
	MeasureParams.Variation = 0;

	if (CurrentSongSheet)
	{
		// "Play" the events at time 0
#ifndef BB_NO_GUI
		if (GuiMsgFunc == &edit_song_handler)
		{
			SongEventPtr = PrevMeasPtr;
			PlayEvent.Measure = SelectedBox.Measure - 1;
		}
		else
#endif
		{
			SongEventPtr = SongStartPtr;
			PlayEvent.Measure = 0;
		}

		SongFlags &= SONGFLAG_TEMPO_SET;

		return nextSongBeat(0xff);
	}

	// For style mode, queue the style if we haven't yet
	if (!isStyleQueued()) return update_play_style(getCurrentStyle(), BEATTHREADID) | CTLMASK_STYLES;

	// Not in song mode
	return CTLMASK_NONE;
}





/****************** songEnd() ***************
 * Called by Beat Play thread at end of play
 * (ie, when the thread goes back to sleep -- not
 * during playback of the ending variation).
 *
 * NOTE: Caller must call isSongsheetActive().
 */

uint32_t songEnd(void)
{
	register uint32_t		refresh;

	refresh = CTLMASK_NONE;

	if (CurrentSongSheet)
	{
		SongEventPtr = SongEndPtr;

		// If there's a specified style, select it
		if (SelStyle) refresh = song_set_style(SelStyle);

		// Allow the play button to change from "ending..." to "PLAY". We
		// do this by setting the variation to something other than 4
		refresh |= setStyleVariation(VariationNum & ~0x80, BEATTHREADID);

		// Set tempo if specified
		SongFlags &= SONGFLAG_TEMPO_SET;
		if (SongFlags & SONGFLAG_TEMPO_SET)
		{
			set_PPQN(SelTempo ? SelTempo : getStyleDefTempo());
			refresh |= CTLMASK_TEMPO;
		}
	}

	// For normal Style Play mode, select Intro
	else
		refresh = setStyleVariation(3, BEATTHREADID);

	// Beat thread will queue the Style/variation
	return refresh;
}





/***************** skip_event() *****************
 * Skips over the event at specified song position
 * "ptr".
 *
 * RETURN: Ptr to next event.
 *
 * Note: Ptr must be positioned at the start (timing
 * byte) of an event, or measure start.
 *
 * NOTES: If at the measure start, this skips all the
 * measure events in a single call, and returns the
 * start of the first non-measure event (or next measure).
 */

static unsigned char * skip_event(register unsigned char * ptr)
{
	register unsigned char	type, size;

	if (ptr < SongEndPtr)
	{
		// A measure start?
		if ((type = *ptr++) & SONG_MEASURE_START)
		{
			ptr++;

			// Skip over all the measure events
			if (type & SONGMEAS_REPEAT)
				ptr += sizeof(SONG_REPEAT_TABLE);
			if (type & SONGMEAS_LOOP)
				ptr += sizeof(SONG_LOOP_POINT);
			if (type & SONGMEAS_VARIATION)
				ptr++;
			if (type & SONGMEAS_STYLE)
				ptr += sizeof(void *);
			if (type & SONGMEAS_MARK)
				ptr++;
			if (type & SONGMEAS_TIMESIG)
				ptr++;
		}
		else
		{
			size = 0;
			type = *ptr++;
			if (type < SONGEVT_CHORD)
				size = 2;
			else if (type < SONGEVT_MUTE)
				size = 1;
			if (type >= SONGEVT_PATCH)
				size = sizeof(void *);

			ptr += size;
		}
	}

	return ptr;
}

static unsigned char is_pushed(register void * ptr)
{
	register SONG_STACKHEAD *		point;

	point = (SONG_STACKHEAD *)LoopStackPtr;
	while (point < (SONG_STACKHEAD *)LoopStackHead)
	{
		if (point->Loop == (SONG_LOOP_POINT *)ptr) return 1;
		point = (SONG_STACKHEAD *)((char *)point + (point->Type ? sizeof(STACK_LOOP) : sizeof(STACK_REPEAT)));
	}
	return 0;
}

static void push_playLoop(register SONG_LOOP_POINT * ptr, register unsigned short start)
{
	register STACK_LOOP *		point;

	if (!is_pushed(ptr))
	{
		LoopStackPtr -= sizeof(STACK_LOOP);
		point = (STACK_LOOP *)LoopStackPtr;
		point->Head.Type = 1;
		point->Head.Count = 0;
		point->Head.Loop = ptr;
		point->Head.StartOffset = start;
	}
}

static unsigned char * push_playloops(register unsigned char * ptr)
{
	register unsigned char		type;
	unsigned short					start;

	start = (ptr - SongStartPtr);
	type = ptr[0];
	ptr += 2;

	// Push any REPEAT section on the stack first
	if (type & SONGMEAS_REPEAT)
	{
		SONG_REPEAT_TABLE *		table;

		table = (SONG_REPEAT_TABLE *)ptr;
		ptr += sizeof(SONG_REPEAT_TABLE);

		// If there's a LOOP section also, push it on the stack
		// first if the LOOP's exit point > the REPEAT's exit. (ie
		// outer loops get pushed first)
		if ((type & SONGMEAS_LOOP) && ptr[0] > table->Ending1Measure)
		{
			// Clear LOOP, so we don't push it twice below
			type = SONGMEAS_REPEAT;

			// Is it already pushed? If so, just another iteration so don't
			// push it again. Just make sure that the inner REPEAT (starting
			// on the same measure) is pushed
			push_playLoop((SONG_LOOP_POINT *)ptr, start);
			ptr += sizeof(SONG_LOOP_POINT);
		}

		if (!is_pushed(table))
		{
			LoopStackPtr -= sizeof(STACK_REPEAT);
			memset(LoopStackPtr, 0, sizeof(STACK_REPEAT));
			((SONG_STACKHEAD *)LoopStackPtr)->Table = table;
			((SONG_STACKHEAD *)LoopStackPtr)->StartOffset = start;
		}
	}

	// If there's a LOOP section, push it on the stack
	if (type & SONGMEAS_LOOP)
	{
		push_playLoop((SONG_LOOP_POINT *)ptr, start);
		ptr += sizeof(SONG_LOOP_POINT);
	}

	return ptr;
}






#if 0
static void pop_playloops(register unsigned char measureNum)
{
	register unsigned char *		point;

	point = LoopStackPtr;
	while (point < LoopStackHead && measureNum >= ((SONG_STACKHEAD *)point)->Loop->ExitMeasure)
		point += (((SONG_STACKHEAD *)point)->Type ? sizeof(STACK_LOOP) : sizeof(STACK_REPEAT));
	LoopStackPtr = point;
}
#endif




/*************** advance_beat() ****************
 * If song edit screen is displayed, signals it
 * to advance the green Location marker to the
 * current playing measure.
 */

static void advance_beat(void)
{
#ifndef BB_NO_GUI
	if (GuiMsgFunc == &edit_song_handler) setMainSignal(CTLMASK_SONGEVTGRID, AUDIOTHREADID);
#endif
}





/****************** nextSongBeat() ***************
 * Called by Beat Play thread to play the song
 * sheet events at the current time.
 *
 * ppqn =	Clocks since start of measure. 0xff
 * 			signals advance to the next measure.
 *
 * RETURN: Mask of GUICTLs to refresh. CTLMASK_NONE
 * if none.
 *
 * NOTE: Caller must call isSongsheetActive().
 */

uint32_t nextSongBeat(register unsigned char ppqn)
{
	register unsigned char *	ptr;
	register uint32_t				refresh;

	refresh = CTLMASK_NONE;

	// Playing a songsheet?
	if (CurrentSongSheet)
	{
		register unsigned char	type;

		// Resume where we previously left off
		ptr = SongEventPtr;

		// Caller just hit the downbeat of the next measure?
		if (BeatInPlay && ppqn == 0xFF)
		{
			// Skip all remaining (unplayed) evts in the current measure
			while (ptr < SongEndPtr && !(ptr[0] & SONG_MEASURE_START)) ptr = skip_event(ptr);

			// Set time to downbeat of next measure
			ppqn = 0;
			PlayEvent.Measure++;

			MeasureParams.Style = 0;
			MeasureParams.Variation = 0;

			// ======================================
			{
			register SONG_STACKHEAD *	point;

			// Do we need to test another loop for popping?
			point = (SONG_STACKHEAD *)LoopStackPtr;
			while (point < (SONG_STACKHEAD *)LoopStackHead)
			{
				// Simple loop
				if (point->Type)
				{
					register SONG_LOOP_POINT *	table;

					// User wants to terminate loop?
					if (SongFlags & SONGFLAG_BREAK_LOOP)
					{
						SongFlags &= ~SONGFLAG_BREAK_LOOP;
						goto endloop;
					}

					table = point->Loop;

					// If we reached the loop end, inc/check the loop count. If more
					// loops, jump back to loop start. Otherwise proceed to the
					// remainder of the song (or parent loop if we're embedded within another)
					if (PlayEvent.Measure == table->ExitMeasure)
					{
						register unsigned char			cnt;

						if  (!(cnt = table->Count & 0x0f) || ++(point->Count) < cnt) goto startloop;
						goto endloop;
					}
				}
				// A repeat with 2 endings
				else
				{
					register SONG_REPEAT_TABLE *	table;
					register unsigned char			mask;

					table = point->Table;
					mask = 0x01 << point->Count;

					// If we're at the 1st ending, we need to decide whether to
					// proceed into it, or skip to the 2nd ending
					if (PlayEvent.Measure == table->Ending1Measure)
					{
						point->Count++;

						// 2nd ending for this loop #?
						// Note: The 1st loop always does the 1st ending
						if (mask & table->Ending2Mask)
						{
							ptr = SongStartPtr + ((STACK_REPEAT *)point)->Ending2Offset;
							PlayEvent.Measure = table->Ending2Measure;
						}

						// If this iteration bit isn't set in either Ending1Mask or Ending2Mask,
						// then just jump back to loop start to repeat the body
						else if (!(mask & table->Ending1Mask)) goto startloop;

						break;
					}

					// If we're at the 2nd ending, then we just finished the 1st
					// ending. If we're at the exit, then we just finished the
					// 2nd ending. In either case, we need to check if we have any
					// more loops. If so, jump back to start location. If not,
					// jump to exit location
					if (PlayEvent.Measure == table->Ending2Measure)
					{
						// Save ending 2 location
						((STACK_REPEAT *)point)->Ending2Offset = (ptr - SongStartPtr);
						goto startloop2;
					}

					if (PlayEvent.Measure == table->ExitMeasure)
					{
						// Save exit location
						((STACK_REPEAT *)point)->ExitOffset = (ptr - SongStartPtr);

						// Another loop?
startloop2:			if ((0xff << point->Count) & (table->Ending1Mask|table->Ending2Mask))
						{
							// Yes. Back to start
startloop:				ptr = SongStartPtr + point->StartOffset;
							PlayEvent.Measure = ptr[1];
							break;
						}

						{
						register unsigned short		offset;

						// We're done with this loop. Jump to exit, pop/delete this STACK_LOOP,
						// and check the next (parent) STACK_LOOP/REPEAT
						if (!(offset = ((STACK_REPEAT *)point)->ExitOffset)) offset = ((STACK_REPEAT *)point)->Ending2Offset;
						ptr = SongStartPtr + offset;
						PlayEvent.Measure = table->ExitMeasure;

endloop:				point = (SONG_STACKHEAD *)((char *)point + (point->Type ? sizeof(STACK_LOOP) : sizeof(STACK_REPEAT)));
						continue;
						}
					}
				}

				break;
			}
			LoopStackPtr = (unsigned char *)point;
			}

			// If we're at the coda, queue end variation if not already playing. Also, if user wants to stop, jump to Coda
			if (((PlayFlags & PLAYFLAG_STOP) && PlayEvent.Measure < Times.CodaMeasureNum) || PlayEvent.Measure == Times.CodaMeasureNum)
			{
				refresh = queueEndVariation(Times.EndVariation & 0x07);
				PlayEvent.Measure = Times.CodaMeasureNum;
				ptr = SongEventPtr = SongCodaPtr;

				clear_playloops();
			}

			// Tell GUI thread to position the Location marker on the currently playing measure
			advance_beat();

			// ======================================
			if (ptr < SongEndPtr)
			{
				// See if it matches the current measure #
				if (ptr[1] > PlayEvent.Measure)
				{
					refresh |= queueNextDrumMeas(&MeasureParams);
					goto done;
				}

				type = ptr[0];

				// If the start of a repeat and/or loop section, push a STACK_LOOP/STACK_REPEAT
				ptr = push_playloops(ptr);

				// Process the remaining measure evts
				if (type & SONGMEAS_VARIATION)
				{
					register unsigned char	varnum;

					varnum = *ptr++;
					if (varnum != getCurrVariationNum(VARIATION_INPLAY)) MeasureParams.Variation = varnum | 0x80;
				}
				if (type & SONGMEAS_STYLE)
				{
					MeasureParams.Style = *((void **)ptr);
					ptr += sizeof(void *);
				}
				if ((type & (SONGMEAS_FILL|SONGMEAS_VARIATION|SONGMEAS_STYLE)) == SONGMEAS_FILL)
					MeasureParams.Variation = 0xFF;
				if (type & SONGMEAS_MARK) ptr++;
				if (type & SONGMEAS_TIMESIG) ptr++;
			}

			// Advance drums to next measure
			refresh |= queueNextDrumMeas(&MeasureParams);
		}

		// Time for next event?
		while (ptr < SongEndPtr && !(ptr[0] & SONG_MEASURE_START) && ptr[0] <= ppqn)
		{
			register unsigned char	type;

			ptr++;
			type = *ptr++;
			if (type < SONGEVT_CHORD)
			{
				// A category and action byte, plus a possible value byte
				refresh |= doSongCmd(ptr - 1);
				ptr += 2;
			}
			else if (type < SONGEVT_VOL)
			{
				register unsigned char	data;

				data = *ptr++;

				if (type == SONGEVT_TEMPO)
				{
					if (data <= 20)
					{
						if (!data)
						{
							data = getStyleDefTempo();
							goto tmpo;
						}

						if (BeatInPlay) set_ritard_or_accel(data < 10 ? PLAYFLAG_RITARD : PLAYFLAG_ACCEL, 12 * (data < 10 ? data : data - 9));
					}
					else
					{
tmpo:					if (data != set_bpm(0))
						{
							if (lockTempo(BEATTHREADID))
							{
								set_bpm(data);
								refresh |= CTLMASK_TEMPO;
							}
							unlockTempo(BEATTHREADID);
						}
					}
				}
				else
				{
					// SONGEVT_CHORD
					if (!data)
					{
						if (BeatInPlay) BeatInPlay |= (INPLAY_TURNING_OFF|INPLAY_USERMUTEBASS|INPLAY_USERMUTEGTR);
					}
					else
						songChordChange(data, (unsigned char)(type & 0x03));
				}
			}
			else
			{
				register unsigned char	musicianNum;

				musicianNum = type & 0x1F;	// musician #, or mask for mute

				if (type < SONGEVT_MUTE)
				{
					type = *ptr++;
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
					refresh |= setInstrumentVol(&RobotInfo[musicianNum], type, BEATTHREADID);
#else
					refresh |= setInstrumentVol(&RobotInfo[musicianNum], type);
#endif
				}
				else if (type < SONGEVT_PATCH)
				{
					if (musicianNum & 0x10) musicianNum = (musicianNum & 0x0f) | ACCOMP_ON;
					refresh |= mute_robots(musicianNum, BEATTHREADID);
				}
				else
				{
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
					refresh |= setInstrumentByPtr(*((void **)ptr), musicianNum, BEATTHREADID);
#else
					refresh |= setInstrumentByPtr(*((void **)ptr), musicianNum);
#endif
					ptr += sizeof(void *);
				}
			}
		}

done:	if (BeatInPlay)
		{
			// If the final measure, tell beat thread to stop play
			if (PlayEvent.Measure >= Times.EndMeasure && PlayEvent.Ppqn >= Times.EndPpqn)
			{
				PlayFlags |= PLAYFLAG_FINAL_PTN;
				ptr = SongEndPtr;
			}
		}

		// Update global for next call
		SongEventPtr = ptr;
	}

	// =================================
	// Playing a normal style
	// =================================
	else if (ppqn == 0xff)
		refresh = queueNextDrumMeas(0);

	return refresh;
}




#ifndef BB_NO_GUI

/**************** startSongPlay() *****************
 * Starts/stops song playback. Called when the song
 * edit screen's Play button clicked.
 */

static uint32_t startSongPlay(register GUICTL * ctl)
{
	register uint32_t		mask;

	mask = 0;
	if (!BeatInPlay)
	{
		if (!ctl || ctl != &SongEdPlayFromCtl.Ctl)
		{
			if (SelectedBox.Measure != 1) updateSongGrid2();
			resetGridPosition();
		}
		SelectedBox.Ppqn = SetFlags = 0;
		mask = songInit();
	}

	play_beat(1, GUITHREADID);
	return mask;
}

#endif // NO_GUI




static void clear_playloops(void)
{
	LoopStackHead = LoopStackPtr = TempBuffer + TempBufferSize - (sizeof(STACK_REPEAT) * 10);
}




char doesSongsheetWantDefault(register uint32_t mask)
{
	if (CurrentSongSheet)
	{
		switch (mask)
		{
			case CTLMASK_GTRLIST:
			{
				if (SongInstrumentFlags & MUSICIAN_GTR) goto no;
				break;
			}

			case (CTLMASK_BASSLIST):
			{
				if (SongInstrumentFlags & MUSICIAN_BASS) goto no;
				break;
			}

			case (CTLMASK_DRUMLIST):
			{
				if (SongInstrumentFlags & MUSICIAN_DRUMS)
no:				return 0;
//				break;
			}
		}
	}

	// Yes
	return 1;
}





/*************** songInit() ****************
 * Finds the initial variation for the song,
 * sets SongStartPtr to the current song's
 * start, and SongEndPtr to the end of song
 * data. Sets SongCodaPtr to the ending seq.
 *
 * Caller must check CurrentSongSheet != 0.
 */

static uint32_t songInit(void)
{
	register unsigned char *	ptr;
	register unsigned char		found;
	uint32_t							refresh;

	clear_playloops();

	// Get song data start/end. Don't set SongStartPtr/SongEndPtr if editing a song because
	// the data is temporarily in TempBuffer, and not embedded in any SONGSHEET yet
#ifndef BB_NO_GUI
	if (GuiMsgFunc == &edit_song_handler)
		PrevMeasPtr = 0;
	else
#endif
	{
		SongStartPtr = &CurrentSongSheet->Data[0];
		SongEndPtr = SongStartPtr + CurrentSongSheet->Size;
		memcpy(&Times, &CurrentSongSheet->Time.EndMeasure, sizeof(SONGTIMES));
	}

	// Assume verse
	VariationNum = 0x80;

	// Assume song uses any style
	SelStyle = 0;

	refresh = SongInstrumentFlags = SongFlags = SelTempo = found = 0;
	SongCodaPtr = 0;
#ifndef BB_NO_GUI
	SelChordbutton = 0;
#endif

	// Keep searching until the end of data, or until we resolve which
	// Variation/style/tempo to start, and where to jump for ending play
	ptr = SongStartPtr;
	while (ptr < SongEndPtr && (!SongCodaPtr || found != 0x0F))
	{
		register unsigned char	type;

		type = ptr[0];
//		if (type & SONG_MEASURE_START)
		{
			if (!SongCodaPtr && Times.CodaMeasureNum <= ptr[1]) SongCodaPtr = ptr;

#ifndef BB_NO_GUI
			if (GuiMsgFunc == &edit_song_handler)
			{
				if (ptr[1] > SelectedBox.Measure)
					found = 0x0F;
				else
					PrevMeasPtr = ptr;
			}
#endif
			ptr += 2;

			// Process the measure evts
			if (type & SONGMEAS_REPEAT)
				ptr += sizeof(SONG_REPEAT_TABLE);
			if (type & SONGMEAS_LOOP)
				ptr += sizeof(SONG_LOOP_POINT);
			if (type & SONGMEAS_VARIATION)
			{
				// If this is the first variation (before any chord event), then save it
				if (!(found & 0x01))
				{
					VariationNum = ptr[0];
#ifndef BB_NO_GUI
					if (GuiMsgFunc != &edit_song_handler)
#endif
						found |= 0x01;
				}
				ptr++;
			}
			if (type & SONGMEAS_STYLE)
			{
				if (!(found & 0x02))
				{
					SelStyle = *((void **)ptr);
#ifndef BB_NO_GUI
					if (GuiMsgFunc != &edit_song_handler)
#endif
						found |= 0x02;
				}
				ptr += sizeof(void *);
			}
#ifndef BB_NO_GUI
			if ((type & SONGMEAS_MARK) && SetFlags)
			{
				LabelMask |= (0x00000001 << *ptr++);
			}
#endif
			if (type & SONGMEAS_TIMESIG) ptr++;
		}

#ifndef BB_NO_GUI
		if (GuiMsgFunc == &edit_song_handler && found != 0x0F)
		{
			SongEventPtr = ptr;
			refresh |= nextSongBeat(0xff);
			ptr = SongEventPtr;
		}

		else
#endif
		while (ptr < SongEndPtr && !(ptr[0] & SONG_MEASURE_START))
		{
			ptr++;
			type = *ptr++;
			if (type < SONGEVT_CHORD)
				ptr += 2;
			else if (type < SONGEVT_MUTE)
			{
				// Stop searching for variation/tempo/style when we get to the first chord.
				// For song editing, we instead stop at the location marker
				if (type < SONGEVT_TEMPO)
				{
					found = 0x0F;
#ifndef BB_NO_GUI
					if (SetFlags) save_chord(ptr[0], type & 0x03);
#endif
				}
				if (type == SONGEVT_TEMPO && !(found & 0x04) && ptr[0] >= 20)
				{
					SongFlags |= SONGFLAG_TEMPO_SET;
					SelTempo = ptr[0];
					found |= 0x04;
				}
				ptr++;
			}
			else if (type >= SONGEVT_PATCH)
			{
				register unsigned char musicianNum;

				if (!(found & 0x07))
				{
					musicianNum = type & 0x1F;
					SongInstrumentFlags |= (0x01 << musicianNum);
				}
				ptr += sizeof(void *);
			}
		}
	}

	// Make sure we have an ending jump
	if (!SongCodaPtr) SongCodaPtr = ptr;
#ifndef BB_NO_GUI
	if (!PrevMeasPtr) PrevMeasPtr = ptr;

	SelChordbutton = 0;
#endif
	return (refresh | songEnd());
}












// =============================================
// Load/save a Song Sheet from disk
// =============================================


#define NUM_OF_SONG_GLOBALS	4

static const uint32_t		SongGlobalIds[] = {0x7613597B,	// ENDMEAS
0xC336369B,	// ENDPPQN
0x03BC3D5C,	// CODA
0x33877145 // ENDVARIATION
};

#define NUM_OF_SONG_MEAS_EVTS 7

static const uint32_t		MeasTypeIds[] = {0x895B8A02,	// REPEAT
0x9784214E,	// LOOP
0x83BF1C5C,	// VARIATION
0x244E4D3D,	// STYLE
0xA9DC3AC0,	// FILL
0x7861CBEE,	// MARK
0x3FD13C3A	// TIMESIG
};

#define NUM_OF_SONG_EVTS 6

static const uint32_t		EventIds[] = {0xB97F5DE5, // CHORD
0x654A4C60,	// TEMPO
0x2109F940, // VOL
0x289EA317, // MUTE
0x487EE589, // PATCH
0xE9EBCAEA // CMD
};

static SONGSHEET * alloc_songsheet(unsigned char *, register uint32_t);

static unsigned char match_id(register const uint32_t * hashArray, unsigned char * ptr, register unsigned char cnt)
{
	register uint32_t		hash;

	if ((hash = getLong(ptr)))
	{
		ptr = (unsigned char *)hashArray;
		do
		{
			if (hashArray[0] == hash) return (hashArray - (uint32_t *)ptr);
			hashArray++;
		} while (--cnt);

		return 255;
	}
	return 254;
}

/****************** loadSongSheet() ***************
 * A secondary thread that loads the specified song sheet.
 *
 * fn =			File's nul-terminated full pathname.
 * "NamePtr" =	Ptr to the filename.
 *
 * If an error, copies a msg to TempBuffer[].
 */

void loadSongSheet(const char * fn)
{
	register uint32_t					len;
	register unsigned char *		to;

	if ((len = load_text_file(fn, 3|FILEFLAG_NO_NUL)))
	{
		register unsigned char *		ptr;

		// Check for min size
		if (len < 6*3)
corrupt:	format_text_err("songsheet is invalid", 0xFFFFFFFF, 0);
		else
		{
			unsigned char *					end;
			register unsigned char			i;

			ptr = to = TempBuffer;
			end = ptr + len;

			memset(&Times, 0, sizeof(Times));
			Times.EndVariation = 4;

			// Load global vals
			for (;;)
			{
				register unsigned char		val;

				if (ptr >= end) goto corrupt;
				i = match_id(&SongGlobalIds[0], ptr, NUM_OF_SONG_GLOBALS);
				ptr += sizeof(uint32_t);
				if (i >= NUM_OF_SONG_GLOBALS)
				{
					if (i == 255)
					{
badid:				len = getLong(ptr - 4);
						sprintf((char *)TempBuffer, "Unknown id %08x in %s song.", len, NamePtr);
						goto err;
					}
					break;
				}

				if (*ptr++ != 1) goto corrupt;
				val = *ptr++;
				switch (i)
				{
					case 0:
					{
						if ((Times.EndMeasure = val) < 2) goto corrupt;
						break;
					}

					case 1:
					{
						Times.EndPpqn = val;
						break;
					}

					case 2:
					{
						if (!(Times.CodaMeasureNum = val)) goto corrupt;
					}

					case 3:
					{
						Times.EndVariation = val;
						break;
					}
				}
			}

			{
			unsigned char		measureNum;

			measureNum = 0;
			while (ptr < end)
			{
				unsigned char *				typePtr;

				// Check that measure # is > the previous measure #
				if (ptr[0] <= measureNum)
				{
					format_text_err("bad songsheet measure", 0xFFFFFFFF, 0);
					goto out;
				}

				typePtr = to;
				*to++ = SONG_MEASURE_START;
				*to++ = measureNum = *ptr++;

				for (;;)
				{
					if (ptr >= end) goto corrupt;
					i = match_id(&MeasTypeIds[0], ptr, NUM_OF_SONG_MEAS_EVTS);
					ptr += sizeof(uint32_t);
					if (i >= NUM_OF_SONG_MEAS_EVTS)
					{
						if (i == 254) break;
						goto badid;
					}

					len = *ptr++;
					if (ptr + len > end)
					{
truncated:			format_text_err("songsheet is truncated", 0xFFFFFFFF, 0);
						goto out;
					}
//printf("%lu id=%u\n", ptr - TempBuffer, i);

					switch (i)
					{
						case 0:
						{
							typePtr[0] |= SONGMEAS_REPEAT;
							if (len < sizeof(SONG_REPEAT_TABLE)) goto corrupt;
							memcpy(to, ptr, sizeof(SONG_REPEAT_TABLE));
							if (to[0] > Times.EndMeasure || to[1] > Times.EndMeasure || to[2] > Times.EndMeasure) goto corrupt;
							to += sizeof(SONG_REPEAT_TABLE);
							break;
						}

						case 1:
						{
							typePtr[0] |= SONGMEAS_LOOP;
							if (len < sizeof(SONG_LOOP_POINT)) goto corrupt;
							memcpy(to, ptr, sizeof(SONG_LOOP_POINT));
							if (to[0] > Times.EndMeasure) goto corrupt;
							to += sizeof(SONG_LOOP_POINT);
							break;
						}

						case 2:
						{
							typePtr[0] |= SONGMEAS_VARIATION;
							goto load1;
						}

						case 3:
						{
							char		buffer[120];

							typePtr[0] |= SONGMEAS_STYLE;
							if (*(ptr + len - 1)) goto corrupt;
							if  (!(*((void **)to) = song_get_style((char *)ptr)))
							{
								char *				name;
								char *				name2;

								name2 = (char *)ptr;
								name = &buffer[0];
								while ((*name++ = *name2++));
								name[-1] = '/';
								while ((*name++ = *name2++));
								sprintf((char *)TempBuffer, "Can't find %s for %s songsheet", &buffer[0], NamePtr);
err:							setErrorStr((char *)TempBuffer);
								goto out;
							}

							to += sizeof(void *);
							break;
						}

						case 4:
							typePtr[0] |= SONGMEAS_FILL;
							break;

						case 5:
						{
							typePtr[0] |= SONGMEAS_MARK;
							goto load1;
						}

						case 6:
						{
							typePtr[0] |= SONGMEAS_TIMESIG;
load1:					if (!len) goto corrupt;
							*to++ = ptr[0];
						}
					}

					ptr += len;
				}

				for (;;)
				{
					if (ptr >= end) goto corrupt;
					i = match_id(&EventIds[0], ptr, NUM_OF_SONG_EVTS);
					ptr += sizeof(uint32_t);
					if (i >= NUM_OF_SONG_EVTS)
					{
						if (i == 254) break;
						goto badid;
					}

					// Timing
					*to++ = *ptr++;

					len = *ptr++;
					if (ptr + len > end) goto truncated;

					// Type
					*to++ = TypeBytes[i];

					switch (i)
					{
						case SEL_TYPE_CHORD:
						{
							to--;
copyevt2:				i = 2;
copyevt:					if (i > len) goto corrupt;
							memcpy(to, ptr, i); // actual Type, with 9th/7th flags + Chord byte
							to += i;
skip:						ptr += len;
							break;
						}

						case SEL_TYPE_TEMPO:
						{
							i = 1;
							goto copyevt;
						}

						case SEL_TYPE_CMD:
						{
							// Action byte, plus value byte. Category MAPID is the event type
							len--;
							if ((i = mapidToIndex(*ptr++)) != 0xff)
							{
								to[-1] = i;
								goto copyevt2;
							}

							to--;
							goto skip;
						}

						default:
						{
							register unsigned char	musicianNum;

							musicianNum = *ptr++;	// musician #
							if (musicianNum > 5) goto corrupt;
							to[-1] |= musicianNum;

							if (i == SEL_TYPE_VOL)
								*to++ = *ptr++;
							else if (i >= SEL_TYPE_PATCH)
							{
								register unsigned char *	name;

								name = end;
								while ((*name++ = *ptr++) && ptr < end);
								if (ptr[-1]) goto corrupt;

								if (!(*((const void **)(to)) = findInstrumentByStr((char *)end, musicianNum)))
								{
									sprintf((char *)TempBuffer, "Can't find %s instrument for %s songsheet", (char *)end, NamePtr);
									goto err;
								}

								to += sizeof(void *);
							}
						}
					}
				}

				if (!Times.EndMeasure)
				{
					if (measureNum < 1) measureNum = 1;
					Times.EndMeasure = measureNum + 1;
				}

				if (!Times.CodaMeasureNum)
					Times.CodaMeasureNum = Times.EndMeasure;
			}
		}
		}

		CurrentSongSheet = 0;
		if (!alloc_songsheet(TempBuffer, (to - TempBuffer))) setMemErrorStr();
	}
out:
	return;
}

static void remove_song(void)
{
	register SONGSHEET *	prev;
	register SONGSHEET *	ptr;

	prev = (SONGSHEET *)&SongSheetList;
	while ((ptr = prev->Next))
	{
		if (!strcasecmp(NamePtr, (char *)&ptr->Data[ptr->Size]))
		{
			prev->Next = ptr->Next;
			free(ptr);
			break;
		}

		prev = ptr;
	}
}

static SONGSHEET * alloc_songsheet(unsigned char * ptr, register uint32_t len)
{
	register SONGSHEET *		mem;
	register uint32_t			nameLen;

	// Allocate a SONGSHEET to copy the whole (binary) file
	nameLen = strlen(NamePtr);
	if ((mem = (SONGSHEET *)malloc(sizeof(SONGSHEET) + len + nameLen)))
	{
		register SONGSHEET *		prev;

		mem->Size = len;
		memcpy(&mem->Data[0], ptr, len);
		memcpy((char *)&mem->Data[len], NamePtr, nameLen + 1);
		memcpy(&mem->Time.EndMeasure, &Times, sizeof(SONGTIMES));

#ifndef BB_NO_GUI
		// If we edited an existing song, remove it from the list and
		// free it
		if (CurrentSongSheet && CurrentSongSheet->Next != (SONGSHEET *)-1)
		{
			register SONGSHEET *	parent;

			parent = (SONGSHEET *)&SongSheetList;
			while (parent->Next)
			{
				if (parent->Next == CurrentSongSheet)
				{
					parent->Next = CurrentSongSheet->Next;
					break;
				}

				parent = parent->Next;
			}

			// If the user has changed the name of an existing song, then we need
			// to also delete the old file on disk
			if (strcasecmp(NamePtr, (char *)&CurrentSongSheet->Data[CurrentSongSheet->Size]))
			{
				sprintf((char *)TempBuffer, "Do you want to delete the original song \"%s\"?", (char *)&CurrentSongSheet->Data[CurrentSongSheet->Size]);
				yesno_msg();
				GuiApp->SelectedSubCtl = GUIBTN_NO;
				do_msgbox_loop();
				if (GuiLoop == GUIBTN_YES)
				{
					nameLen = get_songs_datapath((char *)TempBuffer);
					strcpy((char *)&TempBuffer[nameLen], (char *)&CurrentSongSheet->Data[CurrentSongSheet->Size]);
					unlink((char *)TempBuffer);
				}
			}
			free(CurrentSongSheet);
		}

		// Make sure there isn't another song with the same name. If so,
		// overwrite it (delete it)
#endif
		remove_song();
		ptr = (unsigned char *)mem;

		// Link into list, alphabetically
		prev = (SONGSHEET *)&SongSheetList;
		while ((mem = prev->Next))
		{
			if (strcasecmp((char *)&mem->Data[mem->Size], NamePtr) >= 0) break;
			prev = mem;
		}

		mem = (SONGSHEET *)ptr;
		mem->Next = prev->Next;
		prev->Next = mem;
	}

	return mem;
}

#ifndef BB_NO_GUI
static unsigned char saveSongSheet(void)
{
	register unsigned char *		to;
	register unsigned char *		ptr;

	to = TempBuffer;

	{
	register const uint32_t *	ids;
	register unsigned char		i;

	ptr = &CurrentSongSheet->Time.EndMeasure;
	ids = &SongGlobalIds[0];
	i = NUM_OF_SONG_GLOBALS;
	do
	{
		storeLong(*ids++, to);
		to += sizeof(uint32_t);
		*to++ = 1;
		*to++ = *ptr++;
	} while (--i);
	storeLong(0, to);
	to += sizeof(uint32_t);
	}

	ptr = &CurrentSongSheet->Data[0];
	SongEndPtr = ptr + CurrentSongSheet->Size;
	while (ptr < SongEndPtr)
	{
		register unsigned char	mask, type;

		type = *ptr++ & ~SONG_MEASURE_START;

		// Measure #
		*to++ = *ptr++;

		mask = 0;
		while (type)
		{
			register unsigned char		i;

			if (type & (0x01 << mask))
			{
				storeLong(MeasTypeIds[mask], to);
				to += sizeof(uint32_t);

				switch (0x01 << mask)
				{
					case SONGMEAS_REPEAT:
					{
						i = sizeof(SONG_REPEAT_TABLE);
copy:					*to++ = i;
						do
						{
							*to++ = *ptr++;
						} while (--i);
						break;
					}

					case SONGMEAS_LOOP:
					{
						i = sizeof(SONG_LOOP_POINT);
						goto copy;
					}

					case SONGMEAS_STYLE:
					{
						register unsigned char *	temp;

						temp = to;
						to = (unsigned char *)copyStyleName((char *)to + 1, *((void **)ptr));
						temp[0] = (unsigned char)(to - temp) - 1;
						ptr += sizeof(void *);
						break;
					}

					case SONGMEAS_FILL:
						*to++ = 0;
						break;

					default:
					{
						i = 1;
						goto copy;
					}
				}

				type &= ~(0x01 << mask);
			}

			mask++;
		}
		storeLong(0, to);
		to += sizeof(uint32_t);

		while (ptr < SongEndPtr && !(ptr[0] & SONG_MEASURE_START))
		{
			// Timing is after the uint32_t id
			to[4] = *ptr++;
			type = *ptr++;

			if (type < SONGEVT_CHORD)
			{
				storeLong(EventIds[SEL_TYPE_CMD], to);
				to += sizeof(uint32_t) + 1;
				*to++ = 3;
				*to++ = indexToMapId(type);
				memcpy(to, ptr, 2);
				if (ptr[0] < 0x40 && (ptr[0] & 0x03) != 3) to[1] = 0;
				to += 2;
				ptr += 2;
			}
			else if (type < SONGEVT_TEMPO)
			{
				storeLong(EventIds[SEL_TYPE_CHORD], to);
				to += sizeof(uint32_t) + 1;
				*to++ = 2;
				*to++ = type;
				*to++ = *ptr++;
			}
			else if (type == SONGEVT_TEMPO)
			{
				storeLong(EventIds[SEL_TYPE_TEMPO], to);
				to += sizeof(uint32_t) + 1;
				*to++ = 1;
				*to++ = *ptr++;
			}
			else
			{
				{
				register unsigned char	musicianNum;

				musicianNum = type & 0x1F;	// musician #
				type = (type >> 6) - 1;
				storeLong(EventIds[SEL_TYPE_VOL + type], to);
				to += sizeof(uint32_t) + 1;
				*to++ = 1;
				*to++ = musicianNum;
				}

				switch (type)
				{
					case 0:
					{
						to[-2] = 2;
						*to++ = *ptr++;
						break;
					}

					case 2:
					{
						register void *			instrument;
						register const char *	name;

						instrument = *((void **)ptr);
						name = getInstrumentName(instrument);
						ptr += sizeof(void *);
						instrument = to - 2;
						while ((*to++ = *name++));
						*((unsigned char *)instrument) = (unsigned char)(to - (unsigned char *)instrument) - 2;
					}
				}
			}
		}
		storeLong(0, to);
		to += sizeof(uint32_t);
	}

	{
	register int				fh;
	register uint32_t			size, len;

	// Create the file
	size = get_songs_datapath(&GuiApp->String[0]);
	strcpy(&GuiApp->String[size], (char *)&CurrentSongSheet->Data[CurrentSongSheet->Size]);
	if ((fh = open(&GuiApp->String[0], O_RDWR|O_CREAT|O_TRUNC, S_IRUSR|S_IWUSR)) == -1)
	{
		size = errno;
err:	unlink(&GuiApp->String[0]);
		format_file_err(&GuiApp->String[0], size, 2);
		show_msgbox((char *)TempBuffer);
		return 1;
	}

	len = (to - TempBuffer);

	size = write(fh, TempBuffer, len);
	close(fh);
	if (size != len) goto err;
	}

	return 0;
}

/******************* trim_spaces() *******************
 * Trims leading/trailing spaces from the nul-term
 * buffer, in-place.
 */

static void trim_spaces(register char * from)
{
	register char	*to;
	register char	*prev;

	prev = to = from;
	while (*from == ' ') ++from;
	while ((*to = *from++))
	{
		if (*to != ' ') prev = to;
		++to;
	}

	prev[1] = 0;
}

static void songsave_handler(void)
{
	if (GuiMsgIsPreset(GuiApp->Command))
	{
		if (GuiApp->SelectedSubCtl == GUIBTN_OK)
		{
			register SONGSHEET *	ptr;

good:		trim_spaces((char *)NamePtr);
			if (!NamePtr[0]) goto out;
			if (!(ptr = alloc_songsheet(SongStartPtr, SongEndPtr - SongStartPtr))) goto out;
			CurrentSongSheet = ptr;
			saveSongSheet();
		}
		else
			CurrentSongSheet = 0;

#ifndef NO_MIDI_IN_SUPPORT
		setMidiInSiphon(&edSongFilter, 0);
#endif
		enterSetupScreen();
	}
	else if (GuiMsgActionIs(GuiApp->Command, GUIMSG_ACTION_RETURN) && GuiApp->SelectedCtl == &SongSaveCtl.Ctl) goto good;
out:
	return;
}


// Get song name from user and save song file to disk
static void doSaveSongDlg(void)
{
	abrupt_stop_play(GUITHREADID);

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpointer-sign"
	NamePtr = SongSaveCtl.Buffer = TempBuffer + TempBufferSize - 56;
#pragma GCC diagnostic pop
	if ((unsigned char *)CurrentSongSheet == TempBuffer) SongSaveCtl.Buffer[0] = 0;
	else strcpy((char *)NamePtr, (char *)&CurrentSongSheet->Data[CurrentSongSheet->Size]);
	SongSaveCtl.CursorPos = 0;

	{
	register GUIBANNER *	hdr;

	hdr = (GUIBANNER *)&GuiApp->WinInfo.Banner;
	hdr->Text = "Type the song name to save, or click cancel to discard.";
	hdr->Color = GUICOLOR_DARKGREEN;
	hdr->Options = GUIDRAW_Y_CENTER;
	}

	{
	register GUIAPPHANDLE	app;

	app = GuiApp;
	app->SelectedCtl = app->WinInfo.ControlsList = &SongSaveCtl.Ctl;
	app->SelectedSubCtl = 0;
	app->WinInfo.Panel.List = 0;
	app->WinInfo.Options = GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;
	app->WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW|GUIBTN_CANCEL_SHOW;
	app->Window = MainWin;
	GuiWinSetValue(app, GUI_WIN_SET_CONTROLS|GUI_WIN_SET_FOCUS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_PANEL_ITEMS|GUI_WIN_SET_BANNER_TEXT|GUI_WIN_SET_BANNER_COLOR|GUI_WIN_SET_BANNER_OPTIONS);
	}

	GuiMsgFunc = &songsave_handler;
	set_play_btn(0);

//	clearMainWindow();
}

#endif // BB_NO_GUI

/***************** freeSongSheets() ******************
 * Frees all SONGSHEETs.
 */

void freeSongSheets(void)
{
	register SONGSHEET *	songPtr;

	while ((songPtr = SongSheetList))
	{
		SongSheetList = songPtr->Next;
		free(songPtr);
	}
}


#ifndef BB_NO_GUI
static GUI_DEF_LIST(SongsheetListCtl, draw_songsheets) GUICFLAG_OK_BTN_CLICK, GUI_NO_NEXT_CTL()
#endif

/***************** finishSongSheetLoad() ******************
 */

void finishSongSheetLoad(void)
{
	register SONGSHEET *		sheet;

#ifndef BB_NO_GUI
	// Initially no Item selected
	GuiApp->Window = MainWin;
	GuiApp->SelectedCtl = &SongsheetListCtl.Ctl;
	GuiListInit(GuiApp, 0);

	sheet = SongSheetList;
	while (sheet)
	{
		GuiListInit(GuiApp, getSongSheetName(sheet));
		sheet = sheet->Next;
	}
	SongNumOfItems = SongsheetListCtl.List.NumOfItems;

	redraw_panel_ctls(CTLMASK_SONGSHEETLIST);
#else
	register uint16_t			count;

	sheet = SongSheetList;
	count = 0;
	while (sheet)
	{
		count++;
		sheet = sheet->Next;
	}
	SongNumOfItems = count;
#endif
}






// ============================================
// Songsheet selection
// ============================================

static uint32_t set_autostart(void)
{
	// If autostart = AUTO, then temporarily turn autostart on
	if (AppFlags3 & APPFLAG3_AUTOSTARTARM)
	{
		TempFlags |= TEMPFLAG_AUTOSTART;
		return CTLMASK_AUTOSTART;
	}

	return CTLMASK_NONE;
}

#ifndef BB_NO_GUI
static void song_sel_handler(void)
{
	register uint32_t	mask;

	if (GuiMsgIsPreset(GuiApp->Command))
	{
		if (GuiApp->SelectedSubCtl == GUIBTN_OK)
		{
			mask = SongsheetListCtl.List.CurrItemNum;
done:		if (ReturnFunc == &song_edit)
			{
				register SONGSHEET *		sheet;

				sheet = SongSheetList;
				while (mask-- && sheet) sheet = sheet->Next;
				mask = 0;
				if ((CurrentSongSheet = sheet))
				{
					SetFlags = 0;
					mask = songInit();
				}
			}
			else
				mask = selectSongSheet(mask + 1, GUITHREADID);
			set_update_mask(mask);
		}
		ReturnFunc();
	}
	else if (GuiMsgActionIs(GuiApp->Command, GUIMSG_ACTION_LIST_DONE))
	{
		mask = GuiApp->ListValue;
		goto done;
	}
}

static void initCtlSongList(register GUICTL_LIST * ctl, register uint16_t sheetnum)
{
	SongsheetListCtl.List.TempItemNum = (uint16_t)-1;
	ctl->List.CurrItemNum = sheetnum;
	ctl->List.NumOfItems = SongNumOfItems = SongsheetListCtl.List.NumOfItems;
	ctl->List.ColumnWidth = SongsheetListCtl.List.ColumnWidth;
}

// Caller must set ReturnFunc

static void showSongList(void)
{
	GuiMsgFunc = &song_sel_handler;

	initCtlSongList(&SongsheetListCtl, 0);

	{
	register GUIAPPHANDLE	app;

	app = GuiApp;
	app->SelectedCtl = app->WinInfo.ControlsList = &SongsheetListCtl.Ctl;
	app->SelectedSubCtl = 0;
	app->WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW|GUIBTN_CANCEL_SHOW;
	app->WinInfo.Panel.List = 0;
	app->WinInfo.Options = GUIWIN_OPT_LIST_KEY_FOCUS|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|
			GUIWIN_OPT_ESC_KEY_CANCEL;
//	app->Window = MainWin;
	GuiWinSetValue(app, GUI_WIN_SET_CONTROLS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_PANEL_ITEMS|GUI_WIN_SET_FOCUS);
	}

//	clearMainWindow();
}

uint32_t getSongSheetItemNum(register GUICTL_LIST * ctl)
{
	register SONGSHEET *	sheet;
	register uint32_t		sheetnum;

	if (CurrentSongSheet && (sheet = SongSheetList))
	{
		sheetnum = 0;
		do
		{
			if (CurrentSongSheet == sheet) goto set;
			sheetnum++;
		} while ((sheet = sheet->Next));
		CurrentSongSheet = 0;
	}
	sheetnum = (uint32_t)-1;
set:
	initCtlSongList(ctl, sheetnum);
	return sheetnum;
}

#endif // NO_GUI

/******************* selectSongSheet() ********************
 * Selects a SongSheet for play/edit.
 *
 * sheetnum = Index of songsheet where 1 is the first. 0xff
 *				if toggling song mode on/off. 0 turns song mode
 * 			off.
 */

uint32_t selectSongSheet(register unsigned char sheetnum, register unsigned char threadId)
{
	register uint32_t		guimask;

	guimask = CTLMASK_NONE;

	// Can't select during play
	if (!BeatInPlay)
	{
		register SONGSHEET *		sheet;

		if (CurrentSongSheet)
		{
			CurrentSongSheet = 0;
			guimask = CTLMASK_SONGSHEET|CTLMASK_SONGSHEETLIST;

			// If toggled off, don't select below
			if (sheetnum == 0xff) goto out;
		}

		// Selecting a sheet, or toggling on, mutes chords
		guimask |= clearChord(0x200|threadId);

		// If toggling on, present a list of sheets and let user pick
#ifndef BB_NO_GUI
		if (sheetnum == 0xff)
		{
			// Caller must set "ReturnFunc"
			showSongList();
		}
		else
		{
#endif
#ifndef BB_NO_GUI
			register uint16_t	temp;

			temp = sheetnum;
#endif
			sheet = SongSheetList;
			while (--sheetnum && sheet) sheet = sheet->Next;
			if ((CurrentSongSheet = sheet))
			{
#ifndef BB_NO_GUI
				SetFlags = 0;
#endif
				guimask |= (changePadInstrument(((uint32_t)threadId << 24)) | CTLMASK_SONGSHEET | CTLMASK_SONGSHEETLIST |
								set_autostart() | songInit());
#ifndef BB_NO_GUI
				if (threadId == GUITHREADID) SongsheetListCtl.List.CurrItemNum = temp - 1;
#endif
			}
#ifndef BB_NO_GUI
		}
#endif
	}
out:
	return guimask;
}

// Called by MIDI In thread
uint32_t selectNextSongSheet(void)
{
	if (!BeatInPlay && SongSheetList)
	{
		if (!CurrentSongSheet || !(CurrentSongSheet = CurrentSongSheet->Next))
			CurrentSongSheet = SongSheetList;

#ifndef BB_NO_GUI
		SetFlags = 0;
#endif
		return set_autostart() | songInit() | changePadInstrument(((uint32_t)MIDITHREADID << 24)) | CTLMASK_SONGSHEET;
	}

	return CTLMASK_NONE;
}

void * getNextSongSheet(register void * ptr)
{
	if (!ptr) ptr = SongSheetList;
	else ptr = ((SONGSHEET *)ptr)->Next;
	return ptr;
}

#ifndef BB_NO_GUI
const char * getSongSheetName(register void * ptr)
{
	return (const char *)(&((SONGSHEET *)ptr)->Data[((SONGSHEET *)ptr)->Size]);
}
#endif







#ifndef BB_NO_GUI

static void scale_ctls(register GUICTL * ctl)
{
	GUICTL_GROUPBOX	group;

	memset(&group, 0, sizeof(GUICTL_GROUPBOX));
	group.Ctl.Flags = GUI_GROUPBOX_TYPE | GUICFLAG_INVISIBLE;
	group.Child = ctl;

	GuiApp->SelectedCtl = &group.Ctl;
	GuiApp->CreateFlags = 0;
	GuiCtlScale(GuiApp);

	if (SubGrpCtl.Ctl.Width < group.Ctl.Width) SubGrpCtl.Ctl.Width = group.Ctl.Width;
	if (SubGrpCtl.Ctl.Height < group.Ctl.Height) SubGrpCtl.Ctl.Height = group.Ctl.Height;
}

void positionSongGui(void)
{
	PlayerListCtl.Ctl.Label = getMusicianName(0);

	// Scale the song editor ctls that are always visible
	GuiApp->CreateFlags = 0;
	GuiApp->SelectedCtl = MAINSCREENCTLS;
	GuiCtlScale(GuiApp);
//	scale_ctls(CHORDEVENTCTLS);

	// Scale the various subgroups that switch in and out depending upon what type
	// of event is being edited
	scale_ctls(VARIATIONCTLS);
	scale_ctls(MUSICIANCTLS);
	scale_ctls(MUTECTLS);
	scale_ctls(OTHERCTLS);

	GuiApp->SelectedCtl = &SongSaveCtl.Ctl;
	GuiCtlScale(GuiApp);
	GuiApp->SelectedCtl = ASSIGNCHORDBTNCTLS;
	GuiCtlScale(GuiApp);

	SongEdSelTypeCtl.Value = 0;
	ctl_set_songtype(0);
	GuiApp->SelectedCtl = &SongsheetListCtl.Ctl;
	GuiCtlScale(GuiApp);

	// Get grid scaling
	YSpace = GuiGetMetric(GuiApp, GUIMETRIC_YSPACE);
	MaxBoxSize = GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH) * 4;
	MeasureNumWidth = GuiTextWidth(GuiApp, MainWin, &EndStr[0]) + (GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH) >> 2);
	RepeatSignWidth = GuiTextWidth(GuiApp, MainWin, &RepeatCloseSign[0]);
//	GridX2 = MainWinArea.Width;

	initSongVars();
	initSongGridVars();
}









// =======================================================
// Drum Pattern editor
// =======================================================


void doDrumPtnEdit(void)
{

}
#endif // NO_GUI

#endif // NO_SONGSHEET_SUPPORT
