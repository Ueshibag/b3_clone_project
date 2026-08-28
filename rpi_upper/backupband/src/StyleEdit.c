#include "BUTT.h"
#include "StyleData.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/param.h>
#ifndef O_NOATIME
#define O_NOATIME        01000000
#endif

static void show_msgbox(register const char *);

//============== DATA ===============
// X Windows structs
static GUIAPPHANDLE		GuiApp;
static GUIWINHANDLE		MainWin;
static char					FileBuffer[PATH_MAX];

static GUI_DEF_PUSH(MakeMidiCtl, "Drums\0Bass\0Guitar\0Make MIDI\0\0") GUICFLAG_LABELBOX, .Ctl.LineNum=-1 GUI_NO_NEXT_CTL()
static GUI_DEF_PUSH(MakePtnCtl, "Drums\0Bass\0Guitar\0Make Pattern\0\0") GUICFLAG_LABELBOX, GUI_NEXT_CTL(MakeMidiCtl)


//static const char	HomeStr[] = "HOME";








// ==========================================

static const char		NoMemStr[] = "Out of RAM!";
static const char		WindowTitle[] = "Style Converter";
static const char		DidntOpenStr[] = " didn't open";
static const char		CorruptStr[] = " is corrupt";
static const char		HasStr[] = {' ', 'h', 'a', 's', ' ','a', ' '};
static const char		BadMidiStr[] = " is a bad MIDI file";
static const char		NotMidiStr[] = " isn't a MIDI file";
static const char		Limit128Str[] = " must be limited to 128 measures";
static const char		BadRepeatStr[] = " has more than 1 repeat marker";
static const char		NoSupTimeStr[] = " has an unsupported time signature";
static const char		BadTimeStr[] = " has a misplaced time signature";
static const char		BadStampStr[] = " has a bad timestamp";
static const char		OneMeasStr[] = " must have at least 1 measure";
static const char		DidntSaveStr[] = " didn't save";

static const unsigned char	Denoms[] = {4*24,2*24,24,12,6,3};

//static const unsigned char	BassName[] = {4, 'b', 'a', 's', 's'};
//static const unsigned char	GtrName[] = {6, 'g', 'u', 'i', 't','a','r'};

static const unsigned char	MthdId[] = { 'M', 'T', 'h', 'd',   0,0,0,6,   0,1,  0,2,  0,24,  'M', 'T', 'r', 'k' ,  0,0,0,0};

static const unsigned char	MtrkPort[] = {0, 0xFF, 9, 12, 'B','a','c','k','u','p','B','a','n','d'};

static const unsigned char	MtrkBass[] = {'B','a','s','s'};
static const unsigned char	MtrkGtr[] = {'E','G','t','r'};
static const unsigned char	MtrkDrum[] = {'P','o','p'};

static const unsigned char	TimeSig[] = {0, 0xFF, 0x58, 4, 4, 2, 24, 8};

static const unsigned char	MtrkEOT[] = {0, 0xFF, 0x2F, 0};

static const unsigned char ScaleSteps[] = {0x00, 0x40, 0x01, 0x41, 0x02, 0x03, 0x43, 0x04, 0x44, 0x05, 0x45, 0x06};

static const unsigned char Maj[] = {0, 2, 4, 5, 7, 9, 11};

static const unsigned char Chords[] = {58, 48, 50, 52, 53, 55, 57, 58, 59, 54, 56, 0,0,49,0,51};

static const unsigned char StrumsOn[] = {0x06, 0x0d, 0x05, 0x0e, 0x04, 0x03, 0x09, 0x02, 0x0a, 0x01, 0x07, 0x08};
static const unsigned char StrumsOff[] = {GTREVTFLAG_STRINGOFF|0x06, GTREVTFLAG_STRINGOFF|0, GTREVTFLAG_STRINGOFF|0x05, GTREVTFLAG_STRINGOFF|0,
											GTREVTFLAG_STRINGOFF|0x04, GTREVTFLAG_STRINGOFF|0x03, GTREVTFLAG_STRINGOFF|0, GTREVTFLAG_STRINGOFF|0x02,
											GTREVTFLAG_STRINGOFF|0, GTREVTFLAG_STRINGOFF|0x01, GTREVTFLAG_STRINGOFF|0, GTREVTFLAG_STRINGOFF|0};

static const unsigned char Pitch[] = {0x20,0x40,0};

static char *				FilenamePtr;

#define MIDIKEY_HISTORY	24

#pragma pack(1)
struct PLAYHISTORY {
	uint32_t			Times[MIDIKEY_HISTORY];
	unsigned char	Keys[MIDIKEY_HISTORY];
	unsigned char	Ignores[MIDIKEY_HISTORY];
	unsigned char	Counts[MIDIKEY_HISTORY];
};

struct PLAYHISTORY	Playing;

#pragma pack()

static unsigned char		StringNums[7];

static unsigned char		StyleType, Operation;



















#define MAX_NUM_OF_CHAINS	128





/********************** get_style_path() *********************
 * Copies the path of BackupBand's styles dir into the passed buffer.
 *
 * RETURNS: Size of path in CHARs.
 */

static const char		ConfigDirName[] = {'/','B','a','c','k','u','p','B','a','n','d','/','S','t','y','l','e','s','/'};
static const char		VarDirName[] = "Drum/\0Bass/\0Gtr/\0Pad/\0";

static unsigned int get_style_path(register char * buffer)
{
	register const char *	ptr;
	register unsigned int	len;

	if ((ptr = getenv("HOME")))
	{
		strcpy(buffer, ptr);
		len = strlen(buffer);
	}
	else
	{
		buffer[0] = '.';
		len = 1;
	}

	memcpy(&buffer[len], &ConfigDirName[0], sizeof(ConfigDirName));
	len += sizeof(ConfigDirName);

	strcpy(&buffer[len], &VarDirName[StyleType * 6]);
	return len + strlen(&buffer[len]);
}





static uint32_t addToHistory(register uint32_t evtTime, register unsigned char noteNum)
{
	register uint32_t			unused, i, retTime;

	retTime = 0xFFFFFFFF;
	unused = MIDIKEY_HISTORY;
	for (i = 0; i < MIDIKEY_HISTORY ; i++)
	{
		if (Playing.Keys[i] == noteNum)
		{
			retTime = Playing.Times[i];
			Playing.Ignores[i]++;
			goto got_it;
		}

		if (!Playing.Keys[i]) unused = i;
	}

	if (unused >= MIDIKEY_HISTORY) unused = 0;
	i = unused;
	Playing.Ignores[i] = Playing.Counts[i] = 0;

got_it:
	Playing.Times[i] = evtTime;
	Playing.Keys[i] = noteNum;
	Playing.Counts[i]++;

	return retTime;
}





static unsigned char remFromHistory(register unsigned char noteNum)
{
	register uint32_t			i;

	for (i = 0; i < MIDIKEY_HISTORY ; i++)
	{
		if (Playing.Keys[i] == noteNum)
		{
			if (!(--Playing.Counts[i])) Playing.Keys[i] = 0;
			if (!Playing.Ignores[i]) return 1;
			Playing.Ignores[i]--;
			break;
		}
	}

	return 0;
}





/******************** numToPitch() *********************
 * Converts a MIDI note number to a note name (ie,
 * nul-terminated string). For example, MIDI note number 60
 * returns "C 3". Note number 61 returns "C#3", etc. (Note
 * number 0 returns "A -2", so the first octave is -2). The
 * resulting string is stored in the passed buffer (which should
 * be large enough to hold at least 4 characters).
 */

static unsigned char	NtnNams[] = {'C',' ','C','#','D',' ','D','#','E',' ','F',' ','F','#','G',' ','G','#','A',' ','A','#','B',' ','C'};

static unsigned char * numToPitch(register unsigned char * ptr, register unsigned char noteNum)
{
	register unsigned char *	name;
	register unsigned char		oct;

	// Get note name
	name = &NtnNams[(noteNum % 12) << 1];

	// Get sharp or space char after name
	oct = *(name+1);

	// Store note name (and incidental)
	*(ptr)++ = *name;
	if (oct == '#') *(ptr)++ = oct;

	// Get octave
	if (!(oct = noteNum/12))
	{
		*(ptr)++ = '-';
		*(ptr)++ = '2';
	}
	else if (oct < 2)
	{
		*(ptr)++ = '-';
		*(ptr)++ = '1';
	}
	else
		*(ptr)++ = 46 + oct;

	// Nul-terminate
//	*ptr = 0;

	return ptr;
}





/********************* compareID() **********************
 * Compares the passed ID strs (ie, a ptr to 4 Ascii bytes).
 *
 * RETURNS: chunk size if a match, 0 if not.
 */

static uint32_t compareID(register const unsigned char * id1, register const unsigned char * id2)
{
	register unsigned char		i;

	i = 4;
	while (i--)
	{
		if ( *(id1)++ != *(id2)++ ) return 0;
	}
	return ((uint32_t)id1[0] << 24) | ((uint32_t)id1[1] << 16) | ((uint32_t)id1[2] << 8) | ((uint32_t)id1[3]);
}





/********************* vlqToLong() *******************
 * Converts a variable length quantity, and returns the value as a uint32_t.
 * Passed a ptr to the first byte of the variable length quantity, and
 * subsequent bytes follow. Also returns the updated ptr.
 */

static unsigned char * vlqToLong(register unsigned char * ptr, register unsigned char * endptr, uint32_t * len)
{
	register uint32_t val;

	if (ptr < endptr)
	{
		// Get the first byte
		val = (uint32_t)(*(ptr)++);

		// If bit #7 of this first byte is set, then there are more bytes to the quantity
		if ( val & 0x80 )
		{
			val &= 0x7F;
			do
			{
				if (ptr >= endptr) goto bad;

				// Combine the next variable length byte with the accumulated value so far
				val = (val << 7) | (uint32_t)(*(ptr) & 0x7F);

				// Was this the last byte of the variable length quantity?
			} while (*(ptr)++ & 0x80);
		}
	}
	else
bad:	val = 0xFFFFFFFF;

	*len = val;

	return ptr;
}





static void format_err(register const char * message)
{
	register char *pstr;
	register char *copy;

	pstr = FilenamePtr + strlen(FilenamePtr);
	while (pstr > FilenamePtr)
	{
		if (*(--pstr) == '/')
		{
			++pstr;
			copy = FilenamePtr;
			while ((*(copy)++ = *(pstr)++));
			break;
		}
	}

	strcat(FilenamePtr, message);
}




static unsigned char * loadFile(unsigned char ** endptr)
{
	register unsigned char *mem;
	const char *				message;
	register int				inHandle;

	message = DidntOpenStr;
	mem = 0;
//printf("%s\r\n", &FileBuffer[0]);
	if ((inHandle = open(&FileBuffer[0], O_RDONLY|O_NOATIME)) != -1)
	{
		struct stat			buf;

		message = CorruptStr;

		// Allocate a buffer to load in the midi data, and load it. Also alloc room for max song chain
		fstat(inHandle, &buf);
		if (buf.st_size >= **endptr)
		{
			if (!(mem = (unsigned char *)malloc(buf.st_size + MAX_NUM_OF_CHAINS + sizeof(STYLE_VARIATION) - 1)))
			{
				strcpy(FilenamePtr, NoMemStr);
				goto zero;
			}

			*endptr = mem + buf.st_size + MAX_NUM_OF_CHAINS + sizeof(STYLE_VARIATION) - 1;
			if (read(inHandle, &((STYLE_VARIATION *)mem)->Chains[MAX_NUM_OF_CHAINS], buf.st_size) == buf.st_size)
zero:			message = 0;
		}
		close(inHandle);
	}

	if (message)
	{
		format_err(message);

		if (mem) free(mem);
		mem = 0;
	}

	return mem;
}





/******************* midiToVariation() ******************
 * Reads in a midi format 1 file, and writes a pattern
 * file formatted per BackupBand's style variation.
 *
 * StyleType =		0 for drum, 1 for bass, 2 for guitar.
 *
 * If an error, displays a message.
 */

static unsigned char isCutTime(void);

static void midiToVariation(void)
{
	register unsigned char *	mem;
	unsigned char *				endptr;

	// Load the midi file into RAM. We'll convert it in-place
	{
	unsigned char					size;

	endptr = &size;
	size = 8 + 6 + 8 + 4;
	if (!(mem = loadFile(&endptr))) goto errout;
	}

	{
	register unsigned char *	pstr;
	register unsigned char *	copy;
	unsigned char *				songChainPtr;
	register uint32_t				evTime;
	uint32_t							measTimeLen;
	unsigned char					divisor, trackNum;

	songChainPtr = &((STYLE_VARIATION *)mem)->Chains[0];
	copy = pstr = songChainPtr + MAX_NUM_OF_CHAINS;

	// Search for the 4 character "MThd" ID
	while (pstr + 14 <= endptr)
	{
		if ((evTime = compareID(pstr, &MthdId[0])))
		{
			if (evTime < 6)
			{
badmidi:		endptr = (unsigned char *)&BadMidiStr[0];
				goto err;
			}

			pstr += 8;

			((STYLE_VARIATION *)mem)->NumPtns = ((STYLE_VARIATION *)mem)->NumFills = trackNum = 0;

			// Calculate divisor to convert to 24 PPQN resolution
			measTimeLen = ((uint32_t)pstr[4]<<8) | (uint32_t)pstr[5];
			if (!(divisor = (unsigned char)(measTimeLen / 24)) || measTimeLen % 24)
			{
				endptr = mem;
				sprintf((char *)mem, " has a %u ppqn. Use %u instead", measTimeLen, divisor ? (measTimeLen/24)*24 : 24);
				goto err;
			}
			if (isCutTime()) divisor <<= 1;

			// If no fill/ending track, use default ending
			if (pstr[3] < 2) ((STYLE_VARIATION *)mem)->NumFills = VARFLAG_DEFAULT_END;

			// Assume 4/4
			measTimeLen = 4 * 24;

			// Skip over the Mthd
			pstr += evTime;

			goto nexttrk;
		}

		pstr++;
	}

	// Can't find mthd
	endptr = (unsigned char *)&NotMidiStr[0];

err:
	format_err((char *)endptr);
	free(mem);
errout:
	show_msgbox(FilenamePtr);
	return;

	// =======================================
nexttrk:

	// Search for the next "MTrk"
	while (pstr + 8 <= endptr)
	{
		if ((evTime = compareID(pstr, &MthdId[14])))
		{
			unsigned char *		cntPtr;
			uint32_t					measStartTime, time24ppqn;
			unsigned char			runningstatus, flag, putchain, lastNoteOn;

			// Check chunk size is legal
			pstr += 8;
			if (pstr + evTime > endptr) goto badmidi;

			// Reset vars
			measStartTime = evTime = flag = runningstatus = lastNoteOn = 0;
			memset(&Playing, 0, sizeof(Playing));
			putchain = 1;

			// Save first measure start
			cntPtr = copy;

			for (;;)
			{
				// Get timing referenced from start of track (time=0)
				pstr = vlqToLong(pstr, endptr, &time24ppqn);
				if (time24ppqn == 0xFFFFFFFF) goto badmidi;

				evTime += time24ppqn;

				// Adjust time for 24 PPQN
				time24ppqn = (evTime / divisor);
				if ((evTime % divisor) > 11) time24ppqn++;

				if (putchain != 0xff && pstr[0] != 0xFF)
				{
					// Does the evt have a Time >= next ptn boundary?
					while (time24ppqn >= measStartTime + measTimeLen)
					{
						//if (trackNum) printf("EvtTime=%u MeasStart=%u MeasEnd=%u\r\n", evTime, measStartTime * 24, (measStartTime + measTimeLen) * 24);

						// Inc measure start time by 1 measure
						measStartTime += measTimeLen;

						// Don't store any meas until the first note event
						if (trackNum)
						{
							{
								// Skip over the measure length byte
								if (cntPtr == copy) copy++;

								// Del any unneeded EVTs
close:						if (StyleType == 1)
								{
									register unsigned char *		ptn;
									register unsigned char *		to;

									ptn = to = cntPtr + 1;
									while (ptn < copy)
									{
										if (ptn[1] & BASSEVTFLAG_NOT_ON)
										{
											// We can get rid of this ntf if the next
											// event is a ntn <= 1 MIDI clock away
											if (ptn[1] == BASSEVTFLAG_NOTEOFF && copy - ptn >= 5 && (ptn[2] - ptn[0]) < 2 && !(ptn[3] & BASSEVTFLAG_NOT_ON))
											{
												ptn += 2;
												continue;
											}
										}
										else
											*to++ = *ptn++;

										*to++ = *ptn++;
										*to++ = *ptn++;
									}

									copy = to;
								}

								// Insert the meas end timing mark
								*copy++ = measTimeLen;

								// Set the meas length
								if (copy - cntPtr > 255)
								{
									sprintf((char *)mem, " has too many notes in measure %u", ((STYLE_VARIATION *)mem)->NumPtns+1);
									endptr = mem;
									goto err;
								}
								*cntPtr = (unsigned char)(copy - cntPtr);

								{
								register unsigned char		ptnNum;

								ptnNum = 0;

								// Don't add a song chain if parsing fills/ending mtrk
								if (trackNum > 1)
								{
									// If fill flag set in the fill mtrk, then this is the end meas
									if (flag)
									{
										// If the end meas is empty, this indicates to use default ending
										if (cntPtr + 1 >= copy)
										{
											flag = VARFLAG_DEFAULT_END;
											goto def_end;
										}
									}
									else
									{
										// Ignore empty meas in fill mtrk
										if (cntPtr + 1 >= copy) goto ignore;

										// If bass/gtr, then this is the end meas (even without end flag set).
										// For drum, it's another fill
										if (!StyleType) ((STYLE_VARIATION *)mem)->NumFills++;
										else flag = VARFLAG_DEFAULT_END;
									}
								}
								else
								{
									register unsigned char *	tempptr;

									// Compare to previous measures that were formatted. If the same as a prev, then don't write it out
									tempptr = &((STYLE_VARIATION *)mem)->Chains[MAX_NUM_OF_CHAINS];
									while (tempptr < cntPtr)
									{
										if (cntPtr[0] == tempptr[0] && !memcmp(cntPtr, tempptr, cntPtr[0]))
										{
											// Discard this copy
ignore:									copy = cntPtr;

											// Set the song chain byte to that prev ptn #
											goto skipit;
										}

										++ptnNum;
										tempptr += tempptr[0];
									}
								}

								// A unique meas, so save it
								cntPtr = copy;

								// inc NumPtns
								if (++((STYLE_VARIATION *)mem)->NumPtns >= 127) goto limit;

								// For chain mtrk, store next Song chain byte
skipit:						if (trackNum < 2)
								{
									if (putchain == 1)
									{
										// For Drum variation, also save state of fill flag
										*songChainPtr++ = ptnNum | (StyleType ? 0 : flag);
										if (songChainPtr >= &((STYLE_VARIATION *)mem)->Chains[MAX_NUM_OF_CHAINS])
										{
limit:									endptr = (unsigned char *)&Limit128Str[0];
											goto err;
										}
									}
									putchain = 1;
								}

								// End measure of fill/ending track?
								else if (flag) goto done;

								// For drum, each meas has its own fill flag, so reinit it
								if (!StyleType) flag = 0;
								}
							}
						}
					}
				}

				if (putchain != 0xff)
				{
					// Adjust time to meas start
					time24ppqn -= measStartTime;
					if (time24ppqn >= measTimeLen)
					{
						endptr = (unsigned char *)&BadStampStr[0];
						goto err;
					}

				}

				{
 				register unsigned char	status;

				// Is it a "Meta event" -- that is, a non-MIDI event?
				status = *pstr++;
				if (status == 0xFF)
				{
					uint32_t		delta;

					if (pstr + 2 > endptr) goto badmidi;

					status = *pstr++;
					switch (status)
					{
						// ------- End of Track ------
						case 0x2f:
						{
							// If there are note events to be stored, first store them
							// in another new meas, before we process the end of track
							if (cntPtr != copy)
							{
								pstr -= 2;
								goto close;
							}

							pstr++;

							// Process the fill/ending mtrk
							if (++trackNum <= 2)
							{
								// At end of chain mtrk for bass/gtr, if we have a repeat marker,
								// add a song chain to jump back
								if (trackNum == 2 && StyleType && flag)
								{
									*songChainPtr = -((char)(songChainPtr - &((STYLE_VARIATION *)mem)->Chains[flag]));
									if (++songChainPtr >= &((STYLE_VARIATION *)mem)->Chains[MAX_NUM_OF_CHAINS]) goto limit;
								}

								goto nexttrk;
							}

							// At the fill/ending mtrk end, store VARFLAG_DEFAULT_END state
def_end:					((STYLE_VARIATION *)mem)->Flags |= flag;

							goto done;
						}

						// ---- Time Signature -----
						case 0x58:
						{
							if (((STYLE_VARIATION *)mem)->NumPtns && evTime)
							{
								endptr = (unsigned char *)&BadTimeStr[0];
								goto err;
							}

							if (pstr[2] > 5)
							{
unsup:						endptr = (unsigned char *)&NoSupTimeStr[0];
								goto err;
							}

							measTimeLen = (uint32_t)pstr[1] * (uint32_t)Denoms[pstr[2]];
							if (measTimeLen > 255) goto unsup;

							break;
						}
					}

varlen:			pstr = vlqToLong(pstr, endptr, &delta);
					pstr += delta;
					if (delta == 0xFFFFFFFF || pstr > endptr) goto badmidi;
				}
				else
				{
					// Resolve running status
					if (status & 0x80) runningstatus = status;
					else pstr--;

					//printf("%02x %02x %02x\r\n",runningstatus,pstr[0],pstr[1]);

					// --------------------- note -------------------
					// Is it a Note?
					if (runningstatus >= 0x80 && runningstatus <= 0x9F)
					{
						if (pstr + 2 > endptr) goto badmidi;

						// Change note-off to on/0-velocity
						if (runningstatus < 0x90) pstr[1] = 0;

						// Fill/end/repeat flag (ie Note #0 or 1)?
						if ((status = pstr[0]) < 2)
						{
							// Note-on?
							if (pstr[1])
							{
								// If the chain mtrk of bass/gtr, then the flag indicates a repeat marker,
								// except for the first meas which indicates VARFLAG_HAS_HALFMEAS
								if (StyleType && trackNum < 2)
								{
									if (!((STYLE_VARIATION *)mem)->NumPtns)
									{
										((STYLE_VARIATION *)mem)->Flags |= VARFLAG_HAS_HALFMEAS;

										// Note 0 doesn't include the half measure in the Chain[]. Note 1 does
										putchain = status;
									}
									else
									{
										if (status == 1) goto endtrk;

										if (flag)
										{
											endptr = (unsigned char *)&BadRepeatStr[0];
											goto err;
										}

										// Save offset of repeat meas
										flag = (unsigned char)(songChainPtr - &((STYLE_VARIATION *)mem)->Chains[0]);
									}
								}

								// If the chain mtrk of drums, then the flag indicates a fill marker.
								// If the fill/ending mtrk of drum/bass/gtr, then the flag indicates the end meas
								else
								{
									flag = 0x80;

									// If note #1, this marks the end of the track. Ignore all subsequent events in this mtrk
									if (status == 1)
endtrk:								putchain = 0xff;
								}
							}
						}
						else
						{
							if (putchain != 0xff)
							{
								unsigned char	addNtf;

								// Note-on?
								addNtf = 0;
								if (pstr[1])
								{
									register uint32_t			prevTime;

									// If a duplicate note, skip it
									if ((prevTime = addToHistory(time24ppqn, status)) != 0xFFFFFFFF)
									{
										if (prevTime == time24ppqn) goto skipnote;

										if (StyleType)
										{
											// We need to insert a ntf before this new note-on
											addNtf = status;
										}
									}
								}
								else if (!remFromHistory(status))
									goto skipnote;

								switch (StyleType)
								{
									case 1:
									{
										if (status < 26+12 || status >= 60+12)
										{
range:									memcpy(mem, &HasStr[0], sizeof(HasStr));
											strcpy((char *)numToPitch(mem + sizeof(HasStr), status), " note out of range");
											endptr = mem;
											goto err;
										}

										// Note-on?
										if (pstr[1])
										{
											lastNoteOn = status;
											status -= 36;
											if (status < 12)
												status = ScaleSteps[status] | BASSEVTFLAG_OCTDOWN;
											else if (status < 24)
												status = ScaleSteps[status - 12];
											else
												status = ScaleSteps[status - 24] | BASSEVTFLAG_OCTUP;

											goto save_evt;
										}

										// Since our bass is monophonic, if this ntf doesn't
										// match the preceding ntn, then it's an extraneous
										// ntf
										if (lastNoteOn == status)
										{
											if (cntPtr == copy) copy++;
											*copy++ = (unsigned char)time24ppqn;
											*copy++ = BASSEVTFLAG_NOTEOFF;
										}

										lastNoteOn = 0;
										break;
									}

									case 2:
									{
										if (status < 60 - (3*12) || status >= 60+(4*12)) goto range;

										if (status >= 60)
											status =  ScaleSteps[(status % 12)] | (((status - 60) / 12) << 3) | (pstr[1] ? 0x80 : GTREVTFLAG_STEPOFF);
										else
										{
											if (pstr[1])
												status =  StrumsOn[status % 12];
											else
												status =  StrumsOff[status % 12];
											status |= Pitch[(pstr[0] - (60 - (3*12))) / 12];
										}

										if (cntPtr == copy) copy++;
										if (addNtf)
										{
//if (copy >= pstr) printf("over =================================\r\n");

											*copy++ = (unsigned char)time24ppqn;
											*copy++ = status | ((status & 0x80) ? GTREVTFLAG_STEPOFF : GTREVTFLAG_STRINGOFF);
										}

										if (pstr[1]) goto save_evt;
										*copy++ = (unsigned char)time24ppqn;
										*copy++ = status;

										break;
									}

									default:
									{
										// Drum ptn omits note-offs
										if (pstr[1])
										{
											// Implement "roll blending"
											if (lastNoteOn == status) pstr[1] |= 0x80;

											// Skip over measure's length byte. We'll set it later
save_evt:							if (cntPtr == copy) copy++;

//if (copy >= pstr) printf("over =================================\r\n");


											// Copy over the Time referenced from meas start, note #, and vel
											*copy++ = (unsigned char)time24ppqn;
											*copy++ = status;
											*copy++ = pstr[1];
										}
									}
								}
							}
						}

skipnote:			pstr += 2;

						// Since we got a note event, pretend we're no longer parsing the
						// tempo track 0
						if (!trackNum) trackNum++;
					}

					// --------------------- non-note -------------------

					else if (StyleType && runningstatus >= 0xC0 && runningstatus < 0xD0)
					{
						status = *pstr++;
						if (status && status < 16)
						{
							if (copy == &((STYLE_VARIATION *)mem)->Chains[MAX_NUM_OF_CHAINS])
								((STYLE_VARIATION *)mem)->Flags = (((STYLE_VARIATION *)mem)->Flags & 0xf0) | status;
/*
							else switch (StyleType)
							{
								case 1:
								{
								}
							}
*/
						}
					}
					else
					{
						// Sysex specifies its length
						if (runningstatus == 0xF0) goto varlen;

						// Save aft note #
						if (runningstatus < 0xB0)
						{
							if (!StyleType) lastNoteOn = pstr[1] ? *pstr : 0;
						}

						// We'll assume the MIDI app doesn't save other
						// System common or realtime

						pstr += (runningstatus >= 0xC0 && runningstatus < 0xE0 ? 1 : 2);
					}
				}
				}
			}
		}

		// Unknown chunk. Skip it
		else
			pstr += 8 + compareID(pstr, pstr);
	}

	// No more chunks?
	if (pstr != endptr) goto badmidi;

done:
	// Set NumChains
	if (!(((STYLE_VARIATION *)mem)->NumChains = (unsigned char)(songChainPtr - &((STYLE_VARIATION *)mem)->Chains[0])))
	{
		endptr = (unsigned char *)&OneMeasStr[0];
		goto err;
	}
	((STYLE_VARIATION *)mem)->NumChains++;

	// Move the meas ptns to right after the song chain
	pstr = &((STYLE_VARIATION *)mem)->Chains[MAX_NUM_OF_CHAINS];
	memmove(songChainPtr, pstr, copy - pstr);
	songChainPtr += (copy - pstr);

	// Remove .mid from FilenamePtr
	pstr = (unsigned char *)(FilenamePtr + strlen(FilenamePtr));
	while ((char *)pstr > FilenamePtr && pstr[-1] != '/')
	{
		if (*pstr == '.')
		{
			*pstr = 0;
			break;
		}
		--pstr;
	}
	if (*pstr) strcat((char *)pstr, "V");

	// Save the style variation file
	{
	register int				fh;
	register unsigned long 	len;

	if ((fh = open(&FileBuffer[0], O_RDWR|O_CREAT|O_TRUNC, S_IRUSR|S_IWUSR)) == -1)
	{
		endptr = (unsigned char *)&DidntOpenStr[0];
		goto err;
	}

	len = write(fh, mem, songChainPtr - mem);
	close(fh);

	if (len != songChainPtr - mem)
	{
		unlink(&FileBuffer[0]);
		endptr = (unsigned char *)&DidntSaveStr[0];
		goto err;
	}
	}
	}

	free(mem);
}





static const char MidExtension[] = {'.','M','I','D', 0, 0};












/********************* longToVlq() *********************
 * Converts a uint32_t (ie, 32-bit) value (upto 0x0FFFFFFF) to
 * a variable length quantity (ie, series of bytes). Passed a
 * ptr to the where to store the (upto 4) bytes. Returns the
 * updated ptr.
 */

static unsigned char * longToVlq(unsigned char * ptr, uint32_t val)
{
	register unsigned char		 *	temp;
	register unsigned char			count;
	unsigned char						buffer[8];

	// Since the max range for val is 0x0FFFFFFF, which fits into 4 variable length bytes,
	// we'll pack up those bytes into a 4 byte buffer
	temp = &buffer[7];

	count = 1;
	*(temp) = (unsigned char)val & 0x7F;
	while ( (val >>= 7) )
	{
		*(--temp) = (unsigned char)val | 0x80;
		++count;
	}

	// Copy those bytes to the app buffer
	do
	{
		*(ptr)++ = *(temp)++;

	} while (--count);

	return ptr;
}

static const char	BadChordStr[] = " has a bad chord";
static const char	BadStepStr[] = " has a bad step";
static const char	BadNoteStr[] = " has a bad note number";
static const char	BadVelStr[] = " has a bad velocity";

static void variationToMidi(void)
{
		register unsigned char *mem;
		register unsigned char *data;
		unsigned int				len;

		// Load style file
		{
		unsigned char				size;
		unsigned char *			endptr;

		endptr = &size;
		size = sizeof(STYLE_VARIATION);
		mem = loadFile(&endptr);
		data = endptr;
		}

		if (!mem)
err:		show_msgbox(FilenamePtr);
		else
		{
			register unsigned char *	ptr;
			int								fh;

			strcat(FilenamePtr, MidExtension);
			if ((fh = open(FilenamePtr, O_RDWR|O_CREAT|O_TRUNC, S_IRUSR|S_IWUSR)) == -1)
			{
				format_err(DidntOpenStr);
msg:			free(mem);
				goto err;
			}

			ptr = mem;
			memcpy(ptr, MthdId, sizeof(MthdId));
			ptr += sizeof(MthdId);
			memcpy(ptr, TimeSig, sizeof(TimeSig));
			ptr += sizeof(TimeSig);
			ptr[-4] = 4;
			ptr[-3] = 2;

			{
			register STYLE_VARIATION *	ptn;

			{
			unsigned char	sig;

			ptn = (STYLE_VARIATION *)(&((STYLE_VARIATION *)mem)->Chains[MAX_NUM_OF_CHAINS]);
			data = &ptn->Chains[ptn->NumChains - 1];
			data += *data - 1;

			sig = *data;

			if (!(sig % 24))
				ptr[-4] = sig / 24;
			else if (!(sig % 12))
			{
				ptr[-4] = sig / 12;
				ptr[-3] = 3;
			}
			else if (!(sig % 6))
			{
				ptr[-4] = sig / 6;
				ptr[-3] = 4;
			}
			else
			{
				ptr[-4] = sig / 3;
				ptr[-3] = 5;
			}
//printf("%u %u/%u\r\n", sig, ptr[-4], ptr[-3]);
			}

			{
			uint32_t			prevTime, measTime;
			unsigned char	trackNum, loopCnt, repeatmark, lastNoteNum, marker, evtStatus;

			marker = trackNum = 0;
			data = &ptn->NumChains;

			repeatmark = (data[*data] & 0x80) ? *data + data[*data] : 0xff;
			loopCnt = *data++ - 1;

			// Check whether half measure flag evt needed
			if (StyleType && (ptn->Flags & VARFLAG_HAS_HALFMEAS))
			{
				marker++;

				// If half measure isn't included in the chain, we need to
				// write it out before the chain measures
				if (!(*data)) marker++;
				else loopCnt++;
			}

			// Insert gtr/bass articulation pgm change event, if any
			if (StyleType && (ptn->Flags & 0x0f))
			{
				*ptr++ = 0;
				*ptr++ = 0xc0 | (StyleType == 2 ? 1 : 0);
				*ptr++ = ptn->Flags & 0x0f;
			}

again:
			// Insert the Muse port events
			{
			register const unsigned char *	portname;

			switch (StyleType)
			{
				case 2:
					portname = &MtrkGtr[0];
					measTime = sizeof(MtrkGtr);
					evtStatus = 0x91;
					break;
				case 1:
					portname = &MtrkBass[0];
					measTime = sizeof(MtrkBass);
					evtStatus = 0x90;
					break;
				default:
					portname = &MtrkDrum[0];
					measTime = sizeof(MtrkDrum);
					evtStatus = 0x99;
			}

			memcpy(ptr, MtrkPort, sizeof(MtrkPort));
			ptr[3] += measTime;
			memcpy(ptr + sizeof(MtrkPort), portname, measTime);
			portname = ptr;
			ptr += sizeof(MtrkPort) + measTime;
			*ptr++ = '-';
			*ptr++ = '0';
			measTime = (ptr - portname);
			memcpy(ptr, portname, measTime);
			ptr[2] = 4;
			ptr += measTime;
			}

			// Flush mtrk header
			len = ptr - (mem + 8 + (!trackNum ? 6 + 8 : 0));
			write(fh, mem, ptr - mem);
			ptr = mem;

			// =============================
			prevTime = measTime = lastNoteNum = 0;
			memset(&Playing, 0, sizeof(Playing));

			while (loopCnt--)
			{
				register unsigned char *	evt;
				unsigned char					cnt, fill;

				// Flush cache if necessary
				if (ptr >= (unsigned char *)ptn - 10)
				{
					write(fh, mem, ptr - mem);
					len += (ptr - mem);
					ptr = mem;
				}

				if (!trackNum)
				{
					// Get next chain's measure ptn
					evt = &ptn->Chains[ptn->NumChains - 1];
					if (!(marker & 0x01))
					{
						fill = *data++;
						cnt = fill & 0x7F;
						while (cnt--) evt += *evt;
					}
					if (StyleType) fill = (!repeatmark-- || marker) ? 0x80 : 0;
				}
				else
				{
					fill = (StyleType || (!loopCnt && !(ptn->Flags & VARFLAG_DEFAULT_END))) ? 0x80 : 0;
					evt = data;
				}

				// Insert a note-on for a flag event? (ie, fill/end marker, repeat marker, half meas marker)
				if (fill & 0x80)
				{
					if (marker) marker--;
					ptr = longToVlq(ptr, measTime - prevTime);
					prevTime = measTime;
					if (evtStatus)
					{
						*ptr++ = evtStatus;
						evtStatus = 0;
					}
					*ptr++ = marker;
					*ptr++ = 64;
				}

				// Insert the note on/off for all events in the measure
				cnt = *evt++ - 1;

next:			while (cnt > 1)
				{
					unsigned char		evtTime;

					evtTime = *evt++;

					switch (StyleType)
					{
						case 2:
						{
							unsigned char		status;

							status = *evt++;

							// Scale Step?
							if (status & GTREVTFLAG_SCALESTEP)
							{
								if ((status & GTREVTFLAG_SCALESTEPMASK) > 6)
								{
badstep:							ptr = (unsigned char *)BadStepStr;
									goto err2;
								}

								lastNoteNum = 60 + Maj[(status & GTREVTFLAG_SCALESTEPMASK)] + (((status >> 3) & 0x03) * 12);
								if (status & GTREVTFLAG_PITCHUP) lastNoteNum++;

								// ntf ?
								if (status & GTREVTFLAG_STEPOFFFLAG)
								{
noteoff:							if (remFromHistory(lastNoteNum))
									{
										ptr = longToVlq(ptr, (measTime + evtTime) - prevTime);
										prevTime = measTime + evtTime;
										if (evtStatus)
										{
											*ptr++ = evtStatus;
											evtStatus = 0;
										}
										*ptr++ = lastNoteNum;
										*ptr++ = 0;
									}
									goto dec2;
								}
							}

							// String #
							else
							{
								// Turn off all playing strings?
								if ((status & GTREVTFLAG_STRINGOFFMASK) == GTREVTFLAG_STRINGOFF && !(status & GTREVTFLAG_STRINGNUMMASK))
								{
									register unsigned char *	history;
									register unsigned char 		first;

									history = &Playing.Keys[0];
									first = 1;
									do
									{
										if (*history)
										{
											if (!first)
												*ptr++ = 0;
											else
											{
												ptr = longToVlq(ptr, (measTime + evtTime) - prevTime);
												prevTime = measTime + evtTime;
												if (evtStatus)
												{
													*ptr++ = evtStatus;
													evtStatus = 0;
												}
											}

											*ptr++ = *history;
											*history = *ptr++ = first = 0;

											if (ptr >= (unsigned char *)ptn - 10)
											{
												write(fh, mem, ptr - mem);
												len += (ptr - mem);
												ptr = mem;
											}
										}
									} while (++history < &Playing.Keys[MIDIKEY_HISTORY]);

									goto dec2;
								}

								{
								register unsigned char	stringNum;

								stringNum = status & GTREVTFLAG_STRINGNUMMASK;
								if (!(lastNoteNum = Chords[stringNum]))
								{
									ptr = (unsigned char *)BadChordStr;
err2:								close(fh);
									unlink(FilenamePtr);
									format_err((char *)ptr);
									goto msg;
								}

								if (stringNum > 6) stringNum = 0;
								if ((status & GTREVTFLAG_STRINGOFFMASK) == GTREVTFLAG_STRINGOFF)
								{
									lastNoteNum = StringNums[stringNum];
									goto noteoff;
								}

								if (status & GTREVTFLAG_PITCHDOWN) lastNoteNum -= 12;
								if (status & GTREVTFLAG_PITCHUP) lastNoteNum -= 24;
								StringNums[stringNum] = lastNoteNum;
								}
							}

							ptr = longToVlq(ptr, (measTime + evtTime) - prevTime);
							prevTime = measTime + evtTime;
							if (evtStatus)
							{
								*ptr++ = evtStatus;
								evtStatus = 0;
							}

							// Insert a note-off if this note # is still on
							if (addToHistory(prevTime, lastNoteNum) != 0xFFFFFFFF)
							{
								remFromHistory(lastNoteNum);
								*ptr++ = lastNoteNum;
								*ptr++ = 0;
								*ptr++ = 0;
							}

store:					*ptr++ = lastNoteNum;
							if ((*ptr++ = *evt) > 127)
							{
								ptr = (unsigned char *)BadVelStr;
								goto err2;
							}

							evt++;

							// One less evt to insert
							cnt -= 3;
							break;
						}

						case 1:
						{
							unsigned char		status;

							status = *evt++;
							if (status & BASSEVTFLAG_NOT_ON)
							{
								if (status == BASSEVTFLAG_NOTEOFF && lastNoteNum)
								{
									ptr = longToVlq(ptr, (measTime + evtTime) - prevTime);
									prevTime = measTime + evtTime;
									if (evtStatus)
									{
										*ptr++ = evtStatus;
										evtStatus = 0;
									}
									*ptr++ = lastNoteNum;
									*ptr++ = lastNoteNum = 0;
								}

dec2:							cnt -= 2;
								break;
							}

							// ============== Note-on =================

							ptr = longToVlq(ptr, (measTime + evtTime) - prevTime);
							prevTime = measTime + evtTime;
							if (evtStatus)
							{
								*ptr++ = evtStatus;
								evtStatus = 0;
							}

							// Insert a note-off for the previous note-on, but only if
							// we didn't already do so
							if (lastNoteNum)
							{
								*ptr++ = lastNoteNum;
								*ptr++ = 0;
								*ptr++ = 0;
							}

							if ((status & BASSEVTFLAG_SCALESTEPMASK) > 6) goto badstep;
							lastNoteNum = 48 + Maj[(status & BASSEVTFLAG_SCALESTEPMASK)];
							if (status & BASSEVTFLAG_OCTDOWN) lastNoteNum -= 12;
							if (status & BASSEVTFLAG_OCTUP) lastNoteNum += 12;
							if (status & GTREVTFLAG_PITCHDOWN) lastNoteNum--;
							if (status & GTREVTFLAG_PITCHUP) lastNoteNum++;
							goto store;
						}

						default:
						{
							unsigned char *	evt2;

							// Insert timing bytes
							ptr = longToVlq(ptr, (measTime + evtTime) - prevTime);
							prevTime = measTime + evtTime;

							lastNoteNum = 0;
							if (evtStatus)
							{
								lastNoteNum = 1;
								*ptr++ = evtStatus;
								evtStatus = 0;
							}

							evt2 = evt;

							for (;;)
							{
								cnt -= 3;

								// Insert note #
								if ((*ptr++ = *evt++) > 127)
								{
									ptr = (unsigned char *)BadNoteStr;
									goto err2;
								}

								// if the "roll flag" is set, insert an AFT before the note-on
								if (*evt > 127)
								{
									if (lastNoteNum)
									{
										lastNoteNum = 0;
										ptr[-2] = 0xA9;
									}
									else
									{
										ptr[-1] = 0xA9;
										*ptr++ = evt[-1];
									}
									*ptr++ = 0x01;
									*ptr++ = 0x00;
									*ptr++ = 0x99;
									*ptr++ = evt[-1];
								}
								*ptr++ = *evt++ & 0x7f;

								// flush cache if necessary
								if (ptr >= (unsigned char *)ptn - 10)
								{
									write(fh, mem, ptr - mem);
									len += (ptr - mem);
									ptr = mem;
								}

								// If the next event is on this same time, keep looping
								if (evtTime != evt[0])
								{
									// Insert note-offs for the above note-ons. Put them at a time
									// one less than the next event
									evtTime = evt[0] - 1;
									ptr = longToVlq(ptr, (measTime + evtTime) - prevTime);
									prevTime = measTime + evtTime;

									for (;;)
									{
										*ptr++ = *evt2++;
										*ptr++ = 0;
										if (++evt2 >= evt) break;

										if (ptr >= (unsigned char *)ptn - 10)
										{
											write(fh, mem, ptr - mem);
											len += (ptr - mem);
											ptr = mem;
										}

										*ptr++ = 0;
										evt2++;
									}

									// Proceed to the next beat
									goto next;
								}

								// Insert the next note-on on the same time
								*ptr++ = 0;
								evt++;
							}
						}
					}

					if (ptr >= (unsigned char *)ptn - 10)
					{
						write(fh, mem, ptr - mem);
						len += (ptr - mem);
						ptr = mem;
					}
				}
				if (trackNum) data = evt + 1;

				// Insert the note-off for the flag event
				if (fill & 0x80)
				{
					unsigned char		evtTime;

					evtTime = evt[0] - 1;
					ptr = longToVlq(ptr, (measTime + evtTime) - prevTime);
					prevTime = measTime + evtTime;
					if (evtStatus)
					{
						*ptr++ = evtStatus;
						evtStatus = 0;
					}
					*ptr++ = marker;
					*ptr++ = marker = 0;
				}

				measTime += evt[0];
			}

			if (ptr >= (unsigned char *)ptn - 16)
			{
				write(fh, mem, ptr - mem);
				len += (ptr - mem);
				ptr = mem;
			}

			if (trackNum && (ptn->Flags & VARFLAG_DEFAULT_END))
			{
				ptr = longToVlq(ptr, measTime - prevTime);
				if (evtStatus) *ptr++ = evtStatus;
				*ptr++ = 0;
				*ptr++ = 64;
				*ptr++ = 3;
				*ptr++ = 0;
				*ptr++ = 0;
			}

			// =============================
			// Write EOT
			memcpy(ptr, MtrkEOT, sizeof(MtrkEOT));
			ptr += sizeof(MtrkEOT);
			len += (ptr - mem);
			write(fh, mem, ptr - mem);

			// Adjust chunk size
			mem[0] = (unsigned char)((len >> 24) & 0xFF);
			mem[1] = (unsigned char)((len >> 16) & 0xFF);
			mem[2] = (unsigned char)((len >> 8) & 0xFF);
			mem[3] = (unsigned char)(len & 0xFF);
			lseek(fh, -((off_t)len + 4), SEEK_CUR);
			write(fh, mem, 4);

			// Do fill/ending mtrk
			if (++trackNum < 2)
			{
				unsigned char	cnt;

				lseek(fh, 0, SEEK_END);
				memcpy(mem, &MthdId[14], 8);
				ptr = mem + 8;

				data = &ptn->Chains[ptn->NumChains - 1];
				loopCnt = ((ptn->Flags & VARFLAG_DEFAULT_END) ? 0 : 1);
				if (!StyleType)
				{
					cnt = ptn->NumPtns - (ptn->NumFills & 0x7F) - loopCnt;
					loopCnt += (ptn->NumFills & 0x7F);
					goto queue;
				}
				if (loopCnt)
				{
					cnt = ptn->NumPtns - 1;
queue:			while (cnt--) data += *data;
				}

				repeatmark = 0xff;
				goto again;
			}
			}
			}

			close(fh);
			free(mem);
		}
}





static unsigned char isCutTime(void)
{
	return 0;
//	return CutTimeCtl.SelectMask & 0x01;
}



static void show_msgbox(register const char * msg)
{
	register int32_t			response;
	register GUIAPPHANDLE	app;

	app = GuiApp;
	app->WinInfo.MsgBoxBtns = GUIBTN_OK_SHOW;
	app->SelectedSubCtl = GUIBTN_OK;
	app->WinInfo.MessageWait = 0;
	app->WinInfo.Message = msg;

	// Show msg and wait for user response
	if (!GuiMsgBox(GuiApp, MainWin))
	{
		while ((response = GuiAppGetMsg(GuiApp)) >= 0)
		{
		}
	}
}

/********************* main() *********************
 * Program Entry point
 */

int main(int argc, char *argv[])
{
	if (GuiInit(&GuiApp, 0))
		printf("Can't start XWindows\r\n");
	else
	{
		MainWin = GuiApp->Window;

		GuiApp->WinInfo.TitleBar = &WindowTitle[0];
		GuiApp->SelectedCtl = GuiApp->WinInfo.ControlsList = &MakePtnCtl.Ctl;
		GuiApp->SelectedSubCtl = 0;
		GuiApp->WinInfo.Options = GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK;
		GuiApp->CreateFlags = 0;
		if (GuiWinSetValue(GuiApp, GUI_WIN_SCALE_CONTROLS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_FOCUS|
				GUI_WIN_CREATE|GUI_WIN_OPEN|GUI_WIN_SET_TITLEBAR|GUI_WIN_SHOW|GUI_WIN_SET_MINSIZE))
		{
			printf("Error creating window.\r\n");
		}
		else while (!GuiAppGetMsg(GuiApp))
		{
			if (GuiMsgIsValueChange(GuiApp->Command))
			{
				register int32_t		response;

				Operation = GuiApp->SelectedSubCtl;
				GuiApp->WinInfo.FileDlgBtns = GUIBTN_OK_SHOW|GUIBTN_CANCEL_SHOW;
				GuiApp->PathBuffer = &FileBuffer[0];
				StyleType = GuiApp->SelectedSubCtl;
				get_style_path(&FileBuffer[0]);

				if (GuiApp->SelectedCtl == &MakeMidiCtl.Ctl)
				{
					Operation |= 0x80;

					GuiApp->WinInfo.TitleBar = &MakeMidiCtl.Ctl.Label[18];

					GuiFileDlg(GuiApp, MainWin, &MidExtension[1], GUIFILE_NO_HEADING|GUIFILE_FILTER_OUT);
					while ((response = GuiAppGetMsg(GuiApp)) >= 0) ;

					// Convert BackupBand variation to MIDI
					if (response == GUIERR_DONE) variationToMidi();
				}
				else
				{
					GuiApp->WinInfo.TitleBar = &MakePtnCtl.Ctl.Label[18];
					GuiFileDlg(GuiApp, MainWin, &MidExtension[1], GUIFILE_NO_HEADING);
					while ((response = GuiAppGetMsg(GuiApp)) >= 0) ;

					// Convert MIDI file to BackupBand variation
					if (response == GUIERR_DONE) midiToVariation();
				}
			}

			else if (GuiApp->Command == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_CLOSE))
				break;
		}

		GuiDone(GuiApp);
	}

	return 0;
}
