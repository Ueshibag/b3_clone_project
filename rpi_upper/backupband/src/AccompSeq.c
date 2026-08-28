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

#include "Main.h"
#include "Robots.h"
#include "MidiIn.h"
#include "MidiOut.h"
#include "AudioPlay.h"
#include "AccompSeq.h"
#include "Setup.h"
#include "Prefs.h"
#include "FileLoad.h"
#include "SongSheet.h"
#include "StyleData.h"

//#define DISABLE_CHORDS_ON_PANIC


static void strum_chord(register unsigned char, register unsigned char);
static void stopAllVoices(register unsigned char, register unsigned char);
static void update_chord(void);
static uint32_t get_hw_clock(void);
#ifndef NO_MIDICLOCK_IN
static void wait_for_midiclock(void);
#endif


// The Beat Playback thread handle
static pthread_t			PlayThreadHandle = 0;
static pthread_mutex_t	PlayMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t	PlayCondition = PTHREAD_COND_INITIALIZER;

// Used by Midi In and Beat Play threads to arbitrate access to
// variables used to signal the main thread
static volatile int		GuiThreadLock = 0;

// Set to INPLAY_RUNNING during Beat Playback. Also used to alert the playback thread
// to do things
unsigned char				BeatInPlay;

// Flag bits for beat playback thread. See PLAYFLAG_ #define
unsigned char				PlayFlags;

// For timing the playback of events
static uint32_t			MsecsPerTick;	// Milliseconds per seq tick at current tempo
static uint32_t			CurrentClock;
#ifndef NO_MIDICLOCK_IN
static uint32_t			TimeoutClock;
#endif
static unsigned char		Clocks[] = {CLOCK_MONOTONIC, CLOCK_MONOTONIC_RAW, CLOCK_MONOTONIC_COARSE, 0xFE};
static unsigned char		ClockId = CLOCK_MONOTONIC;

static unsigned char		TempoChangeDuration;
static unsigned char		TempoChangeSpeed;
static unsigned char		TempoBPM;
static unsigned char		PrevTempoBPM = 120;

// For transposing by half steps
static char					Transpose = 0;
static char					ConfigTranspose = 0;

// Velocity curves
unsigned char				VelCurve = 0;

static const unsigned char	Comp1VelCurve[127] = {32, 34, 36, 38, 40, 42, 44, 46, 48,
49, 50, 51, 52, 53, 54, 55, 56, 57, 58,
59, 60, 61, 62, 63, 64, 64, 65, 65, 66,
66, 67, 67, 68, 68, 69, 69, 70, 70, 71,
71, 72, 72, 73, 73, 74, 74, 75, 75, 76,
76, 77, 77, 78, 78, 79, 79, 80, 80, 81,
81, 82, 82, 83, 83, 84, 84, 85, 85, 86,
86, 87, 87, 88, 88, 88, 89, 89, 89, 90,
90, 90, 91, 91, 91, 92, 92, 92, 93, 93,
93, 94, 94, 94, 95, 95, 95, 96, 96, 96,
97, 97, 97, 98, 98, 98, 99, 99, 99, 100,
100, 100, 101, 101, 101, 102, 102, 102, 103, 103,
103, 104, 104, 104, 105, 105, 106, 106,
};

const unsigned char	MidiChansDef[5] = {9,1,2,3,0};

unsigned char Sensitivity = 1;
unsigned char ChordTrigger = 0x90;

//====================================
// For left-hand accompaniment

// Points to the current scale for bass runs, and chords
const unsigned char *			Scale;
static const unsigned char *	NextScale;

// Flag to add 6th, 7th, or 9th
#define	NOTEADD_NINTH			1
#define	NOTEADD_SEVENTH		2
#define	NOTEADD_SIXTH			4
static unsigned char	NoteAddMask;
static unsigned char	NextNoteAddMask;

// Root note (MIDI note number) of the currently playing chord. This is
// confined to the low notes of bass range
unsigned char			RootNote;
static unsigned char	NextRootNote;

// Coordinates the timing of a chord change between MIDI In, and Play
// beat, threads
static unsigned char	ChordChangedCnt;
unsigned char			ChordPlayCnt;
unsigned char			ChordBoundary = 24*2;

// Organizes MIDI note #'s (of the currently playing chord) into an array
// from lowest to highest #
static unsigned char	NextChordNotes[12];
static unsigned char	NextNumNotes;

// midi note # currently assigned to ("fret" on) each of the 6 gtr strings
unsigned char			GtrStrings[6];

// Scale arrays
#define ROOT_TO_DIFF(a) (a << 20)
#define DIFF_TO_ROOT(a) ((a >> 20) & 0x0F)
#define MAJOR_SCALE	(0 << 24)
#define MINOR_SCALE	(1 << 24)
#define DOM7_SCALE	(2 << 24)
#define AUG_SCALE		(3 << 24)
#define DIM_SCALE		(4 << 24)
#define SUS_SCALE		(5 << 24)
#define MINOR2_SCALE	(6 << 24)
#define MAJOR2_SCALE	(7 << 24)
#define DIFF_TO_SCALE(a) (((a >> 24) & 0x0F) * 7)
#define TO_FLAGS(a) ((a >> 28) & 0x0F)
#define ADD_7 (NOTEADD_SEVENTH<<28)
#define ADD_9 (NOTEADD_NINTH<<28)

static const unsigned char Scales[] =	{0, 2, 4, 5, 7, 9, 11,	// The intervals of a Major scale
													 0, 2, 3, 5, 7, 8, 10,	// Minor
													 0, 2, 4, 5, 7, 9, 10,	// Dominent 7th
													 0, 2, 4, 6, 6, 9, 11,	// Augmented
													 0, 2, 3, 6, 6, 9, 11,	// Diminished
													 0, 2, 5, 5, 7, 9, 10,	// Suspended 4th
													 0, 1, 5, 7, 9, 10, 12,
													 0, 1, 6, 7, 9, 10, 12};

#ifndef NO_MIDI_IN_SUPPORT

// Our chord dictionary. Comments show an example chord where a C note is
// the lowest note played. To the right of the equal sign are the actual notes played
// by the user from lowest (C) to highest. To the left of the equal sign is the chord
// our dictionary produces. This is hard-wired. If we wanted to let the user change
// chord definition or add new chords, these uint32 "chords" would need to go into
// into a growable non-const array. See analyze_chord() for how this works

static const uint32_t ChordDictionary[] = {
// C Db = C/D
0x00000001 | ROOT_TO_DIFF(0) /* added to low note to calc root note */ | MAJOR2_SCALE,
// C D  = C/Dm
0x00000002 | ROOT_TO_DIFF(0) | MINOR2_SCALE,
// C Eb = Cm
0x00000003 | ROOT_TO_DIFF(0) | MINOR_SCALE,
// C E = C
0x00000004 | ROOT_TO_DIFF(0) | MAJOR_SCALE,
// C F = F
0x00000005 | ROOT_TO_DIFF(5) | MAJOR_SCALE,
// C F# = C aug
0x00000006 | ROOT_TO_DIFF(0) | AUG_SCALE,
// C G = C
0x00000007 | ROOT_TO_DIFF(0) | MAJOR_SCALE,
// C Ab = Ab
0x00000008 | ROOT_TO_DIFF(8) | MAJOR_SCALE,
// C A = Am
0x00000009 | ROOT_TO_DIFF(9) | MINOR_SCALE,
// Bb C = Bb/Cm
0x0000000A | ROOT_TO_DIFF(10) | MINOR2_SCALE,
// B C = B/C#
0x0000000B | ROOT_TO_DIFF(11) | MAJOR2_SCALE,
// C Db F = DbM7
0x00000015 | ROOT_TO_DIFF(1) | MAJOR_SCALE | ADD_7,
// C E F = FM7
0x00000018 | ROOT_TO_DIFF(1) | MAJOR_SCALE | ADD_7,
// C D Eb = Cm9
0x00000023 | ROOT_TO_DIFF(0) | MINOR_SCALE | ADD_7 | ADD_9,
// C D E = CM9
0x00000024 | ROOT_TO_DIFF(0) | MAJOR_SCALE | ADD_7 | ADD_9,
// C D F = Dm7
0x00000025 | ROOT_TO_DIFF(2) | MINOR_SCALE | ADD_7,
// C D F# = D7
0x00000026 | ROOT_TO_DIFF(2) | DOM7_SCALE | ADD_7,
// C D G = Gsus
0x00000027 | ROOT_TO_DIFF(7) | SUS_SCALE,
// C D A = D7
0x00000029 | ROOT_TO_DIFF(2) | DOM7_SCALE | ADD_7,
// C D Bb = BbM9
0x0000002A | ROOT_TO_DIFF(10) | MAJOR_SCALE | ADD_7 | ADD_9,
// C Eb F = F7
0x00000035 | ROOT_TO_DIFF(5) | DOM7_SCALE | ADD_7,
// C Eb F# = C dim
0x00000036 | ROOT_TO_DIFF(0) | DIM_SCALE,
// C Eb G = Cm
0x00000037 | ROOT_TO_DIFF(0) | MINOR_SCALE,
// C Eb Ab = Ab
0x00000038 | ROOT_TO_DIFF(8) | MAJOR_SCALE,
// C Eb A = A dim
0x00000039 | ROOT_TO_DIFF(9) | DIM_SCALE,
// C Eb Bb = Cm7
0x0000003A | ROOT_TO_DIFF(0) | MINOR_SCALE | ADD_7,
// E G# A = AM7
0x00000045 | ROOT_TO_DIFF(5) | MAJOR_SCALE | ADD_7,
// C E G = C
0x00000047 | ROOT_TO_DIFF(0) | MAJOR_SCALE,
// C E A = Am
0x00000049 | ROOT_TO_DIFF(9) | MINOR_SCALE,
// C E Bb = C7
0x0000004A | ROOT_TO_DIFF(0) | DOM7_SCALE | ADD_7,
// C E B = CM7
0x0000004B | ROOT_TO_DIFF(0) | MAJOR_SCALE | ADD_7,
// C F G = Csus
0x00000057 | ROOT_TO_DIFF(0) | SUS_SCALE,
// C F Ab = Fm
0x00000058 | ROOT_TO_DIFF(5) | MINOR_SCALE,
// C F A = F
0x00000059 | ROOT_TO_DIFF(5) | MAJOR_SCALE,
// C F Bb = Fsus
0x0000005A | ROOT_TO_DIFF(5) | SUS_SCALE,
// C Gb Ab = Ab7
0x00000068 | ROOT_TO_DIFF(8) | DOM7_SCALE | ADD_7,
// C F# A = F# dim
0x00000069 | ROOT_TO_DIFF(6) | DIM_SCALE,
// C G Ab = AbM7
0x00000078 | ROOT_TO_DIFF(8) | MAJOR_SCALE | ADD_7,
// C G A = Am
0x00000079 | ROOT_TO_DIFF(9) | MINOR_SCALE | ADD_7,
// C G Bb = C7
0x0000007A | ROOT_TO_DIFF(0) | DOM7_SCALE | ADD_7,
// C G B = CM7
0x0000007B | ROOT_TO_DIFF(0) | MAJOR_SCALE | ADD_7,
// C D E = CM9
0x0000008A | ROOT_TO_DIFF(8) | MAJOR_SCALE | ADD_7 | ADD_9,
// C Db F Ab = DbM7
0x00000158 | ROOT_TO_DIFF(1) | MAJOR_SCALE | ADD_7,
// C Db F Bb = Bbm9
0x0000015A | ROOT_TO_DIFF(10) | MINOR_SCALE | ADD_7 | ADD_9,
// C D Eb G = Cm9
0x00000237 | ROOT_TO_DIFF(0) | ADD_7 | ADD_9,
// C D E G = CM9
0x00000247 | ROOT_TO_DIFF(0) | MAJOR_SCALE | ADD_7 | ADD_9,
// C D F Ab = D dim
0x00000258 | ROOT_TO_DIFF(2) | DIM_SCALE,
// C D F A = Dm7
0x00000259 | ROOT_TO_DIFF(2) | MINOR_SCALE | ADD_7,
// C D F Bb = BbM9
0x0000025A | ROOT_TO_DIFF(10) | MAJOR_SCALE | ADD_7 | ADD_9,
// C D F# A = D7
0x00000269 | ROOT_TO_DIFF(2) | DOM7_SCALE | ADD_7,
// C Eb F Ab = Fm7
0x00000358 | ROOT_TO_DIFF(5) | MINOR_SCALE | ADD_7,
// C Eb F A = F7
0x00000359 | ROOT_TO_DIFF(5) | DOM7_SCALE | ADD_7,
// C Eb Gb Ab = Ab7
0x00000368 | ROOT_TO_DIFF(8) | DOM7_SCALE | ADD_7,
// C Eb F# A = Eb dim
0x00000369 | ROOT_TO_DIFF(3) | DIM_SCALE,
// C Eb G Ab = AbM7
0x00000378 | ROOT_TO_DIFF(8) | MAJOR_SCALE | ADD_7,
// C Eb G Bb = Cm7
0x0000037A | ROOT_TO_DIFF(0) | MINOR_SCALE | ADD_7,
// C E F A = FM7
0x00000459 | ROOT_TO_DIFF(5) | MAJOR_SCALE | ADD_7,
// C E G A = Am7
0x00000479 | ROOT_TO_DIFF(9) | MINOR_SCALE | ADD_7,
// C E G Bb = C7
0x0000047A | ROOT_TO_DIFF(0) | DOM7_SCALE | ADD_7,
// C E G B = CM7
0x0000047B | ROOT_TO_DIFF(0) | MAJOR_SCALE | ADD_7,
// C F G Ab = Fm9
0x00000578 | ROOT_TO_DIFF(5) | MINOR_SCALE | ADD_7 | ADD_9,
// C F G A = FM9
0x00000579 | ROOT_TO_DIFF(5) | MAJOR_SCALE | ADD_7 | ADD_9,
// C D Eb G Bb = Cm9
0x0000237A | ROOT_TO_DIFF(0) | MINOR_SCALE | ADD_7 | ADD_9,
// C D E G B = CM9
0x0000247B | ROOT_TO_DIFF(0) | MAJOR_SCALE | ADD_7 | ADD_9,
// C Eb F G A = F9
0x00003579 | ROOT_TO_DIFF(5) | DOM7_SCALE | ADD_7 | ADD_9,
0xFFFFFFFF}; /* marks the end */

// C D F Ab = F min6
// C D G A = D sus 7
// C Eb G  A = C min

//====================================

#endif

unsigned char			BassNtfTime;





/******************* songChordChange() ******************
 * Called by Beat Play thread when a chord change in a
 * song sheet.
 *
 * chord =	High 5 bits is bass root note where E=1, F=2, etc.
 * 			Low 3 bits = Scale[] index where 0=Maj, 1=Minor, etc.
 * flags =	NOTEADD_SEVENTH or NOTEADD_NINTH
 */

void songChordChange(register unsigned char chord, register unsigned char flags)
{
	NextRootNote = 28 - 1 + (chord >> 4) + Transpose;
	if (NextRootNote < 22) NextRootNote += 12;
	NextScale = &Scales[(chord & 0x07) * 7];
	NextNoteAddMask = flags;
	if (NextRootNote != RootNote || NextScale != Scale || NextNoteAddMask != NoteAddMask) ChordPlayCnt++;
}





/************ getCurrChord() *************
 * Called by main thread to get the root note
 * of the chord currently being played. Note
 * number is 0 to 11 for C to B, or 0xFF if no
 * chord playing.
 *
 * RETURN: Bits 0 to 7 = note #, bits 8 to 15 =
 * Scale (where 0=major,1=minor), bits 16 to 24
 * = flags whether 9th or 7th added to chord.
 */

uint32_t getCurrChord(void)
{
	if (Scale)
		return (((uint32_t)NoteAddMask) << 16) | ((((uint32_t)(Scale - &Scales[0]))/7) << 8) | ((uint32_t)RootNote % 12);
	return 0xFF;
}




/********************* pickChord() ********************
 * Called by MIDI IN or main thread to change chord to
 * specified root/scale.
 *
 * NOTE: Chord doesn't actually change until beat thread
 * processes it.
 */

uint32_t pickChord(register unsigned char rootNote, register unsigned char scale, register unsigned char threadId)
{
	if (lockChord(threadId) == threadId)
	{
		NextNoteAddMask = 0;
		if (scale >= 6)
		{
			scale -= 6;
			NextNoteAddMask = NOTEADD_SEVENTH;
			if (scale > 1)
			{

				NextNoteAddMask = NOTEADD_NINTH;
				scale -= 2;
			}
		}
		NextScale = &Scales[scale * 7];

		if (threadId != 0x01)
		{
			// Note: eventChordTrigger unlocks
			return eventChordTrigger(rootNote, 254, threadId);
		}

		// For editing of a style via an external seq app, we need only update the chord variables -- not the GUI
		NextRootNote = rootNote + 24;
		update_chord();
	}

	unlockChord(threadId);
	return CTLMASK_NONE;
}





/**************** check_chord_change() ****************
 * Called by Beat thread to check whether the chord has
 * been changed, and to update variables if so.
 */

static uint32_t check_chord_change(void)
{
	if (ChordChangedCnt != ChordPlayCnt)
	{
		update_chord();

		// Alert main thread to update the GUI piano
#ifndef BB_NO_GUI
		return lightPianoKey(getCurrChord());
#endif
	}

	return CTLMASK_NONE;
}





/******************** do_countoff() *********************
 * Counts off 3 or 4 beat lead-in, displaying them in main
 * window.
 */

static uint32_t do_countoff(register uint32_t refreshGuiMask)
{
	register unsigned char		countoff;

	// Get initial time, to be used as a start reference, if internal clock. If
	// midi clock, wait for the next incoming F8 to sync TimeoutClock
#ifndef NO_MIDICLOCK_IN
	if (ClockId >= 0xFE)
	{
		while (!(TimeoutClock = CurrentClock)) sched_yield();
	}
	else
#endif
		CurrentClock = get_hw_clock();

	// Count off 3 or 4 beats (or none)
	while (setCountOff(-1))
	{
#ifndef BB_NO_GUI
		// Signal main if any gui update needed
		refreshGuiMask = requestGuiUpdate(refreshGuiMask | check_chord_change() | CTLMASK_PLAY, BEATTHREADID);
#else
		refreshGuiMask |= check_chord_change();
#endif
		// Wait for a quarter note duration
		countoff = PPQN_VALUE;
		do
		{
#ifndef NO_MIDICLOCK_IN
			if (ClockId >= 0xFE)
				wait_for_midiclock();
			else
#endif
			{
				register uint32_t			target_msecs;

				// See comments in playBeatThread()
				target_msecs = CurrentClock + MsecsPerTick;
				goto chk_clk;
				do
				{
					usleep((target_msecs - CurrentClock) * 900);
chk_clk:			;
				} while ((CurrentClock = get_hw_clock()) < target_msecs);
			}

			if (PlayFlags & PLAYFLAG_STOP) break;

		} while (--countoff);
	}

	return refreshGuiMask;
}




/********************** playBeatThread() **********************
 * Thread that handles drum beat and chord accomp playback.
 * The audio thread in AudioPlay.c does the actual audio
 * mixing and playback. But this thread does the rhythmic timing for
 * each drum, bass, guitar, and background pad note, and hands
 * each of those notes to the audio thread. Think of the audio
 * thread as all the musicians in an orchestra, making/mixing
 * their instrument sounds. And this thread is the conductor
 * telling which musician to play what notes, and when.
 */

static void * playBeatThread(void * arg)
{
	uint32_t				refreshGuiMask;
	unsigned char		currentPpqnTime;

#ifndef BB_NO_GUI
	// For a plugin, get the "handle" we use to signal other threads from the GUI lib
//	arg = GuiWinSignal(GuiApp, 0, 0);
	arg = (void *)BEATTHREADID;
#endif

	// Set the priority to slightly less than audio thread, but > GUI thread
	set_thread_priority();

	refreshGuiMask = 0;
wait:
	// Fade out pad notes (if user not manually playing the background pad)
	if (!(TempFlags & APPFLAG3_NOPAD)) refreshGuiMask |= fadePadVoices(80, BEATTHREADID);

	// If there was an accel/ritard, restore PPQN clock
	if (BeatInPlay & INPLAY_RESTORE_TEMPO) set_PPQN(TempoBPM);

	// Let other threads know we're going back to sleep
	BeatInPlay = INPLAY_STOPPED;		// Note: INPLAY_STOPPED == 0

	// Queue playback to start. Potentially eliminates needing to do extra
	// overhead when we wake up below
#ifndef NO_SONGSHEET_SUPPORT
	refreshGuiMask |= songEnd();
#else
	// Select Intro variation (allows Play button to change from "ending..." to "Play")
	refreshGuiMask |= setStyleVariation(VARIATION_INTRO, BEATTHREADID);
#endif

	// Signal main thread, informing it the accomp is done playing.
	// Note we MUST wait until we have definitively signaled main,
	// so signal_stop() waits until that happens
#ifndef BB_NO_GUI
	signal_stop(arg, refreshGuiMask);
#else
	signal_stop();
#endif

	// Wait for main (or midi in) thread to start us in play, or tell us to abort
	pthread_mutex_lock(&PlayMutex);
	pthread_cond_wait(&PlayCondition, &PlayMutex);

	// Ok, we just woke up from being signaled. Let other threads know we're
	// now playing the accomp
#ifndef NO_MIDICLOCK_IN
	CurrentClock = 0;
#endif
	BeatInPlay = INPLAY_RUNNING;
	pthread_mutex_unlock(&PlayMutex);

	// Main thread wants us to abort? Probably terminating the app
	if (!PlayThreadHandle) goto out;

	// Reset bass for chord play
	BassNtfTime = 0xFE;

	// Reset time to meas start
	currentPpqnTime =

	// No ritard yet
	TempoChangeDuration = 0;

	// Queue events if needed. Hopefully what we did above before going to
	// sleep is still valid (ie, the user didn't change the style while we were asleep.)
	// Therefore we won't need to repeat setup in update_play_style()
#ifndef NO_SONGSHEET_SUPPORT
	// If playing a songsheet, check that style is queued, and issue non-note events at time 0
	refreshGuiMask = songStart() | (CTLMASK_PLAY|CTLMASK_VARIATION);
#else
	// For style mode, queue the style if we haven't yet
	refreshGuiMask = (isStyleQueued() ? CTLMASK_PLAY : update_play_style(getCurrentStyle(), BEATTHREADID)) | (CTLMASK_PLAY|CTLMASK_VARIATION|CTLMASK_STYLES);
#endif

	// If "Setup -> Robots -> Autostart -> Auto" enabled, turn off autostart temporarily
	if (AppFlags3 & APPFLAG3_AUTOSTARTARM)
	{
		TempFlags &= ~TEMPFLAG_AUTOSTART;
		refreshGuiMask |= CTLMASK_AUTOSTART;
	}

	// Do the countoff if any
	refreshGuiMask |= do_countoff(refreshGuiMask);
	if (PlayFlags & PLAYFLAG_STOP) goto wait;

	// Get current chord played by the user if changed, and
	// Highlight the chord on the graphical piano
	refreshGuiMask |= check_chord_change();

	// Start pad notes, if an instrument is selected and robot musician on
	if (Scale && !(TempFlags & APPFLAG3_NOPAD))
	{
		startPadVoices(&GtrStrings[0], 0);
		PlayFlags |= PLAYFLAG_CHORDSOUND;
	}

#ifndef BB_NO_GUI
	// Signal main if any gui redrawing needs to be done as a result of any of
	// our setup above
	//if (refreshGuiMask)
		refreshGuiMask = requestGuiUpdate(refreshGuiMask, BEATTHREADID);
#endif

	do
	{
		// Has user played a chord yet? Can't do anything with the bass/gtr/pad
		// robots until the first chord
		if (Scale)
		{
			// If some previously played bass note needs to be stopped, do that now.
			// NOTE: Our bass is monophonic (one note at a time). That really simplifies
			// and speeds up/ processing. Plus it's musically typical
			if (BassNtfTime == currentPpqnTime)
			{
				stopAllBassNotes(BEATTHREADID);
				BassNtfTime = 0xFE;
			}

			// Sequence any bass, gtr, and pad notes that the style has scheduled
			// at the current beat
			seq_robots(currentPpqnTime);
		}

		// Seq any drum evts at current beat
		{
		register uint32_t		flag;

		if ((flag = seq_drum_robot(currentPpqnTime)))
		{
#ifndef BB_NO_GUI
#ifdef DEBUG_GUIWINSIGNAL
			GuiWinSignal(GuiApp, arg, flag, "seq_drum_robot");
#else
			GuiWinSignal(GuiApp, arg, flag);
#endif
#endif
		}
		}

		// ================= PPQN advance ======================
		// We just advanced within the measure 1 ppqn. Now we need to
		// do the actual delay between ppqn's

		// Inc PPQN clock
		// If we're at the meas end, queue the next meas
		if (++currentPpqnTime >= getMeasureTime())
		{
			// Are we playing the final measure of the End variation?
			if (PlayFlags & PLAYFLAG_FINAL_PTN)
			{
				// We've just played a clean ending, and can now go back to sleep
				goto wait;
			}

#ifndef NO_SONGSHEET_SUPPORT
			refreshGuiMask |= nextSongBeat(0xFF);
#else
			refreshGuiMask |= queueNextDrumMeas();
#endif
			// Reset currentPpqnTime to 0 because we're starting the next measure
			currentPpqnTime = 0;
		}

		// Execute the songsheet events scheduled on this beat
#ifndef NO_SONGSHEET_SUPPORT
		else
			refreshGuiMask |= nextSongBeat(currentPpqnTime);
#endif

#ifndef BB_NO_GUI
		if (refreshGuiMask) refreshGuiMask = requestGuiUpdate(refreshGuiMask, BEATTHREADID);
#endif

		// If user wants to ritard, reduce the tempo each ppqn. Accelerando option too
		if (PlayFlags & (PLAYFLAG_ACCEL|PLAYFLAG_RITARD))
		{
			if (!(--TempoChangeDuration)) goto zero;

			BeatInPlay |= INPLAY_RESTORE_TEMPO;

			if (!(--TempoChangeSpeed))
			{
				TempoChangeSpeed = (PlayFlags & PLAYFLAG_FINAL_PTN) ? 2 : 16 - ((MsecsPerTick / 10) & 0x0F);

				if (PlayFlags & PLAYFLAG_RITARD)
				{
					if (++MsecsPerTick > 66)
					{
						MsecsPerTick = 66;
						goto zero;
					}
				}
				else if (--MsecsPerTick < 13)
				{
					MsecsPerTick = 13;
zero:				PlayFlags &= ~(PLAYFLAG_ACCEL|PLAYFLAG_RITARD);
				}
			}
		}

		// =====================================================
		// Wait 1 PPQN. Since this loop is all about waiting, we'll throw in
		// something useful to do while waiting -- checking for, and responding
		// to the user changing the chord
		{
		register uint32_t			target_msecs;
		register unsigned char	beat, measQueue;
		unsigned char				muteFlag;

		// Calc the next ppqn where we allow a chord change. SongSheet allows a
		// chord change on any clock
//#ifndef NO_SONGSHEET_SUPPORT
//		beat = isSongsheetActive() ? currentPpqnTime : (currentPpqnTime / ChordBoundary) * ChordBoundary;
//#else
		beat = (currentPpqnTime / ChordBoundary) * ChordBoundary;
//#endif
		// If the 1st beat, indicate we need to queue the next bass/gtr/pad meas below.
		// Otherwise, assume no measure/chord change
		measQueue = (!currentPpqnTime ? 0xFE : 0xFF);
		muteFlag = 0;

		// Add the amount of milliseconds in one PPQN, to the current time
		target_msecs = CurrentClock + MsecsPerTick;
		goto chk_clock;

		// (Partially) busy-wait for the remainder of a PPQN clock
		do
		{
			// Sleep for only part of the wait, just in case this takes longer than we request
			usleep((target_msecs - CurrentClock) * 900);
chk_clock:
			// ================ chord update ===============
			// Is this a point where we allow a chord change? (Allow 4 ticks of "wiggle room" in
			// case the user lags the beat)
			if (currentPpqnTime >= beat && currentPpqnTime < beat+5)
			{
				// Has the user changed the chord since the previous time we checked?
				if (ChordChangedCnt != ChordPlayCnt)
				{
					// Yep. We got to change our bass root note and scale, and re-fret
					// our 6 guitar strings
					update_chord();

					// If no chord playing, nothing to mute
					if ((PlayFlags & PLAYFLAG_CHORDSOUND) && Scale)
					{
						unsigned char	array[5];

						array[0] = RootNote % 12;
						array[1] = (array[0] + Scale[2]) % 12;
						array[2] = (array[0] + Scale[4]) % 12;
						array[3] = (NoteAddMask & NOTEADD_SEVENTH) ? ((array[0] + Scale[6]) % 12) : 0xff;
						array[4] = (NoteAddMask & NOTEADD_NINTH) ? ((array[0] + Scale[1]) % 12) : 0xff;

						// Go through currently sounding strings and mute any not a root,
						// third, fifth (and maybe 7th/9th) of new scale
						muteFlag = changeGtrChord(&array[0]) | muteFlag;
//						changePadChord(&array[0]);

						// Mute the bass too
						if (!(TempFlags & APPFLAG3_NOBASS)) BassNtfTime |= updateBassNote(&array[0]);
					}

					// We need to resync our bass/gtr ptn to where the chord change ideally
					// should have happened, but maybe lagged. In other words, we may need to
					// backup as much as 4 ticks, and replay any bass/gtr events in that space
					// to ensure we're playing this new chord. This could cause an audible
					// "glitch", but hopefully not. User needs to not lag. Practice!
					if (beat || currentPpqnTime) measQueue = beat;

					if (Scale && !(TempFlags & APPFLAG3_NOPAD))
					{
						startPadVoices(&GtrStrings[0], 0);
						PlayFlags |= PLAYFLAG_CHORDSOUND;
					}

#ifndef BB_NO_GUI
					refreshGuiMask |= lightPianoKey(getCurrChord());
#else
					getCurrChord();
#endif
				}

				// If "chord hold" is off, check whether the user is holding any chord notes. If
				// not, mute the bass/gtr/pad until the next chord
				else if ((AppFlags4 & APPFLAG4_NOCHORDHOLD) & !NextNumNotes)
					BeatInPlay |= (INPLAY_USERMUTEBASS|INPLAY_USERMUTEGTR|INPLAY_USERMUTEPAD|INPLAY_TURNING_OFF);
			}

			// User wants to silence bass, gtr, and/or pad?
			if (BeatInPlay & (INPLAY_USERMUTEBASS|INPLAY_USERMUTEGTR|INPLAY_USERMUTEPAD))
			{
				// If caller has disabled bass/gtr/pad, then we don't need to clear the
				// current chord since we won't play the instrument(s) above. Otherwise,
				// caller wants to mute instruments only until the user plays another chord,
				// so we need to clear the current chord and indicate the user hasn't yet
				// played a chord
				if (BeatInPlay & INPLAY_TURNING_OFF)
				{
					refreshGuiMask |= clearChord(0x200|BEATTHREADID);
//					PlayFlags &= ~PLAYFLAG_CHORDSOUND;

					// Don't play any more bass/gtr evts above (until user plays another chord)
					Scale = 0;
				}

				// Mute instrument(s) notes in play
				if (BeatInPlay & INPLAY_USERMUTEBASS)
				{
					stopAllBassNotes(BEATTHREADID);
					BassNtfTime = 0xFE;
				}
				if (BeatInPlay & INPLAY_USERMUTEGTR) stopGtrString(0, BEATTHREADID);

				if (BeatInPlay & INPLAY_USERMUTEPAD)
				{
					if (BeatInPlay & INPLAY_TURNING_OFF)
						refreshGuiMask |= changePadInstrument(BEATTHREADID << 24);
					else
						fadePadVoices(14, BEATTHREADID);
				}

				if ((BeatInPlay & (INPLAY_USERMUTEBASS|INPLAY_USERMUTEGTR|INPLAY_USERMUTEPAD)) == (INPLAY_USERMUTEBASS|INPLAY_USERMUTEGTR|INPLAY_USERMUTEPAD))
					PlayFlags &= ~PLAYFLAG_CHORDSOUND;

				// Do once only (at user's request)
				BeatInPlay &= ~(INPLAY_USERMUTEBASS|INPLAY_USERMUTEGTR|INPLAY_USERMUTEPAD|INPLAY_TURNING_OFF);
			}

#ifndef NO_MIDICLOCK_IN
			// If we're sync'ed to external MIDI Clock, wait for the MIDI In thread to
			// tell us when it receives the next MIDI Clock
			if (ClockId >= 0xFE)
			{
				wait_for_midiclock();
				break;
			}
#endif
			// Otherwise, check our internal clock
		} while ((CurrentClock = get_hw_clock()) < target_msecs); // PPQN clock

		// Queue the next meas, or resync the current? (Wait until user plays the first
		// chord before we queue anything)
		if (measQueue < 0xff && NextScale)
		{
			currentPpqnTime = beat;

			// Yes. Do the queue or resync
			setAccompEvtPtr(measQueue);

			// If we just muted the bass above (chord change), see if there's a bass note coming
			// up soon. If not, we just created a too-noticeable "hole" in the low end. Let's fill it
			// by making the bass play the root note now
			if (BassNtfTime == 0xFF && getEventTime(MUSICIAN_BASS) > measQueue + 6 && !(TempFlags & APPFLAG3_NOBASS))
			{
				startBassNote(RootNote, 0, BEATTHREADID);
				BassNtfTime = 0xFE;
			}

//			if (muteFlag && getEventTime(MUSICIAN_GTR) > measQueue + 6 && !(TempFlags & APPFLAG3_NOGTR))
//			{
//				strum_chord(65, BEATTHREADID);
//			}
		}
		}

		// Keep going unless main thread wants us to abruptly abort now (without even playing
		// any ending ptn). This typically happens only when terminating app
	} while (PlayThreadHandle);

out:
//	GuiWinSignal(GuiApp, arg, 0);

	return 0;
}







#ifndef NO_MIDICLOCK_IN

/************ advance_midiclock() *************
 * Called by Play Beat thread to wait for the
 * next MIDI Clock received. This is when sync'ed
 * to external MIDI Clock.
 */

static void wait_for_midiclock(void)
{
	// Has the previously set timeout been satisfied?
	if (CurrentClock < TimeoutClock)
	{
		// Tell Midi In thread's advance_midiclock() to wake us
		ClockId = 0xFF;

		// Do a wait (sleep)
		pthread_mutex_lock(&PlayMutex);
		pthread_cond_wait(&PlayCondition, &PlayMutex);

		// No longer waiting
		ClockId = 0xFE;
		pthread_mutex_unlock(&PlayMutex);
	}

	// Inc to next midi clock for the next call
	TimeoutClock = CurrentClock + 1;
}

unsigned char is_midiclock(void)
{
	return (ClockId & 0xF0);
}

/************ advance_midiclock() *************
 * Called by MIDI In thread whenever a MIDI Clock
 * is received.
 */

void advance_midiclock(void)
{
	if (ClockId >= 0xFE && BeatInPlay &&
		++CurrentClock >= TimeoutClock && (ClockId & 0x01))
	{
		// Wakeup beat thread sleeping in wait_for_midiclock()
		pthread_mutex_lock(&PlayMutex);
		pthread_cond_signal(&PlayCondition);
		pthread_mutex_unlock(&PlayMutex);
	}
}
#endif

/* Our internal hardware clock */

static uint32_t get_hw_clock(void)
{
	struct timespec	tv;

	clock_gettime(ClockId, &tv);
	return (uint32_t)((1000 * tv.tv_sec) + (tv.tv_nsec/1000000));
}

uint32_t get_current_clock(void)
{
#ifndef NO_MIDICLOCK_IN
	if (ClockId >= 0xFE)
	{
		struct timespec	tv;

		clock_gettime(CLOCK_MONOTONIC_COARSE, &tv);
		return (uint32_t)((1000 * tv.tv_sec) + (tv.tv_nsec/1000000));
	}
#endif
	if (BeatInPlay) return CurrentClock;
	return get_hw_clock();
}

void set_clock_type(void)
{
	ClockId = Clocks[(AppFlags2 & APPFLAG2_CLOCKMASK)];

#ifndef NO_MIDICLOCK_IN
	// If clock = "MIDI sync", then grab and hold the tempo
	// and play locks with the id CLOCKTHREADID so that the
	// GUI/MIDI/BEAT threads can't change the tempo
	if (ClockId & 0xF0)
	{
		if (BeatInPlay) PlayFlags |= PLAYFLAG_STOP;
		while (lockPlay(CLOCKTHREADID) != CLOCKTHREADID) usleep(100);
		while (lockTempo(CLOCKTHREADID) != CLOCKTHREADID) usleep(100);
	}
	else
	{
		unlockPlay(CLOCKTHREADID);
		unlockTempo(CLOCKTHREADID);
	}
#endif
}





/********************* update_chord() *******************
 * Called by Play Beat thread when user has changed chord.
 *
 * Also called by midi in, and main threads, but only
 * when beat thread isn't playing.
 */

static void update_chord(void)
{
	register unsigned char	rootnote;

	// Chord change now accepted/processed by beat play thread
	ChordChangedCnt = ChordPlayCnt;

	// Sync vars between threads. Should lock access here, but not critical
	NoteAddMask = NextNoteAddMask;
	RootNote = rootnote = NextRootNote;
	Scale = NextScale;

	// Fret a 6 string gtr chord with root, 3rd, and 5th. maybe 7th and 9th. Use
	// "guitar voicing" (ie try to keep intervals of 4 or 5 steps between the notes
	// on the lower strings. Avoid placing more than 2 notes within an octave, except
	// on the highest strs. Don't do things like put the 9th too close to the 3rd. Got
	// to play like a guitarist -- not a pianist)
	if (Scale)
	{
		rootnote += 12;

		if (rootnote + Scale[3 - 1] - 12 > 35)
		{
			GtrStrings[5] = rootnote + Scale[3 - 1] - 12;
			GtrStrings[4] = rootnote;
			GtrStrings[3] = Scale[5 - 1] + rootnote;
			GtrStrings[2] = (NoteAddMask & NOTEADD_SEVENTH) ? rootnote + Scale[7 - 1] : rootnote + 12;
			GtrStrings[1] = (NoteAddMask & NOTEADD_NINTH) ? rootnote + Scale[2 - 1] + 12 : GtrStrings[5] + 24;
			GtrStrings[0] = GtrStrings[3] + 12;
			goto out;
		}
		if (rootnote + Scale[5 - 1] - 12 > 35)
		{
			GtrStrings[5] = rootnote + Scale[5 - 1] - 12;
			GtrStrings[4] = rootnote;
			GtrStrings[3] = GtrStrings[5] + 12;
			rootnote += 12;
			GtrStrings[2] = rootnote + Scale[(NoteAddMask & NOTEADD_NINTH) ? 2 - 1 : 3 - 1];
			GtrStrings[1] = rootnote + Scale[5 - 1];
			GtrStrings[0] = rootnote + ((NoteAddMask & NOTEADD_SEVENTH) ? Scale[7 - 1] : 12);
			goto out;
		}

		GtrStrings[5] = rootnote;
		GtrStrings[4] = Scale[5 - 1] + rootnote;
		GtrStrings[3] = rootnote + ((NoteAddMask & NOTEADD_SEVENTH) ? Scale[7 - 1] : 12);
		GtrStrings[2] = rootnote + 12 + Scale[3 - 1];
		GtrStrings[1] = GtrStrings[4] + 12;
		GtrStrings[0] = rootnote + 24 + ((NoteAddMask & NOTEADD_NINTH) ? Scale[2 - 1] : Scale[3 - 1]);
	}
out:
	return;
}


/************** lockGui() ******************
 * Manages thread's access to
 * the UpdateCtlsMask and ShownCtlsMask globals.
 */

#if defined(DEBUG_GUILOCK) || defined(DEBUG_GUIWINSIGNAL)
const char * getThreadName(register unsigned char threadId)
{
	const char *	ptr;

	switch (threadId)
	{
		case AUDIOTHREADID:
			ptr = "AUDIO THREAD";
			break;
		case BEATTHREADID:
			ptr = "BEAT THREAD";
			break;
		case BEATTHREADID2:
			ptr = "BEAT THREAD (signaling stop)";
			break;
		case MIDITHREADID:
			ptr = "MIDI THREAD";
			break;
		case GUITHREADID:
			ptr = "GUI THREAD";
			break;
		default:
			ptr = "<unknown>";
	}
	return ptr;
}
#endif

static unsigned char GuiLock = 0;

#ifdef DEBUG_GUILOCK
unsigned char lockGui(register unsigned char threadId, const char * name)
#else
unsigned char lockGui(register unsigned char threadId)
#endif
{
	register unsigned char	who;
#ifdef DEBUG_GUILOCK
	unsigned char				flag=0;
#endif

	while ((who = __atomic_or_fetch(&GuiLock, threadId, __ATOMIC_RELAXED)) != threadId)
	{
		__atomic_and_fetch(&GuiLock, ~threadId, __ATOMIC_RELAXED);

		// Someone is holding the lock. If the caller is the
		// Beat Play thread, then we'll get out of here now
		// (instead of waiting), and postpone giving the
		// main thread our data until the next PPQN clock.
		if (threadId & (BEATTHREADID | AUDIOTHREADID))
		{

#ifdef DEBUG_GUILOCK
			printf("%s (%s) is defering lockGui(). Locker=%s\r\n", name, getThreadName(threadId), getThreadName(who & ~threadId));
#endif
			return 0;
		}

		// Someone is locking access to requestGuiUpdate. If it's a thread of lower
		// priority, then we must sleep() since the OS will not yield to that
		// thread. Otherwise, we can just yield to the other threads of equal
		// or greater priority
		if (who <= threadId) sched_yield();
		else usleep(100);

#ifdef DEBUG_GUILOCK
		if (!flag)
		{
			printf("%s (%s) is waiting in lockGui(). Locker=%s\r\n", name, getThreadName(threadId), getThreadName(who & ~threadId));
			flag++;
		}
#endif
	}

#ifdef DEBUG_GUILOCK
	if (flag)
		printf("%s (%s) has gotten access to gui lock.\r\n", name, getThreadName(threadId));
	else
		printf("%s (%s) has locked gui.\r\n", name, getThreadName(threadId));
#endif

	return 1;
}

#ifdef DEBUG_GUILOCK
void unlockGui(register unsigned char threadId, const char * name)
#else
void unlockGui(register unsigned char threadId)
#endif
{
	__atomic_and_fetch(&GuiLock, ~threadId, __ATOMIC_RELAXED);

#ifdef DEBUG_GUILOCK
	printf("%s (%s) has unlocked gui.\r\n", name, getThreadName(threadId));
#endif
}





void checkStartPadNotes(void)
{
	// Note: Caller checks if Pad robot is enabled (RobotInfo[MUSICIAN_PAD].PlayDev)

	// If Robot pad player is muted, don't sound notes
	if (!(TempFlags & APPFLAG3_NOPAD))
	{
		// Beat thread will sound the voices if in play. Otherwise
		// if stopped, we sound them now if...
		if (!BeatInPlay)
		{
			// user has played a chord...
			if (NextScale &&

				// Autostart is off
				!(TempFlags & TEMPFLAG_AUTOSTART))
			{
				startPadVoices(&GtrStrings[0], 255);
			}
		}
		else
			// Tell (playing) Beat thread to sound the pad notes
			++ChordPlayCnt;
	}
}




/******************** strum_chord() *********************
 * Called by threads other than the Play Beat thread. When
 * playback is stopped, this allows other threads to "strum"
 * one new chord when the user changes the chord.
 */

static void strum_chord(register unsigned char vel, register unsigned char threadId)
{
	if (threadId != BEATTHREADID)

	// Sound a single bass note, a guitar chord "strum", and
	// a sustained pad chord... But only if the respective
	// robots are on
	if (!((TempFlags & APPFLAG3_NOBASS) | (AppFlags & (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO)))) startBassNote(RootNote, 0, threadId);

	if (!(TempFlags & APPFLAG3_NOPAD)) startPadVoices(&GtrStrings[0], 255);

	if (!(TempFlags & APPFLAG3_NOGTR) && RobotInfo[MUSICIAN_GTR].PlayDev)
	{
		#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
		RobotInfo[MUSICIAN_GTR].Flags &= ~PICKATTACK_MASK;
		#endif
		vel = getLastBassVelocity();
		startGtrString(6, 6, vel, threadId);
		startGtrString(5, 5, vel, threadId);
		startGtrString(4, 4, vel, threadId);
		startGtrString(3, 3, vel, threadId);
		startGtrString(2, 2, vel, threadId);
		startGtrString(1, 1, vel, threadId);
	}

	PlayFlags |= PLAYFLAG_CHORDSOUND;
}



#ifndef BB_NO_GUI

#if 0
static void print_notes(void)
{
	register const unsigned char *	notePtr;
	register unsigned char				numNotes;
	static const char NoteName[] = {' ','C',0,0,
	' ','C','#',0,
	' ','D',0,0,
	' ','D','#',0,
	' ','E',0,0,
	' ','F',0,0,
	' ','F','#',0,
	' ','G',0,0,
	' ','G','#',0,
	' ','A',0,0,
	' ','A','#',0,
	' ','B',0,0};

	numNotes = NextNumNotes & 0x7f;
	printf("num=%u", numNotes);
	if (numNotes > 1)
	{
		for (;;)
		{
			if (*notePtr++)
			{

				printf(&NoteName[((notePtr - &NextChordNotes[0]) - 1) * 4]);
				if (!(--numNotes)) break;
			}
		}
	}
	printf("\r\n");
}

static const char ScaleNames[] = {'m','a','j',
'm','i','n',
0,0,0,
'a','u','g',
'd','i','m',
's','u','s'};

static const char NoteNames[] = {'C',0,'D',0,'E','F',0,'G',0,'A',0,'B'};


static void format_chordname(register char * namePtr)
{
	register unsigned int	num;

	num = NextRootNote % 12;
	namePtr[0] = NoteNames[num];
	if (!namePtr[0])
	{
		namePtr[0] = NoteNames[num - 1];
		namePtr[1] = '#';
		++namePtr;
	}
	++namePtr;

	num = (NextScale - &Scales[0]) / 7;
	if (num > 5)
	{
	}
	else if (num != 2)
	{
		memcpy(namePtr, &ScaleNames[num * 3], 3);
		namePtr += 3;
	}

	if (NextNoteAddMask & NOTEADD_NINTH)
		*namePtr++ = '9';
	else if (NextNoteAddMask & NOTEADD_SEVENTH)
		*namePtr++ = '7';

	namePtr[0] = 0;
}
#endif

#endif // NO_GUI



#ifndef NO_MIDI_IN_SUPPORT

unsigned char setChordSensitivity(register unsigned char sens)
{
	if (sens && sens < 6) Sensitivity = sens;
	return Sensitivity;
}





/******************** analyze_chord() *********************
 * For bass/gtr auto-accompaniment. Called by MIDI In
 * thread when user presses a key on the lower half of MIDI
 * controller. Figures out what chord is being played.
 */

static void analyze_chord(void)
{
	register const unsigned char *	notePtr;
	register unsigned char				rootNote, numNotes;

	// Must be at least 2 notes being held down by user (this ain't applicable for APPFLAG_1FINGER/2KEY/MIDICHORD)
	// 4 notes if GTRCHORD
	numNotes = NextNumNotes;
	if (numNotes > Sensitivity)
	{
		register uint32_t			chord;
		register int				low, mid, up;

		// Convert the note numbers to offsets from the lowest note, and combine them into a
		// uint32_t for fast comparison to our chord dictionary
		chord = rootNote = 0;
		notePtr = &NextChordNotes[0];
		for (;;)
		{
			if (*notePtr++)
			{
				if (!rootNote) rootNote = (unsigned char)(notePtr - &NextChordNotes[0]);
				chord = (chord << 4) | ((notePtr - &NextChordNotes[0]) - rootNote);
				if (!(--numNotes)) break;
			}
		}
		--rootNote;

		// Look through our chord dictionary to find an appropriate scale, and determine which is
		// the root note, and whether guitar should play a 7th and/or 9th

		// Begin with the entire table
		low = 0;
//		up = (sizeof(ChordDictionary)/sizeof(uint32_t)) - 1;
		up = (sizeof(ChordDictionary)/sizeof(uint32_t));

		// Do a lookup whereby we divide the list of chords in half and check for a match with
		// the chord at that mid-point. If that chord is > the desired chord
		// to match, then we toss away the top half of the list. (Remember that the list is in
		// numerical order). If the chord is < the desired chord to match, then we toss
		// away the bottom half of the list. In this way, we continously toss away half of the
		// chords with each iteration through this loop, and thereby more quickly locate a match.
		while (low <= up)
		{
			// Get the midpoint in the list so far
			mid = (up+low)/2;

			// Matched all the played notes?
			if (chord == (ChordDictionary[mid] & 0xFFFF))
			{
				// Found the chord. The dictionary entry tells us what scale the chord is based
				// on, which note is root, and whether the 7th and/or 9th of the scale are added
				// to the chord
				chord = ChordDictionary[mid];

				// Bring root note to low bass octave. Lowest bass note is midi note #28 (E)
				rootNote += (unsigned char)(DIFF_TO_ROOT(chord)) + 24;
				if (rootNote < 28) rootNote += 12;

				// Get scale/7th/9th
				numNotes = (unsigned char)(TO_FLAGS(chord));
				notePtr = &Scales[DIFF_TO_SCALE(chord)];

				// Chord is different from currently playing?
				if (NextScale != notePtr || NextRootNote != rootNote || NextNoteAddMask != numNotes)
				{
					// Yes. Update globals
					NextScale = notePtr;
					NextRootNote = rootNote;
					NextNoteAddMask = numNotes;

					// Alert beat thread another chord played
					++ChordPlayCnt;

//{
//char buffer[8];

//format_chordname(buffer);
//printf("%u notes = %s %08X\r\n", NextNumNotes, buffer, chord & 0xFFFF);
//}

				}

				break;
			}

			// Not a match
			else
			{
				// Compare the two non-matching chords so we can determine
				// whether we should toss away the top or bottom half
				if ((ChordDictionary[mid] & 0xFFFF) > chord)
				{
					// Throw away the top half
					up = mid - 1;
				}
				else
				{
					// Throw away the bottom half
					low = mid + 1;
				}
			}
		}
//printf("************* chord %08X not found\r\n", chord);
	}
}





unsigned char apply_vel_curve(register unsigned char velocity)
{
	if (velocity && VelCurve) velocity = Comp1VelCurve[velocity - 1];
	return velocity;
}





/***************** midiChordTrigger() *******************
 * Called by MIDI In thread when a note on/off (played on
 * the lower half of a MIDI controller) is received.
 * Updates the currently playing chord.
 */

uint32_t midiChordTrigger(register unsigned char noteNum, register unsigned char velocity)
{
	if (lockChord(MIDITHREADID) == MIDITHREADID)
	{
		NextNumNotes &= 0x7f;

		// Ntn?
		if (velocity)
		{
			// Set volume for backing pad sound
			if (velocity <= 127) setLastBassVelocity(apply_vel_curve(velocity));
			velocity = getLastBassVelocity();

			// If "Breath/Wind" chord mode, allow 1 note (sets Root note. Scale is set
			// via ChordTrigger)
			if (AppFlags & APPFLAG_WINDCTL) goto oneMidi;

			// If "2 key" chord mode, allow 1 note plus SplitPoint key
			if (AppFlags & APPFLAG_2KEY)
			{
				if (noteNum != SplitPoint)
				{
oneMidi:			if (!NextScale) NextScale = &Scales[0];	// Major
					goto inc1;
				}

				NextScale = &Scales[7];	// Minor
				if (NextNumNotes) goto trig;
				goto out;
			}

			// If 1 finger, allow 2 notes at most
			if (AppFlags & APPFLAG_1FINGER)
			{
				if (NextNumNotes)
				{
					// This check is for controllers that stack note-ons
					// without intervening note-offs
					if (noteNum == NextChordNotes[0])
					{
						++NextNumNotes;
						goto out;
					}

					// If new note is further than 2 steps, it replaces the previous root
					if (noteNum > NextChordNotes[0])
					{
						if (noteNum - NextChordNotes[0] < 3)
						{
							noteNum = NextChordNotes[0];
							goto minor;
						}
					}
					else if (NextChordNotes[0] - noteNum < 3)
					{
minor:				NextScale = &Scales[7];
						goto gotChord;
					}
				}

				NextScale = &Scales[0];	// Major

gotChord:
//				if (msg[1])
				{
inc1:				++NextNumNotes;
					NextChordNotes[0] = noteNum;
					NextRootNote = (noteNum % 12) + 24;
					if (NextRootNote < 28) NextRootNote += 12;
				}

				// Another chord played
trig:			++ChordPlayCnt;

				goto autoOn;
			}

			// ================= Chord modes other than 1 Finger and Breath ==============
			// Save the note # in the array, ordered from lowest to highest,
			// and inc count of notes. Analyze chord
			{
			register unsigned char * ptr;

			// Bring note into octave C0 to B0
			ptr = &NextChordNotes[noteNum % 12];

			// We keep track of duplicate notes, but those don't change
			// the chord
			*ptr += 1;
			if (*ptr == 1)
			{
				// Update cnt of notes in chord. Non-duplicates only
				++NextNumNotes;

				// Update current chord
				analyze_chord();
	//print_notes();
			}
			}

			// Implement "auto-start" if needed
autoOn:
			// If autostart is on, playback is stopped, and user has played a chord, then start play.
			// When beat is stopped, and no auto-start, just sound a bass note and guitar strum once
			if (!BeatInPlay)
			{
				if (!(TempFlags & TEMPFLAG_AUTOSTART))
				{
					if (NextScale)
					{
						if (ChordChangedCnt != ChordPlayCnt) update_chord();
						unlockChord(MIDITHREADID);
						strum_chord(velocity, MIDITHREADID);
#ifndef BB_NO_GUI
						return lightPianoKey(getCurrChord());
#else
						goto ret0;
#endif
					}
				}

				// If we finished play, and some notes are lingering from the last chord,
				// then mute them now (unless sustain pedal held), and don't autostart
				else if (PlayFlags & PLAYFLAG_CHORDSOUND)
				{
					register uint32_t		mask;

					if (!(SustainPedal & (0x01 << MUSICIAN_SOLO)))
					{
clear:				mask = clearChord(0x200|MIDITHREADID);
						//unlockChord(MIDITHREADID);
						return mask;
					}
				}

				// If stopped, and a chord has been established, then autostart (if enabled)
				else if (NextScale)
				{
					unlockChord(MIDITHREADID);
					play_beat(1, MIDITHREADID);
					goto ret0;
				}
			}
		}

		// Ntf
		else
		{
			register unsigned char * ptr;

			if (AppFlags & APPFLAG_1FINGER)
			{
				if (NextNumNotes)
				{
					if (!(--NextNumNotes)) NextChordNotes[0] = 0x80;
				}
			}

			else if (AppFlags & (APPFLAG_2KEY|APPFLAG_1FINGER))
			{
				if (noteNum != SplitPoint)
				{
					if (NextNumNotes) --NextNumNotes;
				}
				else
					NextScale = &Scales[0];	// Major
			}

			// Remove the note # from the array
			else
			{
				ptr = &NextChordNotes[noteNum % 12];
				if (*ptr)
				{
					*ptr -= 1;
					if (!(*ptr) && NextNumNotes) --NextNumNotes;
				}
			}

			// If no longer in play, and an accomp chord may still be sounding,
			// silence any lingering chord and indicate user is no
			// longer holding a chord (assuming sustain pedal isn't on)
			if (!(BeatInPlay|SustainPedal|NextNumNotes) && (PlayFlags & PLAYFLAG_CHORDSOUND)) goto clear;
		}
	}
out:
	unlockChord(MIDITHREADID);
ret0:
	return CTLMASK_NONE;
}

#endif // NO_MIDI_IN_SUPPORT





/******************** lockChord() ********************
 * Arbitrates thread access to changing chords.
 */

static unsigned char ChordLock = 0;

unsigned char lockChord(register unsigned char threadId)
{
	return __atomic_or_fetch(&ChordLock, threadId, __ATOMIC_RELAXED);
}

void unlockChord(register unsigned char threadId)
{
	__atomic_and_fetch(&ChordLock, ~threadId, __ATOMIC_RELAXED);
}




/***************** eventChordTrigger() *******************
 * Called by main thread to implement "1 finger chords"
 * on the computer QWERTY keyboard, or a click on the
 * gui piano. Also may be called by Midi In thread for a
 * "Chord" command.
 */

uint32_t eventChordTrigger(register unsigned char rootNote, register unsigned char scaleFlag, register unsigned char threadId)
{
	if (lockChord(threadId) == threadId)
	{
		register const unsigned char *	scalePtr;

		// If rootNote=0, caller doesn't want the root changed
		if (rootNote) rootNote = (rootNote & 0x7F) + Transpose;
		else rootNote = NextRootNote;

		scalePtr = NextScale;
		// Full selection of scale specified?
		// 255 = toggle major/minor
		// 254 = Don't change the scale. Change only the root note
		// < 254 = A particular scale, where 0=major and 1=minor, etc
		if (scaleFlag < 254)
		{
			NextNoteAddMask = scaleFlag >> 6;
			scalePtr = &Scales[(scaleFlag & 0x07) * 7];
		}
		// Only toggle major/minor
		else if (scaleFlag == 255)
		{
			NextNoteAddMask = 0;
			scalePtr = (NextScale == &Scales[0] ? &Scales[7] : &Scales[0]);
		}

		if (rootNote != NextRootNote || scalePtr != NextScale || NextNoteAddMask != NoteAddMask)
		{
			NextScale = scalePtr;
			if ((NextRootNote = rootNote)) ++ChordPlayCnt;
		}

		if (!BeatInPlay && NextRootNote)
		{
			if (TempFlags & TEMPFLAG_AUTOSTART)
				play_beat(1, threadId);
			else
			{
				update_chord();
				unlockChord(threadId);
				strum_chord(100, threadId);
#ifndef BB_NO_GUI
				return lightPianoKey(getCurrChord());
#else
				goto out;
#endif
			}
		}

		// Make sure chord gets triggered even if "chord hold" is off
		NextNumNotes |= 0x80;

		unlockChord(threadId);
	}
#ifdef BB_NO_GUI
out:
#endif
	return CTLMASK_NONE;
}





/************** release_chord() ****************
 * Called by main thread when user releases the
 * mouse button on the gui piano (ie, to implement
 * silencing the chord). Applicable only if ""Setup ->
 * Human -> Chord Hold" is off.
 */

void release_chord(void)
{
	NextNumNotes = 0;
}

/******************* mute_playing_chord() *******************
 * Releases any currently sounding chord (includes muting
 * any notes being held by robot musicians).
 */

uint32_t mute_playing_chord(register unsigned char threadId)
{
	if (!BeatInPlay) return clearChord(0x200 | threadId);

	// The Beat Play thread also accesses the same globals. But rather than
	// using a lock, if that thread is running, we'll tell him to mute the
	// playing accomp notes instead of us doing it here
	BeatInPlay |= (INPLAY_USERMUTEGTR|INPLAY_USERMUTEBASS|INPLAY_USERMUTEPAD|INPLAY_TURNING_OFF);
	return CTLMASK_NONE;
}





/******************** lockPlay() ********************
 * Arbitrates thread access to starting/stopping play.
 */

static unsigned char PlayLock = 0;

unsigned char lockPlay(register unsigned char threadId)
{
	return __atomic_or_fetch(&PlayLock, threadId, __ATOMIC_RELAXED);
}

void unlockPlay(register unsigned char threadId)
{
	__atomic_and_fetch(&PlayLock, ~threadId, __ATOMIC_RELAXED);
}





void start_play(register unsigned char countOff, register unsigned char threadId)
{
	// Not already in Play?
	if (!BeatInPlay) play_beat(countOff, threadId);
}

void stop_play(register unsigned char countOff, register unsigned char threadId)
{
	// Not already in Play?
	if (BeatInPlay) play_beat(countOff, threadId);
}

/********************* play_beat() *********************
 * Toggles Start/Stop bass/drums/chords play.
 *
 * countoff =	0 if countoff, or 1 if not.
 *
 * Calls lockPlay/unlockPlay.
 */

void play_beat(register unsigned char countOff, register unsigned char threadId)
{
	// When "Clock" is set to MIDI Sync, then the ID "CLOCKTHREADID" locks play
	// until BackupBand's Clock is set back to internal. So this call fails
	if (lockPlay(threadId) == threadId &&

		// Make sure a style is loaded/selected
		getCurrentStyle())
	{
		// Not already in Play? Beat thread is asleep and can be woken only
		// by signalBeatThread()
		if (!BeatInPlay)
		{
			// Tell Beat play thread whether to do countoff
			setCountOff((countOff ? 1 : (getMeasureTime() == 3*PPQN_VALUE ? 4 : 5)));

			// Tell beat play thread to start play
			signalBeatThread(threadId);
 		}

		// Stop play
		else
		{
			// Tell Beat play thread to jump to end ptn, and
			// then send gui thread a signal
			PlayFlags |= PLAYFLAG_STOP;
		}
	}

	unlockPlay(threadId);
}




void abrupt_stop_play(register unsigned char threadId)
{
	if (PlayThreadHandle)
	{
		register unsigned char threadl;

		// When "Clock" is set to MIDI Sync, then the ID "CLOCKTHREADID" locks play
		// until BackupBand's Clock is set back to internal. So this call fails
		if ((threadl = lockPlay(threadId)) == threadId || threadl == CLOCKTHREADID)
		{
			while (BeatInPlay)
			{
				PlayFlags |= (PLAYFLAG_STOP|PLAYFLAG_FINAL_PTN);
				usleep(100);
			}
		}

		unlockPlay(threadId);
	}
}





/****************** mute_robots() *******************
 * Mutes/unmutes robots.
 */

uint32_t mute_robots(register unsigned char flag, register unsigned char threadId)
{
	register uint32_t			mask;
	register unsigned char	orig;

	mask = CTLMASK_ACCOMPMUTE;
	orig = TempFlags & (APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NODRUMS|APPFLAG3_NOPAD);

	// Set/clear appropriate bits in TempFlags
	if (flag & ACCOMP_TOGGLE)
	{
		// When toggling accompaniment (bass/gtr/pad robots together), if any are off, all are turned on.
		// Only when all are on, they're turned off
		if ((flag & (APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NODRUMS|APPFLAG3_NOPAD)) == (APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NOPAD))
		{
			if (!(orig & (APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NOPAD)))
			{
				TempFlags |= (APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NOPAD);
			}
			else
				TempFlags &= ~(APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NOPAD);
		}

		// Toggling only one robot
		else
			TempFlags ^= (flag & (APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NODRUMS|APPFLAG3_NOPAD));
	}
	else if (flag & ACCOMP_ON)
		TempFlags &= ~(flag & (APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NODRUMS|APPFLAG3_NOPAD));
	else
		TempFlags |= (flag & (APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NODRUMS|APPFLAG3_NOPAD));

	// ============================================
	// Now we need to figure out what ctls to update. Update only those whose value has changed

	if ((orig & APPFLAG3_NODRUMS) != (TempFlags & APPFLAG3_NODRUMS)) mask |= CTLMASK_DRUMMUTE;
	if ((orig & APPFLAG3_NOBASS) != (TempFlags & APPFLAG3_NOBASS)) mask |= CTLMASK_BASSMUTE;
	if ((orig & APPFLAG3_NOGTR) != (TempFlags & APPFLAG3_NOGTR)) mask |= CTLMASK_GTRMUTE;
	if ((orig & APPFLAG3_NOPAD) != (TempFlags & APPFLAG3_NOPAD)) mask |= CTLMASK_BACKINGPAD;

	// Any robots being muted (as opposed to unmuted)?
	if ((flag = (mask & TempFlags & ~(CTLMASK_DRUMMUTE|CTLMASK_ACCOMPMUTE))))
	{
		// If in play, tell beat thread to mute playing notes. Otherwise, we do it here
		if (BeatInPlay) BeatInPlay |= (flag | INPLAY_TURNING_OFF);
		else
		{
			if (flag & APPFLAG3_NOBASS) stopAllBassNotes(threadId);
			if (flag & APPFLAG3_NOGTR) stopGtrString(0, threadId);
			if (flag & APPFLAG3_NOPAD) mask |= changePadInstrument(threadId << 24);
		}
	}

	return mask;
}




/************** allNotesOff() ******************
 * Implements "All notes off" panic button.
 */

uint32_t allNotesOff(register unsigned char threadId)
{
	register uint32_t	guimask;

	SustainPedal = LegatoPedal = 0;

#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
	if (RobotInfo[MUSICIAN_SOLO].PlayDev) stopAllSoloNotes();
#endif

#ifdef DISABLE_CHORDS_ON_PANIC
	guimask = mute_robots(APPFLAG3_NOPAD|APPFLAG3_NOBASS|APPFLAG3_NOGTR, threadId);
#else
	guimask = mute_playing_chord(threadId);
#endif

//	setMasterVol(getConfigMasterVol(), threadId);
//	setInstrumentVol(MUSICIAN_SOLO, getConfigPatchVol(), threadId);

#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
	{
	register SOUNDDEV *	sounddev;

	sounddev = 0;
	while ((sounddev = getNextMidiOutDev(sounddev)))
		midiAllNotesOff(sounddev, threadId);
	}
#endif

	{
	register ROBOT_INFO *	robotInfo;

	robotInfo = &RobotInfo[MUSICIAN_DRUMS];
	for (;;)
	{
		set_expression(robotInfo, 127);
		if (robotInfo->Musician == MUSICIAN_SOLO)
		{
			set_vol_boost(robotInfo, 0, threadId);
			break;
		}
		robotInfo++;
	}
	}

	clear_banksel();

	return guimask | CTLMASK_VOLBOOST;
}





/******************** lockTempo() ********************
 * Arbitrates thread access to changing tempo.
 */

static unsigned char TempoLock = 0;

unsigned char lockTempo(register unsigned char threadId)
{
	return __atomic_or_fetch(&TempoLock, threadId, __ATOMIC_RELAXED);
}

void unlockTempo(register unsigned char threadId)
{
	__atomic_and_fetch(&TempoLock, ~threadId, __ATOMIC_RELAXED);
}

/******************** set_bpm() *********************
 * Sets micro PPQN from specified BPM. 0 queries the
 * current tempo.
 *
 * Note: Caller should lockTempo()
 */

unsigned char set_bpm(register unsigned char tempo)
{
	if (tempo)
	{
		if (TempoBPM != tempo) PrevTempoBPM = TempoBPM;
		TempoBPM = tempo;

		// Update tempo for beat play thread
		set_PPQN(tempo);

#ifndef NO_MIDI_IN_SUPPORT
		cancel_midi_taptempo();
#endif
	}

	return TempoBPM;
}




/********************* set_PPQN() *********************
 * Sets the "milliseconds per seq tick" based upon tempo
 * in BPM.
 */

void set_PPQN(register unsigned char bpm)
{
	// Cancel any ritard/accel in progress
	PlayFlags &= ~(PLAYFLAG_RITARD|PLAYFLAG_ACCEL);

	MsecsPerTick = 60000000/((uint32_t)bpm * (PPQN_VALUE * 1000));
}



unsigned char get_prev_bpm(void)
{
	return PrevTempoBPM;
}




void set_ritard_or_accel(register unsigned char flag, register unsigned char duration)
{
#ifndef NO_MIDICLOCK_IN
	if (ClockId < 0xFE)
#endif
	{
		TempoChangeDuration = duration;

		duration = PlayFlags & ~(PLAYFLAG_RITARD|PLAYFLAG_ACCEL);
		if (flag)
		{
			flag |= PLAYFLAG_ACCEL;
			if ((PlayFlags & flag) != flag) goto set;
		}
		else if (PlayFlags & PLAYFLAG_ACCEL)
		{
set:		TempoChangeSpeed = 1;
			PlayFlags = flag | duration;
		}
	}
}





/**************** signalBeatThread() ****************
 * Called by MIDI In or Main thread to signal Beat
 * Playback thread to wake up and start play.
 */

void signalBeatThread(register unsigned char threadId)
{
	if (PlayThreadHandle)
	{
		// Mute any lingering chord accomp, but don't clear any pending chord
		if (PlayFlags & PLAYFLAG_CHORDSOUND) stopAllVoices(threadId, 14);

		// Clear flags
		PlayFlags = 0;

		// Signal beat thread to wake up
		pthread_mutex_lock(&PlayMutex);
		pthread_cond_signal(&PlayCondition);
		pthread_mutex_unlock(&PlayMutex);
	}
}





/********************** stopAllVoices() ********************
 * Mutes any playing bass/gtr/pad notes.
 */

static void stopAllVoices(register unsigned char threadId, register unsigned char mutespeed)
{
	fadePadVoices(mutespeed, threadId);
	stopGtrString(0, threadId);
	stopAllBassNotes(threadId);
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
	stopAllDrumNotes(threadId);
#endif
	PlayFlags &= ~PLAYFLAG_CHORDSOUND;
}





/******************** clearChord() *******************
 * Initializes variables associated with chord play,
 * to indicate user is not playing/holding a chord.
 *
 * flag =	0 means don't cutoff any currently sounding
 * 			chord. Just mark that no chord has yet been
 * 			established. 0x100 means cutoff any sounding chord,
 * 			and indicate no chord. 0x300 is the same as 0x100, but
 * 			also unhighlight any key on the graphical piano.
 *
 * 			OR'd with threadId (GUITHREADID, BEATTHREADID, etc)
 */

uint32_t clearChord(register uint32_t flag)
{
	register uint32_t			guimask;

	guimask = CTLMASK_NONE;
	if (flag & 0x300)
	{
		if (PlayFlags & PLAYFLAG_CHORDSOUND) stopAllVoices(flag & 0xff, 80);

#ifndef BB_NO_GUI
		if (flag & 0x200) guimask = lightPianoKey(0xFF);
#endif
	}

	// Init to no chord playing
	memset(&NextChordNotes[0], 0, sizeof(NextChordNotes));
	NextNoteAddMask = NextNumNotes = ChordChangedCnt = ChordPlayCnt = 0;
	Scale = NextScale = 0;

	return guimask;
}





/***************** initBeatThread() ******************
 * Launches a separate thread that times out each
 * drum/bass/guitar accompaniment event, and flags the
 * audio thread to play the event. We call this the
 * "Play Beat" thread.
 */

void initBeatThread(void)
{
	BeatInPlay = INPLAY_STOPPED;
	clearChord(0|GUITHREADID);

#ifndef BB_NO_GUI

	if (!getStyleCategory(0)) goto none;

	// Start up a background thread to play accomp
	if (pthread_create(&PlayThreadHandle, 0, playBeatThread, 0))
	{
		show_msgbox("Can't create beat play thread");
none:	PlayThreadHandle = 0;
	}
	else
		pthread_detach(PlayThreadHandle);
#else
	if (getStyleCategory(0))
	{
		PlayThreadHandle = 1;
		playBeatThread(0);
	}
#endif
}





/******************** endBeatThread() *********************
 * Terminates the "beat play" thread and frees resources.
 */

void endBeatThread(void)
{
#ifndef BB_NO_GUI
	register pthread_t	handle;

	if ((handle = PlayThreadHandle))
	{
		void *	status;

		// Alert beat thread to abruptly abort
		PlayThreadHandle = 0;
		pthread_mutex_lock(&PlayMutex);
		pthread_cond_signal(&PlayCondition);
		pthread_mutex_unlock(&PlayMutex);

		// Wait for playBeatThread() to terminate. It should do that
		// when it detects PlayThreadHandle = 0
		pthread_join(handle, &status);
	}
#else
	PlayThreadHandle = 0;
#endif

	pthread_cond_destroy(&PlayCondition);
	pthread_mutex_destroy(&PlayMutex);
}






/***************** setTranspose() ******************
 * Sets transpose amount += 5 half steps where 0 =
 * -5, 5 = 0, 10 = +5.
 *
 * amt = 0xFF queries transpose amt in range 0 to
 * 10. 0xFE queries in range -5 to 5.
 */

unsigned char setTranspose(register unsigned char amt, register unsigned char threadId)
{
	if (amt <= 10)
	{
		allNotesOff(threadId);
		Transpose = (char)amt - 5;
	}

	if (amt == 0xFE) return Transpose;
	return (unsigned char)(Transpose + 5);
}

unsigned char setConfigTranspose(register unsigned char amt)
{
	if (amt <= 10)
		ConfigTranspose = (char)amt - 5;
	return (unsigned char)(ConfigTranspose + 5);
}




#if 0
/***************** setMidiSendChan() ******************
 * Sets MIDI chan to transmit upon.
 * Called by Main thread.
 *
 * roboNum = 0 for drums, 1 bass, 2 gtr, 3 pad, 4 solo
 */

unsigned char setMidiSendChan(register uint32_t roboNum, register unsigned char chan)
{
	if (chan < 16) RobotInfo[roboNum].MidiChan = chan;
	return RobotInfo[roboNum].MidiChan;
}
#endif



#ifndef BB_NO_GUI

/********************* saveAccompConfig() *******************
 * Called by saveConfigOther() to save app-specific data to
 * the config file.
 *
 * buffer =		MAX_PATH size buffer to format data in.
 *
 * RETURN: Ptr to end of bytes formatted.
 */

unsigned char * saveAccompConfig(register unsigned char * buffer)
{
#ifndef NO_MIDI_IN_SUPPORT
	if (MasterMidiChan != 16)
	{
		*buffer++ = CONFIGKEY_MASTERCHAN;
		*buffer++ = MasterMidiChan;
	}
	if (SplitPoint != 56)
	{
		*buffer++ = CONFIGKEY_SPLIT;
		*buffer++ = SplitPoint;
	}
	if (CmdSwitchNote < 128)
	{
		*buffer++ = CONFIGKEY_CMDSPLIT;
		*buffer++ = CmdSwitchNote;
	}
	if (BassOct != 28)
	{
		*buffer++ = CONFIGKEY_BASSOCT;
		*buffer++ = BassOct;
	}
	if (VelCurve)
	{
		*buffer++ = CONFIGKEY_VELCURVE;
		*buffer++ = VelCurve;
	}
#endif
	{
	register unsigned char	i;

	i=0;
	do
	{
		if (RobotInfo[i].MidiChan != MidiChansDef[i])
		{
			*buffer++ = CONFIGKEY_CHAN + i;
			*buffer++ = RobotInfo[i].MidiChan;
		}
	} while (++i <= MUSICIAN_SOLO);
	}
	if (ConfigTranspose)
	{
		*buffer++ = CONFIGKEY_TRANSPOSE;
		*buffer++ = ConfigTranspose;
	}
	if (ChordBoundary != 24*2)
	{
		*buffer++ = CONFIGKEY_CHORDBOUND;
		*buffer++ = ChordBoundary;
	}

	if (!(AppFlags & (APPFLAG_2KEY|APPFLAG_1FINGER)))
	{
		if (Sensitivity != 1)
		{
			*buffer++ = CONFIGKEY_SENSITIVITY;
			*buffer++ = Sensitivity;
		}
		if (ChordTrigger != 0x90)
		{
			*buffer++ = CONFIGKEY_DRUMTRIGGER;
			*buffer++ = ChordTrigger;
		}
	}
	return buffer;
}

#endif

/********************* loadAccompConfig() *******************
 * Called by loadConfigOther() to load app-specific data from the
 * config file.
 *
 * ptr =		Data to parse.
 * len =		# of bytes.
 *
 * RETURN: # of bytes parsed, 0 if unknown opcode, -1 if truncated.
 */

int loadAccompConfig(register unsigned char * ptr, register unsigned long len)
{
	if (ptr[0] >= CONFIGKEY_CHAN && ptr[0] <= CONFIGKEY_CHAN + MUSICIAN_SOLO)
	{
		RobotInfo[ptr[0] - CONFIGKEY_CHAN].MidiChan = ptr[1];
ret1:	return 1;
	}

	switch (*ptr++)
	{
		case CONFIGKEY_MASTERCHAN:
		{
#ifndef NO_MIDI_IN_SUPPORT
			MasterMidiChan = ptr[0];
#endif
			goto ret1;
		}
		case CONFIGKEY_SPLIT:
#ifndef NO_MIDI_IN_SUPPORT
			SplitPoint = ptr[0];
#endif
			goto ret1;
		case CONFIGKEY_CMDSPLIT:
#ifndef NO_MIDI_IN_SUPPORT
			CmdSwitchNote = ptr[0];
#endif
			goto ret1;
		case CONFIGKEY_VELCURVE:
#ifndef NO_MIDI_IN_SUPPORT
			VelCurve = ptr[0];
#endif
			goto ret1;
		case CONFIGKEY_CHORDBOUND:
			ChordBoundary = ptr[0];
			goto ret1;
		case CONFIGKEY_TRANSPOSE:
			ConfigTranspose = Transpose = ptr[0];
			goto ret1;
		case CONFIGKEY_BASSOCT:
#ifndef NO_MIDI_IN_SUPPORT
			BassOct = ptr[0];
#endif
			goto ret1;
		case CONFIGKEY_SENSITIVITY:
			Sensitivity = ptr[0];
			goto ret1;
		case CONFIGKEY_DRUMTRIGGER:
			ChordTrigger = ptr[0];
			goto ret1;
	}

	return 0;
}
