// BackupBand for Linux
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
#include "StyleData.h"
#include "Setup.h"
#include "Robots.h"
#include "AccompSeq.h"
#include "AudioPlay.h"
#include "SongSheet.h"
#include "FileLoad.h"
#ifndef O_NOATIME
#define O_NOATIME        01000000
#endif


#pragma pack(1)

typedef struct {
	STYLE_VARIATION *		Ptns[NUM_OF_VARIATIONS  * NUM_OF_ROBOTS];		// Drums, Bass, Gtr, Pad
	unsigned char			StyleFlags;
	unsigned char			Pgms[NUM_OF_ROBOTS];
	unsigned char			Tempo;
	char						Name[1];
} STYLE;

struct STYLEHEAD {
	struct STYLEHEAD *	Next;
	STYLE						Style;
};

typedef struct _STYLE_CAT {
	struct _STYLE_CAT *	Next;
	struct STYLEHEAD *	Styles;
	char						Name[1];
} STYLE_CAT;

typedef struct {
	STYLE_VARIATION *		CurrentVariation;
	const char *			CurrentChainPtr;
	const unsigned char *CurrentMeasurePtr;
	const unsigned char *CurrentEventPtr;		// Points to current playing event
} PTN_CHAIN;

#pragma pack()

// STYLE->StyleFlags
#define STYLEFLAG_RITARD			0x01

/* =============================== Guitar Variation ================================

 "Flags" are GTRFLAG bit flags that describe the variation.

 The next bytes are the ptn chain. The first byte is a count of how many measures
 are in the chain (including the count), followed by a ptn # for each measure. For example:
 3+1, 9, 1, 7
 means there are 3 measures. Ptn #9 plays for the first meas, then ptn #1, then #3.
 This repeats indefinitely until the user changes to another style, or ends play
 (at which time an end variation is played). If a byte is negative, then it is a Repeat
 Marker. A Repeat Marker indicates how many Chains backward to jump in order to repeat
 the section (ie, it's a negative offset to the Chain that begins the section.)

 After the ptn chain are the ptns. Each ptn is one full measure's worth of
 events (except for the first ptn (#0) which may be the latter half of a measure).
 All of the ptns for a guitar variation are stored in one array.

 For each ptn:
 The first byte is a count of how many more bytes are in the ptn (including this
 count byte). The remaining bytes are the events. Each event starts with a Timing
 byte referenced in 24 PPQN.

 The next byte is either the scale step #, or string #, or special (non-note) event.
 I call this the "note specification" byte. If top nibble has only bit 4 set
 (NON_NOTE), then this is a special event. If bit #7 set (SCALESTEP), then low nibble
 is an index into Scale[], and an octave #. If bit #7 clear (STRINGNUM), then low
 nibble is a string # of 1 (highest) to 6 (lowest), or 7 for all strings downstroke,
 8 for all strings upstroke, 9 for highest strings downstroke, 10 for highest strings
 upstroke, 13 for root+fifth Power chord, or 15 for root+sixth Power chord.

 For a note-on event, there follows a velocity byte.

 The last event in the ptn is the measure end event. It has only a Timing byte =
 PPQN in 1 measure.

 Bit assignment:

 NOTE ON
 7         |  6     |   5    |   4  3        |   2 1 0        |  7         | 6 5 4 3 2 1
 flag =     Bend +   OFF flag=     Octave         Step #      | Hammer-On    Velocity
 SCALESTEP   flag       0      0 (low) to 3    0 (root) to 6  |  flag

 7         |  6     |   5    |   4        |   3 2 1 0         |   7       | 6 5 4 3 2 1
 flag =     Bend +   Bend -   Non-Note        String #        | Hammer-On    Velocity
 STRINGNUM   flag     flag     flag=0         1 to 6          |  flag
                                              7 down chord
                                              8 up chord
                                              9 down chord 2
                                              10 up chord 2
															 13 Power 5th
															 15 Power 6th

 NOTE OFF
 7         |  6     |   5    |   4  3        |   2 1 0
 flag =     Bend +   OFF flag=    Octave         Step #
 SCALESTEP  flag			1	    0 (low) to 3    0 (root) to 6

 7         |  6     |   5    |   4        |   3 2 1 0
 flag =     flag=1   flag=1    Unused        String #
 STRINGNUM        			    					1 to 6
															 0 all notes off


 ARTICULATION CHANGE EVENT
  7  6  5  4        |   3 2 1 0         |   7 6 5 4 3 2 1
 Special ID = 1         Cmd = 0			0 = normal, 1=muted, 2=harmonic, 3=chord chunk

 EFFECTS ON-OFF EVENT

*/

/* =============================== Bass Variation ================================
 All of the ptns for a bass Variation are stored in one array, like with the guitar,
 but with the following differences:

 A ptn event byte is the scale step # and velocity. If 0, a Note Off event. The
 high nibble is velocity offset from 90. Low 3 bits is an index into Scale[].
 If bit 3 set, subtract an octave.

 NOTE ON
 7         |  6     |   5    |   4      |  3      |   2 1 0        |  7 6 5 4 3 2 1
 flag = 0   Bend +   Bend -     Oct +      Oct -		Step #       |   Velocity
			    flag     flag     flag			flag		0 (root) to 6   |

 NOTE OFF
  7         |  6 5 4    | 3 2 1 0
 flag = 1      Cmd = 0    Data = 0

 ARTICULATION CHANGE EVENT
  7          | 6 5 4    | 3 2 1 0
  Flag = 1		Cmd = 1		0=normal
									1=muted
									2=slap
									3=pop

 */

// =============================== Drum Variation ================================
//
// Chains[] is an array of bytes that represent which ptns to play in ascending order.
// Each byte, if a positive number, is the ptn # to be played. I refer to such a byte as a
// "Pattern Chain". If a byte is OR'ed with 0x80, then it indicates a fill measure should
// be substituted.
//
// NOTES: A variation is limited to 128 ptns (ie, ptn # 0 to 127).
//
// A loop is limited to encompassing 127 chains.
//
// All of the ptns for a variation are stored in one array. The first byte indicates
// how many more bytes are in the ptn (including this count byte). The remaining
// bytes are the events. Each event starts with a Timing byte referenced in 24
// PPQN. The next byte is the note #. The next byte is the note velocity. Only Note
// On events are stored for drums. The last event in the ptn is the EOT event. It
// has only a Timing byte. For any event, if the high bit of velocity is set, this
// means to lessen the initial attack on the note (by skipping beginning samples).
// Any fill ptns must be at the end of the array, and any end ptn must be last in
// the array.


/* =============================== Styles ================================
 A style is loaded into a STYLE struct where:

Ptns[] points to the "Intro", "Verse", "Chorus", "Bridge", and "End" style variations for drums, followed
by the "Intro", "Verse", "Chorus", "Bridge", and "End" style variations for bass, then the 5 guitar
variations, and finally the 5 pad variations.

Pgms[] are the Program Change number to select this style's kit, bass, guitar, and pad instruments.

Tempo is default BPM.

Name[] is the style's nul-terminated name.

On disk, a style is stored in a text file. Each line starts with a keyword, followed by its properties.

A style's name is taken from its filename. An underscore is replaced with a line break when displayed.

The CAT line must be included. CAT is followed by the name of the category under which the style is displayed.

The DRUM line is optional. It is followed by the program number of the drumkit, and then the names of the drum Verse, Chorus, Bridge, Intro, and End variations, in that order. Each name is separated by a comma. If a name is "/", then a default name is used consisting of the style name with a "V", "C", "B", "I", or "E" appended for the 5 possible variations. If the program number is omitted, defaults to standard (0).

The BASS line is optional. It is followed by the program number of the bass patch, and then the names of the bass Verse, Chorus, Bridge, Intro, and End variations, as per the DRUM line. If the program number is omitted, defaults to picked bass (0).

The GTR line is optional. It is followed by the program number of the guitar patch, and then the names of the bass Verse, Chorus, Bridge, Intro, and End variations, as per the DRUM line. If the program number is omitted, defaults to clean electric (0).

The BPM line is optional. It is followed by the default tempo. If omitted, tempo = 120.

The TIME line is optional. It is followed by the time sig, for example 7/8. If omitted, time = 4/4.

The PROP line is optional. It is followed by any of RITARD.
*/

// Linked lists of allocated STYLE_VARIATIONs for drums, bass, gtr, and pad
static struct VARIATION_HEAD *	VariationLists[NUM_OF_ROBOTS];

// Currently selected style category
static STYLE_CAT *					CurrentCategory;
static STYLE_CAT *					PrevCategory;
static STYLE_CAT *					Categories;

// Currently selected style
static STYLE *							CurrentStyle;
static STYLE *							PrevStyle;
static STYLE *							PlayCurrentStyle;

// Currently playing Drum/Bass/Gtr/Pad variations
static PTN_CHAIN 						PlayEvents[NUM_OF_ROBOTS];

// A 2 byte (infinite repeat) chain for Bass, Guitar, and Pad robots
static char								PlayPtnNum[2 * (NUM_OF_ROBOTS - 1)] = {0, -1};

static const unsigned char		DefaultDrumEnding[] = {1,	// NumPtns
0,			// NumFills
1+1, 0, // chain
10+1,
0, 38, 115,
0, 36, 108,
0, 49, 100,
4*PPQN_VALUE};
static const unsigned char		DefaultBassEnding[] = {1,	// NumPtns
0,			// Flags
1+1, 0, // chain
4+1,
0, 0, 106,
0xFF};
static const unsigned char		DefaultGtrEnding[] = {1,	// NumPtns
0,			// Flags
1+1, 0, // chain
4+1,
0, 7, 72,
0xFF};

// For rotating fills
static unsigned char		PlayFillPtnNum[5];

// Current variation. 0=Verse,1=Chorus,2=Bridge,3=Intro,4=End
static unsigned char		VariationNum[2];

// 1 or -1
static char					CycleVariation;

// Alternating crash cymbal
static unsigned char		PrevCrashCymbal;

static const unsigned char SilentEvt = 0xff;





/************* getMeasureTime() *******************
 * Called by beat play thread to get the time length
 * of the current measure.
 */

unsigned char getMeasureTime(void)
{
	register const STYLE_VARIATION *		variation;
	register unsigned char					time;

	time = 4 * PPQN_VALUE;
	if ((variation = PlayEvents[MUSICIAN_DRUMS].CurrentVariation))
	{
		register const unsigned char *	evtptr;

		evtptr = PlayEvents[MUSICIAN_DRUMS].CurrentMeasurePtr;
		time = *(evtptr + *evtptr - 1);
	}

	return time;
}





/************* isStyleQueued() *******************
 * Called by beat play thread to check whether the
 * style it has queued is the same as the currently
 * selected style.
 */

int isStyleQueued(void)
{
	return (PlayCurrentStyle == CurrentStyle);
}





/********************* queueAccompEnd() *******************
 * Queues the bass/gtr/pad end variations.
 *
 * Called by Beat Play thread.
 */

static void queueAccompEnd(void)
{
	register PTN_CHAIN *				current;
	register uint32_t					musician;

	// Start with Bass robot
	musician = MUSICIAN_PAD;
	current = &PlayEvents[MUSICIAN_PAD];

	do
	{
		register STYLE_VARIATION *		variation;

		// Does the current style have an end variation for this robot?
		variation = PlayCurrentStyle->Ptns[VARIATION_ENDING];
		if (!variation)
		{
			// No. Does the current variation specify using a default ending (or has no ptns)?
			if ((variation = current->CurrentVariation) && !(variation->Flags & VARFLAG_DEFAULT_END))
			{
				register char *	data;

				// No. Use the last ptn in current variation. Create a phony chain for it
				data = &PlayPtnNum[(musician - MUSICIAN_BASS) * 2];
				*data++ = variation->NumPtns - 1;
				*data = -1;
				current->CurrentChainPtr = data;
				goto next;
			}

			// Use default ending ptn
			switch (musician)
			{
				case MUSICIAN_BASS:
				{
					variation = (STYLE_VARIATION *)&DefaultBassEnding[0];
					break;
				}

				case MUSICIAN_GTR:
				{
					variation = (STYLE_VARIATION *)&DefaultGtrEnding[0];
					break;
				}

				case MUSICIAN_PAD:
//					variation = (STYLE_VARIATION *)&DefaultPadEnding[0];
					variation = 0;
					goto next2;
			}
		}

		current->CurrentChainPtr = (char *)&variation->Chains[0];
next2:
		current->CurrentVariation = variation;
next:
		// Next robot
		--current;
	} while (--musician);
}





/********************* queueDrumEnd() *******************
 * Queues the drum end variation.
 *
 * Called by Beat Play thread.
 */

static void queueDrumEnd(void)
{
	register STYLE_VARIATION *		variation;

	// Is there an end variation?
	variation = PlayCurrentStyle->Ptns[VARIATION_ENDING];
	if (!variation)
	{
		// No. Use the last ptn in current variation if marked as an ending.
		// Otherwise use DefaultDrumEnding

		// Tell beat thread to stop play immediately after the final drum stroke of this 1 meas
		PlayFlags |= PLAYFLAG_FINAL_PTN;

		variation = PlayEvents[MUSICIAN_DRUMS].CurrentVariation;
		if (!variation || (variation->NumFills & VARFLAG_DEFAULT_END))
			variation = (STYLE_VARIATION *)&DefaultDrumEnding[0];
		else
		{
			// Don't need PlayFillPtnNum[] during ending, so use it to create
			// a temp ending chain for our contrived end variation
			PlayEvents[MUSICIAN_DRUMS].CurrentChainPtr = (char *)&PlayFillPtnNum[4];
			PlayFillPtnNum[4] = variation->NumPtns - 1;
			PlayEvents[MUSICIAN_DRUMS].CurrentVariation = variation;
			goto done;
		}
	}

	if ((PlayEvents[MUSICIAN_DRUMS].CurrentVariation = variation))
		PlayEvents[MUSICIAN_DRUMS].CurrentChainPtr = (char *)&variation->Chains[0];
done:
	// Display "Ending..." in the play btn
	VariationNum[VARIATION_INPLAY] = VariationNum[VARIATION_USER] = VARIATION_ENDING;
}





uint32_t queueEndVariation(register unsigned char variationNum)
{
	queueDrumEnd();
	queueAccompEnd();
	return (CTLMASK_VARIATION | CTLMASK_PLAY);
}





/********************* setDrumEvtPtr() *******************
 * Sets PlayEvents[MUSICIAN_DRUMS].CurrentEventPtr to point
 * to the first drum event in the specified ptn.
 *
 * Called by Beat Play thread.
 */

static void setDrumEvtPtr(register unsigned char ptnnum)
{
	register const STYLE_VARIATION *		variation;
	register const unsigned char *		evtptr;

	if ((variation = PlayEvents[MUSICIAN_DRUMS].CurrentVariation))
	{
#ifndef NDEBUG
		if (ptnnum >= variation->NumPtns)
		{
			printf("The drumbeat is improperly formatted: %d\r\n", (char)ptnnum);
			ptnnum = 0;
		}
#endif

		// Start with ptn chain
		evtptr = &variation->NumChains;

		do
		{
			// Skip to next ptn. First time, skip over chain
			evtptr += *evtptr;

		// Is this the desired ptn?
		} while (ptnnum--);

		// Skip size of Drum Pattern
		PlayEvents[MUSICIAN_DRUMS].CurrentMeasurePtr = evtptr++;
		PlayEvents[MUSICIAN_DRUMS].CurrentEventPtr = evtptr;
	}
}





/***************** queueDrumFill() ****************
 * Queues the next drum fill.
 *
 * Called by Beat Play thread.
 *
 * RETURNS: 1 if there's a fill. 0 if not.
 */

static unsigned char queueDrumFill(void)
{
	register const STYLE_VARIATION *	variation;
	register char 							ptnNum, totalPtns;
	register unsigned char 				numFills;

	PlayFlags &= ~(PLAYFLAG_FILLPLAY|PLAYFLAG_FILLDONE);

	variation = PlayEvents[MUSICIAN_DRUMS].CurrentVariation;
	if (variation && (numFills = (variation->NumFills & ~VARFLAG_DEFAULT_END)))
	{
		register char *					fillPtr;

		fillPtr = (char *)&PlayFillPtnNum[(variation == PlayCurrentStyle->Ptns[VARIATION_VERSE] ? VARIATION_VERSE : VariationNum[VARIATION_INPLAY])];

		// Rotate to next fill
		ptnNum = *fillPtr - 1;

		// Rollover if needed
		totalPtns = (char)(variation->NumPtns - ((variation->NumFills & VARFLAG_DEFAULT_END) ? 0 : 1));
		if (ptnNum < totalPtns - numFills) ptnNum = totalPtns - 1;
		*fillPtr = ptnNum;

		// Queue first drum fill evt for caller
		setDrumEvtPtr(ptnNum);

		return 1;
	}

	return 0;
}





void unlockFullStyle(register unsigned char threadId)
{
	unlockVariation(threadId);
	unlockStyle(threadId);
}

unsigned char lockFullStyle(register unsigned char threadId)
{
	if (lockStyle(threadId) == threadId)
	{
		if (lockVariation(threadId) == threadId)
			return threadId;
		unlockVariation(threadId);
	}
	unlockStyle(threadId);
	return 0;
}





static uint32_t queueVariation(register unsigned char, register unsigned char);

/***************** queueNextDrumMeas() ****************
 * Queues the next drum measure.
 *
 * Called by Beat Play thread at the end of each measure.
 *
 * RETURNS: CTLMASK_NONE if no window redraw needed, or a
 * mask of which ctls need redrawing.
 *
 * Caller must ensure that main window is redrawn if needed.
 */

#ifndef NO_SONGSHEET_SUPPORT
uint32_t queueNextDrumMeas(STYLEPARAMS * params)
#else
uint32_t queueNextDrumMeas(void)
#endif
{
	register STYLE *				style;
	register unsigned char		variationNum;
	register uint32_t				refresh;

	refresh = CTLMASK_NONE;
	variationNum = VARIATION_VERSE;
	style = 0;

	if (lockFullStyle(BEATTHREADID) == BEATTHREADID)
	{
#ifndef NO_SONGSHEET_SUPPORT
		if (params)
		{
			if ((variationNum = params->Variation) || params->Style)
			{
				// Songsheet wants drum fill?
				if (variationNum == 0xFF)
				{
					PlayFlags |= PLAYFLAG_FILLPLAY;
					variationNum = VARIATION_VERSE;
				}
				else
				{
					// Songsheet specified variation on this measure?
					variationNum &= ~0x80;
					if (VariationNum[VARIATION_INPLAY] != variationNum && isVariation(variationNum, params->Style))
					{
						if (params->Style) VariationNum[VARIATION_INPLAY] = variationNum;
						variationNum |= 0x80;

						// SongSheet explictly issues fills (above). So we don't insert an implicit
						// one below on a style/variation change
						PlayFlags |= PLAYFLAG_FILLDONE;
					}
					else
						variationNum = VARIATION_VERSE;

					// Songsheet specified style on this measure? Not already the current style?
					if ((refresh = song_set_style(params->Style)))
					{
						PlayFlags |= PLAYFLAG_FILLDONE;
						style = params->Style;
					}
				}

				goto unl;
			}
		}

#endif
		// Retrieve any updated Style/Variation change as set by enduser or
		// MIDI message - not by the SongSheet. The SongSheet's choice overwrites
		// this
		variationNum = (VariationNum[VARIATION_INPLAY] == VariationNum[VARIATION_USER] ? VARIATION_VERSE : VariationNum[VARIATION_USER]);
		if (PlayCurrentStyle != CurrentStyle)
		{
			if (variationNum) VariationNum[VARIATION_INPLAY] = variationNum & ~0x80;
			style = CurrentStyle;
		}
	}
#ifndef NO_SONGSHEET_SUPPORT
unl:
#endif

	unlockFullStyle(BEATTHREADID);

	// Style/variation changed?
	if (style || variationNum)
	{
		// If we haven't played a fill yet (FILLDONE = 0), then
		// do that first before we change the style/variation. Otherwise
		// if FILLDONE=1, we either just finished a queueDrumFill() fill,
		// or the caller doesn't want the fill -- so change the style/variation now
		if ((PlayFlags & PLAYFLAG_FILLDONE) || !queueDrumFill())
		{
			// Style change? Resolve it now (after the fill). Note: variation is
			// also updated by update_play_style() if user changed it
			if (style)
			{
				refresh |= update_play_style(style, BEATTHREADID);
				goto out;
			}

			// Variation change. Resolve it
			variationNum &= ~0x80;
			goto next;
		}

		// We queued a fill, so set PLAYFLAG_FILLDONE. We don't change the style/variation
		// yet, because the fill is from the style/variation that's going to be replaced
		// The next time here, that fill will be done, and then we queue the new variation/style
		PlayFlags |= PLAYFLAG_FILLDONE;
		goto out;
	}

	{
	register STYLE_VARIATION *	variation;

	// If FILLPLAY = 1, then caller wants a fill without any change to style/variation
	if ((variation = PlayEvents[MUSICIAN_DRUMS].CurrentVariation) && (!(PlayFlags & PLAYFLAG_FILLPLAY) || !queueDrumFill()))
	{
		// Retrieve currently playing drum ptn
		variationNum = VariationNum[VARIATION_INPLAY];

#ifndef NO_SONGSHEET_SUPPORT
		if (params)
		{
			if (variation && PlayEvents[MUSICIAN_DRUMS].CurrentChainPtr >= (char *)&variation->Chains[variation->NumChains - 1]) goto next;
		}
		else
#endif
		// User wants to stop?
		if ((PlayFlags & PLAYFLAG_STOP) &&

			// Are we playing an End variation?
			variationNum != VARIATION_ENDING)
		{
			// If a ritard is programmed for this style, initiate it
			if (PlayCurrentStyle->StyleFlags & STYLEFLAG_RITARD) set_ritard_or_accel(PLAYFLAG_RITARD, 96);

			// First we have to queue bass/gtr/pad/drums end variations and then
			// play them so the bass/gtr/pad/drums have a musically asthetic ending
			refresh |= queueEndVariation(VARIATION_ENDING);
			goto setv;
		}

		// If at the chain end, queue next variation, except if playing End variation (which
		// plays once, then stops)
		if (variation && PlayEvents[MUSICIAN_DRUMS].CurrentChainPtr >= (char *)&variation->NumChains + variation->NumChains)
		{
			PlayEvents[MUSICIAN_DRUMS].CurrentChainPtr = (char *)&variation->Chains[0];

			// If we just finished the Intro, automatically cycle to the Verse
			if (variationNum >= VARIATION_INTRO)
			{
				if (variationNum == VARIATION_ENDING)
				{
					// We just hit the very end. Signal beat thread to stop play and
					// go back to sleep
					PlayFlags |= PLAYFLAG_FINAL_PTN;
					refresh = 0;
					goto out;
				}

				goto verse;
			}

			// Cycle to next variation, or repeat current variation if user turn off auto-cycle
			if (!(TempFlags & APPFLAG3_NOVARCYCLE))
			{
				if (CycleVariation)
				{
					variationNum += CycleVariation;

					// If we just cycled past the Verse, cycle forwards to chorus
					if (variationNum == -1)
					{
						CycleVariation = 1;
						goto chorus;
					}

					// If we just cycled past the Bridge, cycle backwards to chorus
					if (variationNum > VARIATION_BRIDGE)
					{
						CycleVariation = -1;
chorus:				variationNum = VARIATION_CHORUS;
					}

					if (!isVariation(variationNum, style))
verse:				variationNum = VARIATION_VERSE;
				}

next:			refresh |= queueVariation(variationNum, BEATTHREADID);
			}
		}
setv:
		// Is next chain a fill marker? If so, queue a fill. Otherwise queue the meas. Note: A
		// songsheet explicitly issues a fill, so we don't add an implicit one here. Also, if
		// autocycle is off, it's assumed the user will expicitly trigger fills (by clicking a
		// variation button, or issuing a Fill command)
		variationNum = *PlayEvents[MUSICIAN_DRUMS].CurrentChainPtr++;
		if (
#ifndef NO_SONGSHEET_SUPPORT
			params ||
#endif
			(TempFlags & APPFLAG3_NOVARCYCLE))
		{
			variationNum &= ~0x80;
		}
		if (!(variationNum & 0x80) || !queueDrumFill())
			setDrumEvtPtr(variationNum & ~0x80);
	}
	}

out:
	return refresh;
}





/***************** queueVariation() ****************
 * Queues the next drum/bass/gtr variation.
 *
 * Called by Beat Play thread.
 * Also called by main/midi threads when play is stopped.
 *
 * Not used for End variation. Use queueDrumEnd() and
 * queueAccompEnd().
 *
 * RETURNS: CTLMASK_NONE if no variation change.
 *
 * Caller must ensure that main window is redrawn if
 * needed.
 */

static uint32_t queueVariation(register unsigned char variationNum, register unsigned char threadId)
{
//if (variationNum > VARIATION_INTRO) printf("bad !!!\n");

	// Get the drums/bass/gtr/pad variations
	{
	STYLE_VARIATION **			variation;
	register PTN_CHAIN *			current;

	variation = &PlayCurrentStyle->Ptns[MUSICIAN_PAD * NUM_OF_VARIATIONS];
	current = &PlayEvents[MUSICIAN_PAD];
	do
	{
		register STYLE_VARIATION *	ptn;

		ptn = variation[variationNum];

		// Use Verse if requested variation not supplied
		if (!ptn)
		{
			ptn = variation[VARIATION_VERSE];
			if (ptn)
			{
				// If we're about to play the intro, but there's no
				// intro variation, do last 4 meas of verse
				if (variationNum >= VARIATION_INTRO)
				{
					register char	tempnum;

					tempnum = (char)ptn->NumChains - 1;
					if (tempnum >= 4) tempnum -= 4;
					else tempnum = 0;
					current->CurrentChainPtr = (char *)&ptn->Chains[(unsigned char)tempnum];
					current->CurrentVariation = ptn;
					goto useVerse;
				}

				if (current == &PlayEvents[MUSICIAN_DRUMS])
				{
					// Light up the GUI "Verse" btn
					variationNum = VARIATION_VERSE;
				}
			}
		}

		if (ptn)
		{
useVerse:
			if (ptn != current->CurrentVariation)
			{
				// Reset beat to play from start (ie, set CurrentChainPtr to point to first Chain byte)
				current->CurrentChainPtr = (char *)&ptn->Chains[0];
				current->CurrentVariation = ptn;
			}
		}

		variation -= NUM_OF_VARIATIONS;
	} while (--current >= &PlayEvents[0]);
	}

	// Set the gtr patch, only if Setup->Robots->Instruments->Change = "Always" or "Articulations"
	{
	register uint32_t	refresh;

	refresh = CTLMASK_NONE;
#ifndef NO_SONGSHEET_SUPPORT
	if (doesSongsheetWantDefault(CTLMASK_GTRLIST))
#endif
	{
		register unsigned char		pgm;

		pgm = (AppFlags2 & (APPFLAG2_PATCHCHG_MANUAL|APPFLAG2_PATCHCHG_STOPPED));
		if (!pgm ||	pgm == (APPFLAG2_PATCHCHG_MANUAL|APPFLAG2_PATCHCHG_STOPPED))
			refresh |= setInstrumentByNum(&RobotInfo[MUSICIAN_GTR], SETINS_NO_LSB | ((uint32_t)threadId << 24) | ((PlayEvents[MUSICIAN_GTR].CurrentVariation->Flags & 0x0f) << 8) |
			(!pgm ? PlayCurrentStyle->Pgms[MUSICIAN_GTR] : 0xFF));
	}

	// "Jump to variation" finished
	// Fill must have finished playing
	// Ignore any pending stop/ritard cuz user selected a variation
	PlayFlags &= ~(PLAYFLAG_FILLDONE|PLAYFLAG_FILLPLAY|PLAYFLAG_STOP|PLAYFLAG_FINAL_PTN|PLAYFLAG_ACCEL|PLAYFLAG_RITARD);

	// Variation Change done. Sync beat and gui threads as to the playing variation
	VariationNum[VARIATION_USER] = VariationNum[VARIATION_INPLAY] = variationNum;
#ifndef BB_NO_GUI
	setVariationBlink(0, threadId);
#endif
	return refresh | CTLMASK_VARIATION;
	}
}




/********************* update_play_style() *******************
 * Called by Beat Play thread when user has changed the style.
 * Also called by main/midi threads when play is stopped.
 */

uint32_t update_play_style(register void * style, register unsigned char threadId)
{
	register uint32_t	refresh;

	// This new style is now playing or queued/ready
	PlayCurrentStyle = (STYLE *)style;

	// Reset beat to play from start of currently selected variation
	memset(&PlayEvents[0], 0, sizeof(PlayEvents));
	refresh = queueVariation(VariationNum[VARIATION_INPLAY], threadId);

	// Reset fills
	PlayFillPtnNum[0] = PlayFillPtnNum[1] = PlayFillPtnNum[2] = PlayFillPtnNum[3] = PlayFillPtnNum[4] = 0;

	// Queue the first drum evt to play
	setDrumEvtPtr(*PlayEvents[MUSICIAN_DRUMS].CurrentChainPtr++);

	// Queue the first bass/gtr/pad ptn in the chain
	setAccompEvtPtr(0xFF);

 	// If user wants full manual control over setting the robots' instruments, don't automatically set
	// them to the style's assignments now
	if (!(AppFlags2 & APPFLAG2_PATCHCHG_MANUAL))
	{
		// If we're in play, we're going to defer setting the style's assigned Bass and Drum instruments.
		// (Most every ptn will explicitly set the guitar and pad instruments). We won't do that until the
		// first note needs playing. At that time, we'll check if the enduser or a Patch Change event in
		// the style itself has set the instrument. If not, then we'll set the style's default
		//
		// Note : SongSheets do explicit instrument setting if they contain Instrument events
		if (!BeatInPlay || !(AppFlags2 & APPFLAG2_PATCHCHG_STOPPED))
		{
#ifndef NO_SONGSHEET_SUPPORT
			if (doesSongsheetWantDefault(CTLMASK_DRUMLIST))
#endif
				// Set drum kit to this style's kit
				refresh |= setInstrumentByNum(&RobotInfo[MUSICIAN_DRUMS], 0x00808000 | ((uint32_t)threadId << 24) | ((STYLE *)style)->Pgms[MUSICIAN_DRUMS]);

#ifndef NO_SONGSHEET_SUPPORT
			if (doesSongsheetWantDefault(CTLMASK_BASSLIST))
#endif
				refresh |= setInstrumentByNum(&RobotInfo[MUSICIAN_BASS], 0x00808000 | ((uint32_t)threadId << 24) | ((STYLE *)style)->Pgms[MUSICIAN_BASS]);

#ifndef NO_SONGSHEET_SUPPORT
			if (doesSongsheetWantDefault(CTLMASK_GTRLIST))
#endif
				// Bass/Drum don't have articulation's via bank select, but gtr does. Select "normal"
				// articulation (MSB=0) here. queueVariation() may change it later
				refresh |= setInstrumentByNum(&RobotInfo[MUSICIAN_GTR], 0x00800000 | ((uint32_t)threadId << 24) | ((STYLE *)style)->Pgms[MUSICIAN_GTR]);
		}
	}

	return refresh;
}





/********************* setAccompEvtPtr() *******************
 * Sets EvtPtrs[] for Bass, Gtr, and Pad to point to the first
 * event in the next measure.
 *
 * Called by Beat Play thread.
 *
 * clock =		0 to 0xFD queues the current Song Chain to that
 * 				PPQN clock, 0xFE or 0xFF queues next Chain's measure.
 */

void setAccompEvtPtr(unsigned char clock)
{
	register PTN_CHAIN *			current;
	register STYLE_VARIATION *	variation;
	register unsigned char		musician;

	musician = MUSICIAN_BASS;
	current = &PlayEvents[MUSICIAN_BASS];

	do
	{
		register const unsigned char *		evtptr;

		if ((variation = current->CurrentVariation))
		{
			// Caller wants the next full meas?
			if (clock >= 0xFE)
			{
				register unsigned char		tempnum;

				evtptr = (unsigned char *)&variation->NumChains;

				// If at the chain end, reset to start
				if (current->CurrentChainPtr >= (char *)(evtptr + *evtptr - 1)) current->CurrentChainPtr = (char *)(evtptr + 1);

				// Is next chain a Repeat marker? (ie, negative number)
				// If so, loop back to repeat start
				if (*current->CurrentChainPtr < 0) current->CurrentChainPtr += *current->CurrentChainPtr;

				tempnum = *current->CurrentChainPtr++;

#ifndef NDEBUG
				if (tempnum >= variation->NumPtns)
				{
					printf("The %s is improperly formatted: %d\r\n", getMusicianName(musician), tempnum);
					tempnum = 0;
				}
#endif
				do
				{
					// Skip to next ptn. First time, skip over chain
					evtptr += *evtptr;

				// Is this the desired ptn?
				} while (tempnum--);

				// Skip size of Pattern
meas:			current->CurrentMeasurePtr = evtptr++;
			}

			// Partial meas
			else
			{
				if (clock == 2*PPQN_VALUE && (variation->Flags & VARFLAG_HAS_HALFMEAS) && (VariationNum[VARIATION_INPLAY] < VARIATION_ENDING || !(variation->Flags & VARFLAG_DEFAULT_END)))
				{
					// Queue half-measure (ptn #0)
					evtptr = &variation->NumChains;
//					current->CurrentChainPtr = (char *)(evtptr + 1);
					evtptr += *evtptr;
					goto meas;
				}

				evtptr = current->CurrentMeasurePtr;
				if (clock)
				{
					register const unsigned char *	limit;

					limit = evtptr + *evtptr - 1;
					for (;;)
					{
						if (evtptr >= limit) evtptr = &SilentEvt;
						if (*evtptr >= clock) break;
						++evtptr;
						switch (musician)
						{
							case MUSICIAN_BASS:
								if (!(evtptr[0] & BASSEVTFLAG_NOT_ON)) goto skip2;
skip1:						++evtptr;
								break;
							case MUSICIAN_GTR:
								if ((evtptr[0] & GTREVTFLAG_STEPOFFMASK) == GTREVTFLAG_STEPOFF || (evtptr[0] & GTREVTFLAG_STRINGOFFMASK) == GTREVTFLAG_STRINGOFF) goto skip1;
							default:
skip2:						evtptr += 2;
						}
					}
				}
			}
		}

		PlayEvents[musician].CurrentEventPtr = evtptr;
		++current;
	} while (++musician < MUSICIAN_SOLO);
}





unsigned char getStyleDefTempo(void)
{
	return CurrentStyle->Tempo;
}





unsigned char getEventTime(register unsigned char musician)
{
	return *PlayEvents[musician].CurrentEventPtr;
}




unsigned char getStyleDefPgm(register unsigned char musician)
{
	return CurrentStyle->Pgms[musician];
}




void * getPrevStyle(void)
{
	return PrevStyle;
}



/******************** lockStyle() ********************
 * Arbitrates thread access to changing style.
 */

static unsigned char StyleLock = 0;

unsigned char lockStyle(register unsigned char threadId)
{
	return __atomic_or_fetch(&StyleLock, threadId, __ATOMIC_RELAXED);
}

void unlockStyle(register unsigned char threadId)
{
	__atomic_and_fetch(&StyleLock, ~threadId, __ATOMIC_RELAXED);
}





/******************** set_style() ******************
 * Sets the current style. Called only for setting a
 * style in Style mode -- not changing a style in
 * a SongSheet.
 *
 * Called by GUI/MIDI threads.
 *
 * NOTE: Calls lockStyle()/unlockStyle().
 */

static uint32_t set_style(register STYLE * stylePtr, register unsigned char threadId)
{
	register uint32_t		refresh;

	refresh = CTLMASK_NONE;

	if (lockStyle(threadId) == threadId)
	{
		// Is the desired style already queued to play?
		if (CurrentStyle != stylePtr)
		{
			// No. So make it the current style. Save the ptr to what will
			// now be the previous so user can utilize the command to switch
			// between prev and current
			PrevCategory = CurrentCategory;
			PrevStyle = CurrentStyle;
			CurrentStyle = stylePtr;

			refresh = CTLMASK_STYLES;

			// If beat thread isn't running, let's queue the style's intro/ptns
			if (!BeatInPlay)
			{
				// Mute any bass/gtr/PAD currently sounding
				if (PlayFlags & PLAYFLAG_CHORDSOUND)
					refresh |= clearChord(0x200|threadId);

				// Select the Intro variation
				refresh |= CTLMASK_VARIATION;
				VariationNum[VARIATION_INPLAY] = VARIATION_INTRO;

				// Queue the style's ptns
				refresh |= update_play_style(stylePtr, threadId);
			}

			// When switching styles during play, skip the intro and start with the verse
			else refresh |= setStyleVariation(VARIATION_VERSE, threadId);

			// If in play, the beat thread will detect that CurrentStyle != PlayCurrentStyle,
			// and will then implement what we just did above
		}

		// If manually selecting the same style, set default tempo
		else if (set_bpm(0) != stylePtr->Tempo)
		{
			if (lockTempo(threadId) == threadId)
			{
				set_bpm(stylePtr->Tempo);
				refresh |= CTLMASK_TEMPO;
			}
			unlockTempo(threadId);
		}
	}

	unlockStyle(threadId);

	// If "Auto" for Autostart, turn Autostart on whenever manually selecting a style
	if (threadId != BEATTHREADID && (AppFlags3 & APPFLAG3_AUTOSTARTARM))
	{
		TempFlags |= TEMPFLAG_AUTOSTART;
		refresh |= CTLMASK_AUTOSTART;
	}

	return refresh;
}





/******************** change_style() *********************
 * Changes the style to the specified #. Called by
 * MIDI In or GUI threads.
 */

uint32_t change_style(register unsigned char styleNum, register char * str, register unsigned char threadId)
{
	register STYLE_CAT *	category;

	category = Categories;
	while (category)
	{
		register struct STYLEHEAD *	style;

		if ((style = category->Styles))
		{
			while (styleNum-- && (style = style->Next));
			if (style)
			{
				if (!str)
				{
					CurrentCategory = category;
					return set_style(&style->Style, threadId);
				}

				strcpy(str, &style->Style.Name[0]);
				goto out;
			}
		}
		category = category->Next;
	}
out:
	return CTLMASK_NONE;
}







/******************** selectStyle() *********************
 * Changes the style to the specified # within the
 * current category. Called by Midi or GUI threads.
 */

uint32_t selectStyle(register unsigned char styleNum, register unsigned char threadId)
{
	register struct STYLEHEAD *	style;

	if (CurrentCategory && (style = CurrentCategory->Styles))
	{
		while (styleNum-- && (style = style->Next));
		if (style)
			return set_style(&style->Style, threadId);
	}

	return CTLMASK_NONE;
}

uint32_t selectStyleByPtr(register void * style, register unsigned char threadId)
{
	return set_style(style, threadId);
}





/***************** selectStyleCategory() ******************
 * Changes the current style Category to the specified #.
 * Called by GUI or MIDI threads.
 */

uint32_t selectStyleCategory(register unsigned char categoryNum)
{
	register STYLE_CAT *	category;

	category = Categories;
	while (categoryNum-- && category) category = category->Next;
	if (category && category != CurrentCategory)
	{
		CurrentCategory = category;
		return CTLMASK_STYLES;
	}

	return CTLMASK_NONE;
}


void cycleStyleCategory(void)
{
	register STYLE_CAT *	category;

	if (!(category = CurrentCategory) || !(category = category->Next)) category = Categories;
	CurrentCategory = category;
}





void updateStyleCategory(void)
{
	CurrentCategory = PrevCategory;
}




#ifndef NO_SONGSHEET_SUPPORT

void * song_get_style(register const char * name)
{
	register STYLE_CAT *	category;
	register int			result;

	category = Categories;
	while (category)
	{
		if (!(result = strcasecmp(category->Name, name)))
		{
			register struct STYLEHEAD * stylePtr;

			name += strlen(name) + 1;
			stylePtr = category->Styles;
			while (stylePtr)
			{
				if (!(result = strcasecmp(stylePtr->Style.Name, name))) return &stylePtr->Style;
				if (result > 0) goto out;
				stylePtr = stylePtr->Next;
			}

			goto out;
		}

		if (result > 0) break;
		category = category->Next;
	}
out:
	return 0;
}

/*************** song_set_style() ***************
 * Sets "CurrentStyle" if not the same as passed
 * ptr. Also makes sure its Category is currently
 * selected.
 */

uint32_t song_set_style(register void * style)
{
	register uint32_t		refresh;

	refresh = CTLMASK_NONE;

	if (style && (STYLE *)style != CurrentStyle)
	{
		register STYLE_CAT *	category;

		category = Categories;
		while (category)
		{
			register struct STYLEHEAD *	styleHead;

			if ((styleHead = category->Styles))
			{
				do
				{
					if (&styleHead->Style == (STYLE *)style)
					{

						if (lockStyle(BEATTHREADID) == BEATTHREADID)
						{
							PrevCategory = CurrentCategory;
							CurrentCategory = category;
							PrevStyle = CurrentStyle;
							CurrentStyle = (STYLE *)style;

							refresh = CTLMASK_STYLES;
						}

						unlockStyle(BEATTHREADID);

						goto out;
					}

				} while ((styleHead = styleHead->Next));
			}

			category = category->Next;
		}
	}
out:
	return refresh;
}

#endif




// ===========================================
// Enumerating the style Categorys, and the current
// Category's styles.

char * copyStyleName(register char * buffer, register void * style)
{
	register STYLE_CAT *	categoryPtr;

	if ((categoryPtr = Categories))
	{
		do
		{
			register struct STYLEHEAD * stylePtr;

			if ((stylePtr = categoryPtr->Styles))
			{
				do
				{
					if (style == (char *)stylePtr + sizeof(void *))
					{
						register const char *	name;

						name = categoryPtr->Name;
						while ((*buffer++ = *name++));
						name = stylePtr->Style.Name;
						while ((*buffer++ = *name++));
						goto out;
					}
				} while ((stylePtr = stylePtr->Next));
			}
		} while ((categoryPtr = categoryPtr->Next));
	}

	*buffer++ = 0;
	*buffer++ = 0;
out:
	return buffer;
}

void * getStyleCategory(register void * categoryPtr)
{
	// if passed 0, start with the first category
	if (!categoryPtr) categoryPtr = Categories;
	else categoryPtr = ((STYLE_CAT *)categoryPtr)->Next;
	return categoryPtr;
}

const char * getStyleCategoryName(register void * categoryPtr)
{
	return ((STYLE_CAT *)categoryPtr)->Name;
}

void * getCurrentStyleCategory(void)
{
	return CurrentCategory;
}

void * getStyle(register void * stylePtr)
{
	if (!stylePtr)
	{
		if (CurrentCategory) stylePtr = CurrentCategory->Styles;
	}
	else
 		stylePtr = ((struct STYLEHEAD *)((char *)stylePtr - sizeof(void *)))->Next;
	return stylePtr ? (char *)stylePtr + sizeof(void *) : 0;
}

void * getFirstStyle(register void * categoryPtr)
{
	register void * stylePtr;

	stylePtr = ((STYLE_CAT *)categoryPtr)->Styles;
	return stylePtr ? (char *)stylePtr + sizeof(void *) : 0;
}

char * getStyleName(register void * stylePtr)
{
	return ((STYLE *)stylePtr)->Name;
}

void * getCurrentStyle(void)
{
	return CurrentStyle;
}

// VARIATION_INPLAY or VARIATION_USER
unsigned char getCurrVariationNum(register unsigned int which)
{
	return VariationNum[which];
}

unsigned char isVariation(register unsigned char which, register void * style)
{
	register STYLE * stylePtr;

	if (which >= VARIATION_INTRO) goto yes;

	if ((stylePtr = style) || (stylePtr = CurrentStyle))
	{
		register STYLE_VARIATION **	variation;

		// Test whether the style has ptns for Pad, Bass, Drums, and/or Gtr for
		// this variation. If there are no ptns at all, then we'd get silence for
		// the variation -- so don't bother selecting it
		variation = &stylePtr->Ptns[which];
		do
		{
			if (*variation)
yes:			return 1;
			variation += NUM_OF_VARIATIONS;
		} while (variation < &stylePtr->Ptns[NUM_OF_ROBOTS * NUM_OF_VARIATIONS]);
	}

	return 0;
}

/******************** lockVariation() ********************
 * Arbitrates thread access to changing variation.
 */

static unsigned char VariationLock = 0;

unsigned char lockVariation(register unsigned char threadId)
{
	return __atomic_or_fetch(&VariationLock, threadId, __ATOMIC_RELAXED);
}

void unlockVariation(register unsigned char threadId)
{
	__atomic_and_fetch(&VariationLock, ~threadId, __ATOMIC_RELAXED);
}



/***************** setStyleVariation() ******************
 * Changes the current style variation to the specified #.
 * Called by GUI, Midi In, and Beat Play threads.
 */

uint32_t setStyleVariation(register unsigned char variNum, register unsigned char threadId)
{
	register uint32_t		refresh;

	refresh = CTLMASK_NONE;

	if (lockVariation(threadId) == threadId)
	{
		// Don't set End variation here. Use queueEndVariation() instead
		if (variNum < VARIATION_ENDING && isVariation(variNum, 0) && CurrentStyle)
		{
			if (!BeatInPlay)
			{
				if (threadId == BEATTHREADID || !PlayCurrentStyle || PlayCurrentStyle != CurrentStyle)
				{
					VariationNum[VARIATION_INPLAY] = variNum;
					refresh = update_play_style(CurrentStyle, threadId);
				}
				else
					refresh = queueVariation(variNum, threadId);
			}
			else
			{
				// If this isn't the beat thread, then we need to flash the variation button
				// because the enduser caused this change -- not a SongSheet, nor an automatic
				// cycle of the variations
#ifndef BB_NO_GUI
				setVariationBlink(1, threadId);
#endif
				VariationNum[VARIATION_USER] = variNum | 0x80;
				refresh = CTLMASK_VARIATION;
			}
		}
	}
	unlockVariation(threadId);
	return refresh;
}

uint32_t playFillAndAdvance(register unsigned char threadId)
{
	if (lockVariation(threadId) == threadId)
	{
		register unsigned char	variNum, orig;

		orig = variNum = (VariationNum[VARIATION_USER] & ~0x80);
		do
		{
			if (++variNum > VARIATION_BRIDGE) variNum = VARIATION_VERSE;
			if (orig == variNum) variNum = VARIATION_INTRO;
		} while (!isVariation(variNum, 0));
		return setStyleVariation(variNum, threadId);	// unlocks
	}
	unlockVariation(threadId);
	return CTLMASK_NONE;
}






void seq_bass_event(register unsigned char spec, register unsigned char vel)
{
	register unsigned char	note;

	// ============= Note-on ==============
	// Get note # based upon the current scale
	note = Scale[(spec & BASSEVTFLAG_SCALESTEPMASK)] + RootNote;

	// Raise the pitch outside of the scale?
	if (spec & GTREVTFLAG_PITCHUP)
	{
		// Raising the 6th for minor scales raises to a flat 7th
		if ((spec & BASSEVTFLAG_SCALESTEPMASK) == 5 && note - RootNote == 8) note++;
		note++;
	}

	// Ptn wants the note down/up an octave?
	if (spec & BASSEVTFLAG_OCTDOWN)
	{
		if (note >= 27+12) note -= 12;
	}
	else if (spec & BASSEVTFLAG_OCTUP)
	{
		if (note < 27+12) note += 12;
	}

	// Play the new bass note on the audio device
	startBassNote(note, vel, BEATTHREADID);
}




void seq_robots(register unsigned char currentPpqnTime)
{
	register unsigned char	musician;

	musician = MUSICIAN_BASS;
	do
	{
		if (RobotInfo[musician].PlayDev && PlayEvents[musician].CurrentVariation)
		{
			register const unsigned char *	evt;
			register const unsigned char *	limit;

			limit = PlayEvents[musician].CurrentMeasurePtr;
			limit += (*limit - 1);
			evt = PlayEvents[musician].CurrentEventPtr;

			while (currentPpqnTime >= *evt)
			{
				register unsigned char	eventType;

				++evt;
				if (evt >= limit)
				{
					evt = &SilentEvt;
					break;
				}

				eventType = *evt++;

				switch (musician)
				{
					case MUSICIAN_PAD:
					{
						if (!(TempFlags & APPFLAG3_NOPAD))
						{
							// A note event?
							if (eventType < 0x80)
							{
								seq_pad_event(eventType, *evt);
								PlayFlags |= PLAYFLAG_CHORDSOUND;
							}
						}

						if (eventType < 0x80) goto two;
						break;
					}

					case MUSICIAN_GTR:
					{
						// Reset the pick attack time
						#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
						RobotInfo[MUSICIAN_GTR].Flags &= ~PICKATTACK_MASK;
						#endif

						if (!(TempFlags & APPFLAG3_NOGTR))
						{
#if 0
							// Special evt?
							if ((eventType & GTREVTFLAG_NONNOTEMASK) == GTREVTFLAG_NONNOTEID)
							{

							}
							else
#endif
								seq_gtr_event(eventType, *evt);
						}

						if (eventType & GTREVTFLAG_SCALESTEP)
						{
							if (!(eventType & GTREVTFLAG_STEPOFFFLAG)) goto two;
						}
						else if ((eventType & GTREVTFLAG_STRINGOFFMASK) != GTREVTFLAG_STRINGOFF)
							goto two;
						break;
					}

					case MUSICIAN_BASS:
					{
						// Non-note event?
						if (eventType & BASSEVTFLAG_NOT_ON)
						{
							// ntf
							if (eventType == BASSEVTFLAG_NOTEOFF)
							{
								if (!(TempFlags & APPFLAG3_NOBASS)) stopAllBassNotes(BEATTHREADID);
								BassNtfTime = 0xFE;
							}
						}
						else
						{
							if (!(TempFlags & APPFLAG3_NOBASS))
							{
								seq_bass_event(eventType, evt[0]);

								// If next is another ntn (with a different note #), tell caller to insert a ntf between. Smoothes transistion
								if (evt[1 + 0] < getMeasureTime() && !(evt[1 + 1] & BASSEVTFLAG_NOT_ON) && evt[1 + 1] != eventType) BassNtfTime = evt[1 + 0] - 1;

								// Indicate bass/gtr notes will need to be muted after play stops and
								// user releases keys
								PlayFlags |= PLAYFLAG_CHORDSOUND;
							}

two: 						++evt;
						}
					}
				}
			}

			PlayEvents[musician].CurrentEventPtr = evt;
		}
	} while (++musician < MUSICIAN_SOLO);
}









void seq_gtr_event(register unsigned char eventType, register unsigned char velocity)
{
	register unsigned char	note;

	// Scale step?
	if (eventType & GTREVTFLAG_SCALESTEP)
	{
		// ntf?
		if (eventType & GTREVTFLAG_STEPOFFFLAG)
		{
			stopGtrString(eventType & ~GTREVTFLAG_STEPOFFFLAG, BEATTHREADID);
			return;
		}

		// Transpose rootnote from bass to guitar range.
		// Add step interval (low 3 bits are scale step 0 to 6)
		note = RootNote + 12 + Scale[(eventType & GTREVTFLAG_SCALESTEPMASK)];

		if (eventType & GTREVTFLAG_PITCHUP)
		{
			// Raising the 6th for minor scales raises to a flat 7th
			if ((eventType & GTREVTFLAG_SCALESTEPMASK) == 5 && note - RootNote == 8+12) note++;
			note++;
		}

		// Move to desired octave
		note += (((eventType >> 3) & 0x03) * 12);

		// Tell audio thread to play the note with our guitar waves
		startGtrString(eventType, note, velocity, BEATTHREADID);

		goto sound;
	}

	// ================== String #

	// ntn?
	else if ((eventType & GTREVTFLAG_STRINGOFFMASK) != GTREVTFLAG_STRINGOFF)
	{
		note = eventType & GTREVTFLAG_STRINGNUMMASK;

		// Chord? ie, This 1 event triggers (or mutes) several strings (notes)
		if (note >= 7)
		{
			// 7 = All 6 strings down-stroke
			// 9 = High 4 strings down-stroke
			// 13 = power 5th chord
			// 15 = power 6th chord
			if (note & 0x01)
			{
				if (note >= 13)
				{
					unsigned char				temp[2];
					register unsigned char	root;

					temp[0] = GtrStrings[5];
					temp[1] = GtrStrings[4];
					GtrStrings[5] = root = RootNote + 12;
					if (Scale[5 - 1] + root > 39+12) root -= 12;
					GtrStrings[4] = Scale[(note == 15 ? 6 - 1 : 5 - 1)] + root;
					startGtrString(6, eventType, velocity, BEATTHREADID);
					startGtrString(5, eventType, velocity, BEATTHREADID);
					GtrStrings[5] = temp[0];
					GtrStrings[4] = temp[1];
				}
				else
				{
					if (note != 9)
					{
						startGtrString(6, eventType, velocity, BEATTHREADID);
						startGtrString(5, eventType, velocity, BEATTHREADID);
					}
					startGtrString(4, eventType, velocity, BEATTHREADID);
					startGtrString(3, eventType, velocity, BEATTHREADID);
					startGtrString(2, eventType, velocity, BEATTHREADID);
					startGtrString(1, eventType, velocity, BEATTHREADID);
				}
			}
			// 8 = All 6 strings up-stroke
			// 10 = High 4 strings up-stroke
			else
			{
				startGtrString(1, eventType, velocity, BEATTHREADID);
				startGtrString(2, eventType, velocity, BEATTHREADID);
				startGtrString(3, eventType, velocity, BEATTHREADID);
				startGtrString(4, eventType, velocity, BEATTHREADID);
				if (note != 10)
				{
					startGtrString(5, eventType, velocity, BEATTHREADID);
					startGtrString(6, eventType, velocity, BEATTHREADID);
				}
			}
		}

		// Single string. 'note' is the string # (1 to 6)
		else if (note)
			startGtrString(note, eventType & ~GTREVTFLAG_STRINGOFF, velocity, BEATTHREADID);
sound:
		PlayFlags |= PLAYFLAG_CHORDSOUND;
	}

	// Muting (stopping) strs
	else
		stopGtrString(eventType & 0x07, BEATTHREADID);
}





uint32_t seq_pad_event(register unsigned char spec, register unsigned char velocity)
{
	return 1;
}





uint32_t seq_drum_robot(register unsigned char currentPpqnTime)
{
	register uint32_t		value;

	value = 0;

	if (RobotInfo[MUSICIAN_DRUMS].PlayDev && PlayEvents[MUSICIAN_DRUMS].CurrentVariation)
	{
		register const unsigned char *		evt;
		register const unsigned char *		limit;

		limit = PlayEvents[MUSICIAN_DRUMS].CurrentMeasurePtr;
		limit += (*limit - 1);
		evt = PlayEvents[MUSICIAN_DRUMS].CurrentEventPtr;

		while (currentPpqnTime >= *evt)
		{
			if (evt >= limit)
			{
				if (PlayFlags & PLAYFLAG_FINAL_PTN)
				{
					// We just hit the very end. Signal beat thread to stop play and
					// go back to sleep
					value = CTLMASK_PLAY;
					goto out;
				}

				evt = &SilentEvt;
				break;
			}

			++evt;

			if (!(TempFlags & APPFLAG3_NODRUMS))
			{
				// Alternate the crash. Less monotonous
				value = *evt++;
				if (value == 49 || value == 57)
				{
					if (PrevCrashCymbal == value) value = (value == 49 ? 57 : 49);
					PrevCrashCymbal = value;
				}

				// Sound this drum note
				value = startDrumNote(value | ((uint32_t)(*evt++) << 8) | (BEATTHREADID << 24));
			}
			else
				evt += 2;
		}

		PlayEvents[MUSICIAN_DRUMS].CurrentEventPtr = evt;
	}
out:
	return value;
}





//=====================================================
// Load styles/variations.
//=====================================================

void initVariations(void)
{
	memset(&VariationLists[0], 0, sizeof(VariationLists));
	VariationNum[VARIATION_INPLAY] = VariationNum[VARIATION_USER] = CycleVariation = 1;
 	CurrentStyle = PrevStyle = PlayCurrentStyle = 0;
	CurrentCategory = PrevCategory = Categories = 0;
}

/********************* loadVariation() ********************
 * Loads a STYLE_VARIATION.
 *
 * fn =			Variation file's nul-terminated full pathname.
 * namePtr =	Ptr to the filename.
 * which =		Intro, verse, chorus, bridge, or ending.
 *
 * RETURNS: 0 = success, non-zero = fail.
 */

static const char * loadVariation(char * fn, const char * namePtr, unsigned int which)
{
	register struct VARIATION_HEAD *		mem;
	register STYLE_VARIATION *				variation;
	register unsigned long					len;
	{
	register int					hFile;
	struct stat						buf;

	mem = 0;

	if ((hFile = open(&fn[0], O_RDONLY|O_NOATIME)) == -1)
	{
		namePtr = "Can't open %s %s style used by %s";
bad:	if (mem) free(mem);
		return namePtr;
	}

	// Check for min size
	fstat(hFile, &buf);
	if (!(len = buf.st_size) || len < 4)
	{
		close(hFile);
corrupt:
		namePtr = "%s %s style is invalid";
		goto bad;
	}

	// Allocate a STYLE_VARIATION to read in the whole (binary) file
	if (!(mem = (struct VARIATION_HEAD *)malloc(sizeof(struct VARIATION_HEAD) + len)))
	{
		namePtr = NoMemStr;
		close(hFile);
		goto bad;
	}

	// Read in the file, and close it
	variation = (STYLE_VARIATION *)(&mem[1]);
	buf.st_size = read(hFile, &variation->NumPtns, len);
	close(hFile);
	if (buf.st_size != len)
	{
		namePtr = "Can't read %s %s style";
		goto bad;
	}
	}

	// Check integrity
	{
	register unsigned char *		ptr;
	register unsigned char 			cnt;

	ptr = &variation->NumChains;
	cnt = variation->NumPtns + 1;
	len -= ((ptr - (unsigned char *)variation) + 1);
	do
	{
		if (ptr > &variation->Chains[len]) goto corrupt;
		ptr += *ptr;
	} while (--cnt);
	if (ptr != &variation->Chains[len]) goto corrupt;
	}

	mem->Name = hash_string((unsigned char *)namePtr);

	// Link into list
	mem->Next = VariationLists[which];
	VariationLists[which] = mem;

	return 0;
}





/********************* freeAccompStyles() ********************
 * Frees all STYLE_CAT/STYLE/STYLE_VARIATION/SONGSHEET.
 */

void freeAccompStyles(void)
{
	{
	register struct VARIATION_HEAD *	variation;
	register unsigned int				i;

	for (i=0; i<NUM_OF_ROBOTS; i++)
	{
		while ((variation = VariationLists[i]))
		{
			VariationLists[i] = variation->Next;
			free(variation);
		}
	}
	}

	{
	register STYLE_CAT *				categoryPtr;
	register struct STYLEHEAD *	stylePtr;

	while ((categoryPtr = Categories))
	{
		while ((stylePtr = categoryPtr->Styles))
		{
			categoryPtr->Styles = stylePtr->Next;
			free(stylePtr);
		}

		Categories = categoryPtr->Next;
		free(categoryPtr);
	}
	}

#ifndef NO_SONGSHEET_SUPPORT
	freeSongSheets();
#endif

//	initVariations();
}





static const char			PtnDirNames[] = "Drum\0Bass\0Gtr\0Pad\0";
static const char			VariationExts[] = {'V', 'C', 'B', 'I', 'E'};

/********************* resolveVariations() ********************
 * Resolves a STYLE's reference to a STYLE_VARIATION.
 */

static int resolveVariations(STYLE * stylePtr)
{
	{
	register uint32_t			hash;
	register unsigned int	i, n;
	register char **			ptr;
	const char *				dirName;

	ptr = (char **)&stylePtr->Ptns[0];
	dirName = PtnDirNames;

	for (n=0; n<NUM_OF_ROBOTS; n++)
	{
		for (i=0; i<NUM_OF_VARIATIONS; i++)
		{
			register char *	name;

			if ((name = *ptr))
			{
				hash = hash_string((unsigned char *)name);

				{
				register struct VARIATION_HEAD *	ptnPtr;

				if ((ptnPtr = VariationLists[n]))
				{
					do
					{
						if (ptnPtr->Name == hash)
						{
							*ptr = (char *)ptnPtr + sizeof(struct VARIATION_HEAD);
							goto next;
						}

					} while ((ptnPtr = ptnPtr->Next));
				}
				}

				{
				register const char *	errPtr;

				// Variation not yet loaded
				hash = get_style_datapath((char *)TempBuffer);
				strcpy((char *)&TempBuffer[hash], dirName);
				hash += strlen(dirName);
				TempBuffer[hash++] = '/';
				strcpy((char *)&TempBuffer[hash], name);
				if ((errPtr = loadVariation((char *)TempBuffer, name, n)))
				{
					sprintf((char *)TempBuffer, errPtr, name, dirName, stylePtr->Name);
					setErrorStr((char *)TempBuffer);
		 			return -1;
				}

				*ptr = (char *)VariationLists[n] + sizeof(struct VARIATION_HEAD);
				}
			}
next:
			++ptr;
		}

		dirName += strlen(dirName) + 1;
	}
	}

	return 0;
}





/**************** create_style_category() *************
 * Creates a STYLE_CAT for the specified category name.
 */

void * create_style_category(const char * name)
{
	register STYLE_CAT *		styleCat;
	register STYLE_CAT *		categoryPtr;
	register STYLE_CAT *		parent;
	register unsigned char	namelen;

	// Add a STYLE_CAT to the list. Sort alphabetically so the
	// cat names appear in the same order every time this app runs,
	// and therefore style selection via MIDI is consistent
	styleCat = Categories;
	parent = (STYLE_CAT *)&Categories;
	while (styleCat)
	{
		if (strcasecmp(styleCat->Name, name) > 0) break;
		parent = styleCat;
		styleCat = styleCat->Next;
	}

	categoryPtr = styleCat;
	namelen = strlen(name);
	if ((styleCat = (STYLE_CAT *)malloc(sizeof(STYLE_CAT) + namelen)))
	{
		memcpy(styleCat->Name, name, namelen + 1);
		parent->Next = styleCat;
		styleCat->Next = categoryPtr;
		styleCat->Styles = 0;
	}

	return styleCat;
}





/**************** linkIntoCategory() *************
 * Links the STYLE into the specified category.
 */

static void linkIntoCategory(STYLE_CAT * styleCat, struct STYLEHEAD * style)
{
	register struct STYLEHEAD *		stylePtr;
	register struct STYLEHEAD *		parent;

	// Sort the individual styles alphabetically under this cat
	stylePtr = styleCat->Styles;
	parent = (struct STYLEHEAD *)&styleCat->Styles;
	while (stylePtr)
	{
		if (strcasecmp(stylePtr->Style.Name, style->Style.Name) >= 0) break;
		parent = stylePtr;
		stylePtr = stylePtr->Next;
	}
	parent->Next = style;
	style->Next = stylePtr;
}



#define NUM_OF_STYLE_IDS	6
#define STYLE_ID_TEMPO	(MUSICIAN_PAD + 1)
#define STYLE_ID_PROP	(STYLE_ID_TEMPO + 1)

static const uint32_t		StyleIds[] = {0x3341BB43,	// DRUM
0x77D9AA4A,	// BASS
0x02622245,	// GTR
0x0AEFADDA,	// PAD
0x654A4C60,	// TEMPO
0xD3537926};	// PROP


#define NUM_OF_STYLE_PROPS	1

static const uint32_t	PropIds[] = {0x28FEEFF7};	// RITARD


/********************* loadStyle() ********************
 * Loads a STYLE.
 *
 * fn =			Style file's nul-terminated full pathname.
 * NamePtr =	Ptr to the filename.
 *
 * If an error, copies a msg to TempBuffer[].
 */

void loadStyle(void * cat, const char * fn)
{
	// Load the style file
	if (!load_text_file(fn, 3))
out:	return;

	// Parse the style text file and put the info into a temporary
	// STYLEHEAD
	{
	struct STYLEHEAD				style;
	unsigned char *				copy;
	unsigned char					buffer[NUM_OF_ROBOTS*NUM_OF_VARIATIONS*30];
	{
	register unsigned char *	field;
	unsigned char *				ptr;
	register uint32_t				lineNum, temp;

	ptr = TempBuffer;
	copy = buffer;
	lineNum = 1;
	memset(&style, 0, sizeof(struct STYLEHEAD));
	style.Style.Pgms[MUSICIAN_BASS] = 33;
	style.Style.Pgms[MUSICIAN_GTR] = 26;
	style.Style.Pgms[MUSICIAN_PAD] = 48;
	style.Style.Tempo = 120;

	for (;;)
	{
		unsigned char		id;

		lineNum += skip_lines(&ptr);
		if (!*ptr) break;

		field = ptr;
		id = 0x80 | NUM_OF_STYLE_IDS;
		ptr = get_field_id(ptr, &StyleIds[0], &id, 0);
		if (id >= NUM_OF_STYLE_IDS)
		{
			format_text_err("unknown id %s", lineNum, field);
			goto out;
		}

		if (!*ptr || *ptr == '\n')
		{
			format_text_err("missing %s value", lineNum, field);
			goto out;
		}

		switch (id)
		{
			case STYLE_ID_PROP:
			{
				do
				{
					field = ptr;
					id = 0x80 | NUM_OF_STYLE_PROPS;
					ptr = get_field_id(ptr, &PropIds[0], &id, 0);
					if (id >= NUM_OF_STYLE_PROPS)
					{
						format_text_err("unknown prop %s", lineNum, field);
						goto out;
					}

					style.Style.StyleFlags |= (0x01 << id);

				} while (*ptr && *ptr != '\n');

				break;
			}

			case STYLE_ID_TEMPO:
			{
				temp = asciiToNum(&ptr);
				if (!temp || temp > 255 || !ptr)
				{
badval:			format_text_err("bad %s value", lineNum, field);
					goto out;
				}
				style.Style.Tempo = (unsigned char)temp;
				break;
			}

			// BASS, GTR, DRUM or PAD line
			default:
			{
				register unsigned char *		pgmNum;
				register STYLE_VARIATION **	vari;

				pgmNum = &style.Style.Pgms[MUSICIAN_DRUMS] + id;
				vari = &style.Style.Ptns[id * NUM_OF_VARIATIONS];
				if (*ptr != ',')
				{
					*pgmNum = asciiToNum(&ptr);
					if (*pgmNum > 127 || !ptr) goto badval;
					ptr = skip_spaces(ptr);
				}
				if (*ptr == ',') ptr++;

				temp = 0;
				goto loop;

				do
				{
					if (*ptr != ',')
					{
						field = copy;
						while (*ptr >= ' ' && *ptr != ',') *copy++ = *ptr++;	// need bounds checking!!!
						if (*ptr == ',') *ptr = ' ';

						// If a variation name supplied, look for that. If '/', look for a name comprised of
						// the style name with V, C, B, I, or E appended
						if (*field == '/')
						{
							copy = field;
							strcpy((char *)copy, NamePtr);
							copy += strlen((char *)copy);
							*copy++ = VariationExts[temp];
						}
						else
							while (copy > field && *(copy - 1) <= ' ') --copy;
						*copy++ = 0;
						vari[temp] = (STYLE_VARIATION *)field;
					}
					else
						ptr++;

					++temp;
loop:				ptr = skip_spaces(ptr);
				} while (*ptr && *ptr != '\n' && temp < 5);
			}
		}
	}
	}

	// Allocate a STYLEHEAD and copy over the temp struct. For now, use the temporary
	// strings for the variation names
	{
	register struct STYLEHEAD *	stylePtr;
	register unsigned char			namelen;

	// Allocate a STYLE
	namelen = strlen(NamePtr);
	if (!(stylePtr = (struct STYLEHEAD *)malloc(sizeof(struct STYLEHEAD) + namelen)))
		setMemErrorStr();
	else
	{
		memcpy(stylePtr, &style, sizeof(struct STYLEHEAD));
		memcpy(stylePtr->Style.Name, NamePtr, namelen + 1);

		// Load this style's variations and replace the temp names with ptrs to STYLE_VARIATION's
		if (resolveVariations(&stylePtr->Style))
			free(stylePtr);
		else
			// Link this style into its category's list
			linkIntoCategory(cat, stylePtr);
	}
	}
	}
}
