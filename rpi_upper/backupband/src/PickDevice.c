// PickDevice.c for Linux
// Copyright 2013 Jeff Glatt

// PickDevice is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// PickDevice is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with PickDevice. If not, see <http://www.gnu.org/licenses/>.

#include "Options.h"
#include "Main.h"
#include "PickDevice.h"
#include "FileLoad.h"

#ifndef BB_NO_GUI
static SOUNDDEV					SndDevCopy;
static unsigned char				DoneOnce;
static char							CtlLabelBuffer[40];

static const char	OffOnStr[] = "Off\0On\0Enable\0";
static const char	DevTypeStrs[] = "None\0Audio\0MIDI\0Software";
static const char	DevTypeBoxStr[] = "Device type";
#endif

// We output directly to ALSA card. No resampling/reformatting data
static const char	CardSpec[] = "hw:%i,%u,%u";
// ALSA card name
static const char	CardCtlSpec[] = "hw:%i";
#define	EmptyStr	&CardCtlSpec[5]









#ifndef BB_NO_GUI
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
static int32_t pickNoDev(void *, GUIAPPHANDLE);
#endif
#if !defined(NO_MIDI_IN_SUPPORT) || !defined(NO_MIDI_OUT_SUPPORT)
static int32_t pickMidiDev(void *, GUIAPPHANDLE);
#endif
static void ctl_set_devtype(void);

SOUNDDEV * get_temp_sounddev(void)
{
	return &SndDevCopy;
}


static GUI_DEF_LIST(DevListCtl, pickNoDev) GUICFLAG_X_EXPAND|GUICFLAG_Y_EXPAND|GUICFLAG_OK_BTN_CLICK,	.Ctl.LineNum=-1, GUI_NO_NEXT_CTL()
#endif // NO_GUI



void clearSoundDev(register SOUNDDEV * sounddev)
{
	sounddev->Handle = 0;
	sounddev->DevType = 0;
	sounddev->Alsa.Card = -1;
}



#ifndef NO_ALSA_AUDIO_SUPPORT

//=========================================
#ifndef NO_SAMPLERATE_SUPPORT

static unsigned char OrigRate;

#ifndef BB_NO_GUI
static const char	RateStrs[] = {'4','4',0,'4','8',0,'8','8',0,'9','6',0};

static GUI_DEF_ARROWS(DevRateCtl, RateStrs, "KHz rate") 0, .Range.High=4, GUI_NEXT_CTL(DevListCtl)

unsigned char setSampleRateCtl(register unsigned char rate)
{
	if (rate < 4) DevRateCtl.Value = rate;
	if (rate == 0xFE) return (DevRateCtl.Value == 0);
	return DevRateCtl.Value;
}
#else
unsigned char setSampleRateCtl(register unsigned char rate)
{
	if (rate < 4) OrigRate = rate;
	if (rate == 0xFE) return (OrigRate == 0);
	return OrigRate;
}
#endif
#endif // NO_SAMPLERATE_SUPPORT

//==========================================

// User's choice of ALSA buffer period size
static unsigned char OrigFrameSize;

/******************* setFrameSize() *********************
 * Sets ALSA buffer size. If 0, queries.
 */

unsigned char setFrameSize(register unsigned char size)
{
	if (size)
	{
		if (size == 1) return (((128/4) - 12) == OrigFrameSize);
		OrigFrameSize = size;
	}
	return OrigFrameSize;
}

#ifndef BB_NO_GUI

static int32_t pickAudioDev(void *, GUIAPPHANDLE);
static int32_t ctl_frame_label(void *, GUIAPPHANDLE);

static GUI_DEF_ARROWS_CMD(DevFramesCtl, ctl_frame_label, "Buffer") 0,
	.Range.High=256,
	.Range.Low=1,
#ifndef NO_SAMPLERATE_SUPPORT
GUI_NEXT_CTL(DevRateCtl)
#else
GUI_NEXT_CTL(DevListCtl)
#endif

/************* ctl_frame_label() ***************
 * Returns the frame (Buffer) size as a nul-terminated
 * string in specified buffer.
 */

static int32_t ctl_frame_label(void * appdata, GUIAPPHANDLE app)
{
	register uint32_t		num;

	if (GuiApp->Command & GUICMD_GET_STR_WIDTH)
	{
		num = DevFramesCtl.Range.High;
		goto wide;
	}

	if (GuiApp->Command & GUICMD_GET_STR)
	{
		num = DevFramesCtl.Value;
wide:	sprintf((char *)GuiApp->Buffer, "%u", (num << 3) + 12);
	}

	return 0;
}

#endif // NO_GUI
#endif // NO_ALSA_AUDIO_SUPPORT

#ifndef BB_NO_GUI
/********************* redraw_list() *********************
 * Called when user clicks on the "Refresh" button.
 */

static void redraw_list(void)
{
	DoneOnce = 0;

	GuiApp->Window = MainWin;
	GuiApp->SelectedCtl = &DevListCtl.Ctl;
	GuiCtlSetValue(GuiApp, GUICVALUE_LIST_INIT);
}

static GUI_DEF_PUSH(DevRefreshCtl, "Refresh") 0,
	.NumOfLabels=1,
#ifndef NO_ALSA_AUDIO_SUPPORT
GUI_NEXT_CTL(DevFramesCtl)
#else
GUI_NEXT_CTL(DevListCtl)
#endif


static GUI_DEF_RADIO(DevTypeCtl, DevTypeStrs) GUICFLAG_LABELBOX,
	.NumOfLabels=4,
GUI_NEXT_CTL(DevRefreshCtl)





#if !defined(NO_ALSA_AUDIO_SUPPORT)
static void show_audio_related(void)
{
	register uint32_t		flag;

	// If "Use JACK" selected, hide buffer and sample rate ctls. Ditto if JACK not an allowed device type
	if (SndDevCopy.DevType != DEVTYPE_AUDIO || DevListCtl.List.CurrItemNum)
		flag = GUIUPDATE_SHOW;
	else
		flag = GUIUPDATE_HIDE;
	GuiCtlUpdate(GuiApp, MainWin, &DevFramesCtl.Ctl, flag);
	GuiCtlUpdate(GuiApp, MainWin, &DevRateCtl.Ctl, flag);
}
#endif




/*********************** dspDevName() *********************
 * Displays the specified device name.
 *
 * RETURN: 0 if another name can be displayed.
 */

static void dspDevName(const char * cardName, const char * devName)
{
	register char *			temp;
	register const char *	name;

	name = cardName;
	while (*name && *name++ == *devName) ++devName;
	while (*devName && *devName == ' ') ++devName;

	name = temp = GuiBuffer;
	while ((*temp++ = *cardName++));
	if (*devName)
	{
		*(temp - 1) = ' ';
		strcpy(temp, devName);
	}

	GuiListDrawItem(GuiApp, name);
}



static void reset_dev_numbers(void)
{
	SndDevCopy.DevHash = SndDevCopy.Alsa.Dev = SndDevCopy.Alsa.SubDev = 0;
}




/****************** pickNoDev() *****************
 * For when the user has selected the "Off or "None"
 * RADIO btn.
 */

static int32_t pickNoDev(void * appdata, GUIAPPHANDLE app)
{
	if (!app)
	{
		reset_dev_numbers();
		SndDevCopy.DevType = DEVTYPE_NONE;
		DoneOnce = 2;
	}

	return 0;
}




/****************** compare_orig() ****************
 * Checks if the user's choices are the same as
 * whatever device he has already chosen (ie, same
 * device, with same settings)
 */

extern unsigned char waveSampleRateFactor(register unsigned char);

static int compare_orig(void)
{
	register SOUNDDEV *	orig;

	orig = SndDevCopy.Original;

	// For an audio dev, check if frame size or sample rate changed
#if !defined(NO_ALSA_AUDIO_SUPPORT)
	if (SndDevCopy.DevType == DEVTYPE_AUDIO && SndDevCopy.DevHash &&
		(DevRateCtl.Value != waveSampleRateFactor(0xff) || DevFramesCtl.Value != OrigFrameSize))
	{
		goto chg;
	}
#endif

	// Check if the dev changed
	if (orig->DevType == SndDevCopy.DevType && orig->DevHash == SndDevCopy.DevHash &&
		orig->Alsa.Dev == SndDevCopy.Alsa.Dev && orig->Alsa.SubDev == SndDevCopy.Alsa.SubDev)
	{
		// Not changed
		return 1;
	}

#if !defined(NO_JACK_SUPPORT) && !defined(NO_ALSA_AUDIO_SUPPORT)
chg:
#endif
	return 0;
}



/******************** check_selection ****************
 * Checks if the LIST's currently enumerated item matches
 * the device we've currently defaulting to. If so, it
 * marks that as the currently selected item, so it will
 * be displayed as highlighted.
 */

static void check_selection(register uint16_t itemNum)
{
	// Have we already found the match (once at the start)?
	if (!DoneOnce && DevListCtl.List.CurrItemNum == (uint16_t)-1)
	{
		register SOUNDDEV *	orig;

		// No. See if the current (SndDevCopy) item's dev type, hash, dev #, and subdev # all match the original SOUNDDEV's
		orig = SndDevCopy.Original;
		if (orig->DevType == SndDevCopy.DevType && orig->DevHash == SndDevCopy.DevHash &&
			orig->Alsa.Dev == SndDevCopy.Alsa.Dev && orig->Alsa.SubDev == SndDevCopy.Alsa.SubDev)
		{
			// We got our match. Select it. Subsequent calls will do nothing
			DevListCtl.List.CurrItemNum = itemNum;
		}
	}
}

#endif // NO_GUI




#if defined(NO_SEQ_IN_SUPPORT) && defined(NO_SEQ_OUT_SUPPORT)

#ifndef BB_NO_GUI
static int32_t pickSeqDev(void * appdata, GUIAPPHANDLE app)
{
	if (!app && !DevListCtl.List.CurrItemNum)
	{
		// Set to "<Manually connect>"
		reset_dev_numbers();
		SndDevCopy.Alsa.Card = 0;
		SndDevCopy.DevType = LOADEV_SEQ;
		DoneOnce = 2;
	}

	return 0;
}
#endif

#else

/**************** openAlsaSeq, closeAlsaSeq ***********
 * We may create several ALSA SEQ midi ports, and for all
 * of them, we want to uae just one SEQ master handle.
 * This doles out that one handle.
 */

static snd_seq_t *			SeqHandle;

snd_seq_t * openAlsaSeq(register const char * name)
{
	snd_seq_t *			seq;

	if (!SeqHandle && snd_seq_open(&seq, "default", SND_SEQ_OPEN_INPUT|SND_SEQ_OPEN_OUTPUT, SND_SEQ_NONBLOCK) >= 0)
	{
		SeqHandle = seq;

		if (name) snd_seq_set_client_name(seq, name);
	}

	return SeqHandle;
}

void closeAlsaSeq(void)
{
	if (SeqHandle) snd_seq_close(SeqHandle);
	SeqHandle = 0;
}

/******************** pickSeqDev() *********************
 * Displays the list of Sequencer devices, or handles the user
 * picking a particular device from the displayed list.
 *
 * app and GUIAPP->SelectedCtl = 0 if picking a dev name. Only app = 0 if
 * enumerating the list via findSeqClient(). appdata not 0 if config file
 * resolution.
 *
 * RETURN: 0 for success if choosing a dev.
 */

int32_t pickSeqDev(void * appdata, GUIAPPHANDLE app)
{
	register snd_seq_t *			seq;
	snd_seq_t *						origseq;
	register SOUNDDEV *			sounddev;
#ifndef BB_NO_GUI
	register uint16_t				itemNum;

	if (!(sounddev = (SOUNDDEV *)appdata))
	{
		sounddev = &SndDevCopy;
		if (!app)
		{
			if (!(itemNum = DevListCtl.List.CurrItemNum))
			{
				reset_dev_numbers();
				SndDevCopy.Alsa.Card = 0;
				goto internal;
			}
		}
		else
		{
			if (!(GuiApp->Command & (GUICMD_DRAW|GUICMD_RESIZE))) goto out;
			check_selection(0);
			dspDevName("<Manually connect>", EmptyStr);
		}
	}
#else
	sounddev = (SOUNDDEV *)appdata;
#endif
	origseq = SeqHandle;
	if ((seq = openAlsaSeq(0)) >= 0)
	{
		snd_seq_client_info_t *	cinfo;
		snd_seq_port_info_t *	pinfo;
		register uint32_t			type;

		snd_seq_client_info_alloca(&cinfo);
		snd_seq_port_info_alloca(&pinfo);

		type = (sounddev->DevFlags & DEVFLAG_INPUTDEV) ? (SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ) : (SND_SEQ_PORT_CAP_WRITE|SND_SEQ_PORT_CAP_SUBS_WRITE);

		snd_seq_client_info_set_client(cinfo, -1);
		while (snd_seq_query_next_client(seq, cinfo) >= 0)
		{
			sounddev->Alsa.Dev = snd_seq_client_info_get_client(cinfo);

			// Don't list BackupBand's ports
			if (sounddev->Alsa.Dev != snd_seq_client_id(seq) && snd_seq_client_info_get_type(cinfo) == SND_SEQ_USER_CLIENT)
			{
				snd_seq_port_info_set_client(pinfo, sounddev->Alsa.Dev);
				snd_seq_port_info_set_port(pinfo, -1);

				while (snd_seq_query_next_port(seq, pinfo) >= 0)
				{
					if ((snd_seq_port_info_get_capability(pinfo) & (type|SND_SEQ_PORT_TYPE_SPECIFIC|SND_SEQ_PORT_SYSTEM_ANNOUNCE)) == type)
					{
						register uint32_t		devHash;

						sounddev->Alsa.SubDev = snd_seq_port_info_get_port(pinfo);

						// For DEVTYPE_SEQ, the hash is the client name with port name appended
						strcpy((char *)TempBuffer, snd_seq_client_info_get_name(cinfo));
						strcat((char *)TempBuffer, " ");
						strcat((char *)TempBuffer, snd_seq_port_info_get_name(pinfo));
						devHash = hash_string(TempBuffer);
#ifndef BB_NO_GUI
						// Config at program start? (Devices pref file)
						if (appdata)
						{
							if (devHash == sounddev->DevHash) goto found;
						}

						// If picking a dev by index, see if we've got our match
						else if (!app)
						{
							if (!(--itemNum))
							{
found:						if (!origseq) closeAlsaSeq();
internal:
#endif
								//  Mark it as a SEQ dev
								sounddev->DevType = DEVTYPE_SEQ;
								sounddev->Alsa.Card = 0;
								sounddev->DevHash = devHash;
#ifndef BB_NO_GUI
								DoneOnce = 2;
								goto out;
							}
						}
						else
						{
							check_selection(GuiApp->Area->ItemIndex);
							dspDevName(snd_seq_client_info_get_name(cinfo), snd_seq_port_info_get_name(pinfo));
						}
#else
						if (devHash == sounddev->DevHash)
						{
							sounddev->DevType = DEVTYPE_SEQ;
							sounddev->Alsa.Card = 0;
							goto out;
						}
#endif
					}
				}
			}
		}
#ifndef BB_NO_GUI
		if (!origseq) closeAlsaSeq();
		DoneOnce = 1;
	}

out:
#else
out:
		if (!origseq) closeAlsaSeq();
	}
#endif
	return 0;
}
#endif	//  !NO_SEQ_OUT_SUPPORT ||  !NO_SEQ_IN_SUPPORT






#ifndef BB_NO_GUI
#if !defined(NO_MIDI_IN_SUPPORT) || !defined(NO_MIDI_OUT_SUPPORT)

/********************* pickMidiDev() *********************
 * Displays the list of MIDI devices, or handles the user
 * picking a particular device from the displayed list.
 *
 * app =	0 if picking a dev name.
 *
 * RETURN: 0 for success if choosing a dev.
 */

static int32_t pickMidiDev(void * appdata, GUIAPPHANDLE app)
{
	snd_ctl_card_info_t *	cardInfo;
	snd_rawmidi_info_t *		rawMidiInfo;
	int							cardNum;
	register uint16_t			itemNum;

	if (app)
	{
		if (!(GuiApp->Command & (GUICMD_DRAW|GUICMD_RESIZE))) goto out;
	}
	else
		itemNum = DevListCtl.List.CurrItemNum;

	// Start with first card
	cardNum = -1;

	// We need to get a snd_ctl_card_info_t. Just alloc it on the stack

	snd_ctl_card_info_alloca(&cardInfo);

	// To get some info about the subdevices of this MIDI device (on the card), we need a
	// snd_rawmidi_info_t, so let's allocate one on the stack
	snd_rawmidi_info_alloca(&rawMidiInfo);

	for (;;)
	{
		register snd_ctl_t *				ctlHandle;

		// Get next sound card's card number. When "cardNum" == -1, then ALSA
		// fetches the first card
		if (snd_card_next(&cardNum) < 0 ||

		// No more cards? ALSA sets "cardNum" to -1 if so
			cardNum < 0)
		{
			break;
		}

		// Open this card's control interface. We specify only the card number -- not any device nor sub-device too
		if (!(ctlHandle = openAlsaCtl(cardNum))) continue;

		{
		int							devNum;

		// Start with the first device on this card, and list all MIDI devices
		devNum = -1;
		for (;;)
		{
			register int		subDevCount, i;

			// Get the number of the next audio device on this card
			if (snd_ctl_rawmidi_next_device(ctlHandle, &devNum) < 0 ||

			// No more MIDI devices on this card? ALSA sets "devNum" to -1 if so.
				devNum < 0)
			{
				break;
			}

			memset(rawMidiInfo, 0, snd_rawmidi_info_sizeof());

			// Tell ALSA which device (number) we want info about
			snd_rawmidi_info_set_device(rawMidiInfo, devNum);

			// Get info on the MIDI out or in section of this device
			snd_rawmidi_info_set_stream(rawMidiInfo, (SndDevCopy.DevFlags & DEVFLAG_INPUTDEV) ? 1 : 0);

			i = -1;
			subDevCount = 1;

			// More subdevices?
			while (++i < subDevCount)
			{
				// Tell ALSA to fill in our snd_rawmidi_info_t with info on this subdevice
				snd_rawmidi_info_set_subdevice(rawMidiInfo, i);
				if (snd_ctl_rawmidi_info(ctlHandle, rawMidiInfo) < 0) continue;

				// Get how many subdevices (once only)
				if (!i)
				{
					subDevCount = snd_rawmidi_info_get_subdevices_count(rawMidiInfo);

					// Tell ALSA to fill in our snd_ctl_card_info_t with info about this card
					if (snd_ctl_card_info(ctlHandle, cardInfo) < 0) break;
				}

				// Store dev values
				SndDevCopy.Alsa.Dev = devNum;
				SndDevCopy.Alsa.SubDev = i;
				SndDevCopy.DevHash = hash_string((unsigned char *)snd_ctl_card_info_get_id(cardInfo));

				// If picking an output by index, see if we've got our match
				if (!app)
				{
					if (!itemNum)
					{
						snd_ctl_close(ctlHandle);

						SndDevCopy.Alsa.Card = cardNum;
						SndDevCopy.DevType = DEVTYPE_RAWMIDI;

						DoneOnce = 2;
						goto out;
					}

					itemNum--;
				}
				else
				{
					check_selection(GuiApp->Area->ItemIndex);
					dspDevName(snd_ctl_card_info_get_name(cardInfo), snd_rawmidi_info_get_subdevice_name(rawMidiInfo));
				}
			}
		}
		}

		// Close the card's control interface after we're done listing its subdevices
		snd_ctl_close(ctlHandle);
	}

	DoneOnce = 1;
out:
	return 0;
}

#endif	// !NO_MIDI_OUT_SUPPORT || !NO_MIDI_IN_SUPPORT






#if !defined(NO_ALSA_AUDIO_SUPPORT)

/********************* pickAudioDev() *********************
 * Displays the list of audio devices, or picks a particular
 * device by user picking from the list.
 *
 *
 * RETURN: 0 for success, non-zero if can't find a specific dev.
 */

static int32_t pickAudioDev(void * appdata, GUIAPPHANDLE app)
{
	snd_ctl_card_info_t *	cardInfo;
	snd_pcm_info_t *			pcmInfo;
	int							cardNum;
	register uint16_t			itemNum;

	itemNum = DevListCtl.List.CurrItemNum;

#ifndef NO_JACK_SUPPORT
	if (SndDevCopy.DevFlags & DEVFLAG_JACK)
	{
		if (!app)
		{
			if (!itemNum)
			{
				cardNum = 0;
				reset_dev_numbers();
				goto jack;
			}
			itemNum--;
		}
		else
		{
			if (!(GuiApp->Command & (GUICMD_DRAW|GUICMD_RESIZE))) goto out;
			check_selection(0);
			dspDevName("Use JACK", EmptyStr);
		}
	}
#endif
	snd_ctl_card_info_alloca(&cardInfo);

	snd_pcm_info_alloca(&pcmInfo);

	cardNum = -1;
	for (;;)
	{
		register snd_ctl_t *	ctlHandle;
		int						devNum;

		if (snd_card_next(&cardNum) < 0 || cardNum < 0) break;

		if (!(ctlHandle = openAlsaCtl(cardNum))) continue;

		devNum = -1;
		for (;;)
		{
			register int		subDevNum;

			if (snd_ctl_pcm_next_device(ctlHandle, &devNum) < 0 || devNum < 0) break;

			memset(pcmInfo, 0, snd_pcm_info_sizeof());

			snd_pcm_info_set_device(pcmInfo, devNum);

			snd_pcm_info_set_stream(pcmInfo, (SndDevCopy.DevFlags & DEVFLAG_INPUTDEV) ? 1 : 0);

			subDevNum = 0;
			for (;;)
			{
				snd_pcm_info_set_subdevice(pcmInfo, subDevNum);
				if (snd_ctl_pcm_info(ctlHandle, pcmInfo) < 0) break;

				if (!subDevNum && snd_ctl_card_info(ctlHandle, cardInfo) < 0) break;

				if (!strcmp(snd_ctl_card_info_get_id(cardInfo), "Loopback")) break;

				if (snd_pcm_info_get_stream(pcmInfo) == ((SndDevCopy.DevFlags & DEVFLAG_INPUTDEV) ? 1 : 0))
				{
					SndDevCopy.Alsa.Dev = devNum;
					SndDevCopy.Alsa.SubDev = subDevNum;
					SndDevCopy.DevHash = hash_string((unsigned char *)snd_ctl_card_info_get_id(cardInfo));
					if (!app)
					{
						if (!itemNum)
						{
							snd_ctl_close(ctlHandle);
#ifndef NO_JACK_SUPPORT
jack:
#endif
							SndDevCopy.Alsa.Card = cardNum;
							SndDevCopy.DevType = DEVTYPE_AUDIO;

							DoneOnce = 2;
							goto out;
						}

						itemNum--;
					}
					else
					{
						check_selection(GuiApp->Area->ItemIndex);
						dspDevName(snd_ctl_card_info_get_name(cardInfo), snd_pcm_info_get_name(pcmInfo));
					}
				}

				++subDevNum;
			}
		}

		snd_ctl_close(ctlHandle);
	}

	DoneOnce = 1;
out:
	return 0;
}
#elif !defined(NO_JACK_SUPPORT)
// For when JACK is the only audio choice
static int32_t pickAudioDev(void * appdata, GUIAPPHANDLE app)
{
	if (!app && !DevListCtl.List.CurrItemNum)
	{
		// Set to "Use Jack"
		reset_dev_numbers();
		SndDevCopy.Alsa.Card = 0;
		SndDevCopy.DevType = DEVTYPE_AUDIO;
		DoneOnce = 2;
	}
}
#endif





/********************* pick_dev_handler() **********************
 * Called by GUI thread to process user input in
 * Pick Dev screen.
 */

void pick_dev_handler(void)
{
	register GUICTL *		ctl;
	register uint32_t		cmd;

	ctl = GuiApp->SelectedCtl;
	cmd = GuiApp->Command;

	if (GuiMsgIsPresetClick(cmd))
	{
		GuiLoop = GuiApp->SelectedSubCtl;
		if (GuiLoop == GUIBTN_OK)
		{
			if (DevListCtl.List.CurrItemNum == (uint16_t)-1) goto out;

			DevListCtl.Ctl.CmdFunc(0, 0);
			if (DoneOnce != 2)
			{
				// If looking for a dev, but didn't find it, then refresh list
				redraw_list();
				goto out;
			}

			// If not the same as orig, return it
			if (!compare_orig())
			{
#if !defined(NO_ALSA_AUDIO_SUPPORT)
				// Update settings
				OrigFrameSize = DevFramesCtl.Value;
#endif
			}
		}
	}

	else if (GuiMsgIsValueChange(cmd))
	{
#if !defined(NO_ALSA_AUDIO_SUPPORT)
		if (ctl == &DevListCtl.Ctl) show_audio_related();
#endif
		if (ctl == &DevTypeCtl.Ctl) ctl_set_devtype();
		if (ctl == &DevRefreshCtl.Ctl) redraw_list();
	}
out:
	return;
}





/********************* ctl_set_devtype() *********************
 * Called when user clicks on the "None/Audio/MIDI/Software" device
 * type radio buttons.
 */

static void ctl_set_devtype(void)
{
	register const char *		str;
	register unsigned char		type;

	// Translate ctl's label (string) to DEVTYPE_NONE, DEVTYPE_AUDIO, DEVTYPE_MIDI, or DEVTYPE_SEQ
	str = DevTypeCtl.Ctl.Label;
	type = DevTypeCtl.Select;
	while (type--)
	{
		while (*str++);
	}

	type = DEVTYPE_NONE;
	DevListCtl.Ctl.CmdFunc = pickNoDev;

	switch (*str)
	{
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
		case 'A':
		{
setaudio:
			type = DEVTYPE_AUDIO;
			DevListCtl.Ctl.CmdFunc = pickAudioDev;
			break;
		}
#endif

		// Off or On
		case 'O':
		{
			if (*(str + 1) != 'f')
			{
				// On. Determine AUDIO, raw MIDI, or Software (ALSA Seq)
				switch (SndDevCopy.DevFlags & (DEVFLAG_SOFTMIDI|DEVFLAG_AUDIOTYPE|DEVFLAG_MIDITYPE))
				{
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
					case DEVFLAG_AUDIOTYPE:
						goto setaudio;
#endif
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_MIDI_IN_SUPPORT)
					case DEVFLAG_MIDITYPE:
						goto setmidi;
#endif
#if !defined(NO_SEQ_IN_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
					case DEVFLAG_SOFTMIDI:
						goto setseq;
#endif
				}
			}
			break;
		}

#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_MIDI_IN_SUPPORT)
		case 'M':
		{
			if (SndDevCopy.DevFlags & DEVFLAG_MIDITYPE)
			{
setmidi:		type = DEVTYPE_RAWMIDI;
				DevListCtl.Ctl.CmdFunc = pickMidiDev;
			}
			break;
		}
#endif

#if !defined(NO_SEQ_IN_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
		case 'S':
		{
setseq:	if (SndDevCopy.DevFlags & DEVFLAG_SOFTMIDI)
			{
				type = DEVTYPE_SEQ;
				DevListCtl.Ctl.CmdFunc = pickSeqDev;
			}
//			break;
		}
#endif
	}

	// ===========================
	// Set the func used to list the device names, depending upon chosen radio btn
	if (SndDevCopy.DevType != type)
	{
		SndDevCopy.DevType = type;

		// If "None" device type selected, then remove all ctls except the device type. Otherwise
		// show all except perhaps sample rate and framesize
		GuiCtlUpdate(GuiApp, MainWin, &DevRefreshCtl.Ctl, type ? GUIUPDATE_SHOW : GUIUPDATE_HIDE);
#if !defined(NO_ALSA_AUDIO_SUPPORT)
		show_audio_related();
#endif

		// We need to refresh/redraw the list
		reset_dev_numbers();
		redraw_list();
	}
}









/********************* init_devtypes() *****************
 * Initializes the labels for the "Device Types" radio
 * buttons, depending upon the SOUNDDEV's flags.
 */

static void init_devtypes(void)
{
	register char *			to;
	register const char *	from;
	register unsigned char	flag, count;

	DevTypeCtl.Select = 0;
	DevTypeCtl.Ctl.Flags &= ~GUICFLAG_HIDE;

	// For the device type radio button, show only the ones the caller wants:
	// DEVFLAG_NODEVICE = "None"
	// DEVFLAG_AUDIOTYPE = "Audio"
	// DEVFLAG_MIDITYPE = "Midi"
	// DEVFLAG_SOFTMIDI = "Software"
	// NOTE: DEVFLAG_NODEVICE can't appear alone
	flag = count = 0;
	DevTypeCtl.Ctl.Label = to = &CtlLabelBuffer[0];
	from = &DevTypeStrs[0];
	do
	{
		if ((DEVFLAG_NODEVICE << flag) & SndDevCopy.DevFlags)
		{
			while ((*to++ = *from++));
			if (flag == SndDevCopy.DevType)
				DevTypeCtl.Select = count;
			count++;
		}
		else
			while (*from++);
	} while (++flag < 4);

	// If only 2 choices, and one of them is "None", then just show "Off" and "On"
	if (count >= 3)
	{
		from = &DevTypeBoxStr[0];
		while ((*to++ = *from++));
	}
	else
	{
		if (DEVFLAG_NODEVICE & SndDevCopy.DevFlags) DevTypeCtl.Ctl.Label = &OffOnStr[0];

		// If only 1 type, then hide radio btns
		if (count < 2)
			DevTypeCtl.Ctl.Flags |= GUICFLAG_HIDE;
	}
	DevTypeCtl.NumOfLabels = count;
	*to = 0;
}




/******************** doPickSoundDevDlg() ******************
 * Shows/operates the screen where the user picks a
 * device for MIDI/audio.
 *
 * Caller must set GUIAPP->WinInfo.Banner.Text
 */

SOUNDDEV * doPickSoundDevDlg(register SOUNDDEV * sounddev)
{
	// Make a copy of the orig SOUNDDEV, so user can "cancel"
	memcpy(&SndDevCopy, sounddev, sizeof(SOUNDDEV));

	// Save ptr so other funcs here can access it
	SndDevCopy.Original = sounddev;

	// Set the "Device Type" RADIO buttons, and their labels
	init_devtypes();

	// Set which device list gets shown, and clear the list
	SndDevCopy.DevType = -1;	// To force ctl_set_update to init ctls
	ctl_set_devtype();

	// Init and present the dialog window
//	GuiApp->WinInfo.Banner.Text = sounddev->DevName;
	GuiApp->WinInfo.Banner.Color = GUICOLOR_GOLD;
	GuiApp->WinInfo.ControlsList = &DevTypeCtl.Ctl;
	GuiApp->WinInfo.Options = GUIWIN_OPT_LIST_KEY_FOCUS|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;
	GuiApp->WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW|GUIBTN_CANCEL_SHOW;
	GuiMsgFunc = &pick_dev_handler;
	init_setup_panel(GUI_WIN_SET_CONTROLS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_BANNER_COLOR|GUI_WIN_SET_BANNER_TEXT);

	// Init "Buffer Size" and "Sample rate" ctls
#ifndef NO_ALSA_AUDIO_SUPPORT
	GuiApp->SelectedCtl = &DevFramesCtl.Ctl;
	GuiApp->ArrowsValue = OrigFrameSize;
	GuiCtlSetValue(GuiApp, GUICVALUE_NEW_VALUE);
#ifndef NO_SAMPLERATE_SUPPORT
	GuiApp->SelectedCtl = &DevRateCtl.Ctl;
	GuiApp->ArrowsValue = OrigRate;
	GuiCtlSetValue(GuiApp, GUICVALUE_NEW_VALUE);
#endif
#endif

	do
	{
		GuiLoop = GUIBTN_RETRY;
		do_msg_loop();
		if (GuiLoop == GUIERR_QUIT || GuiLoop == GUIBTN_CANCEL)
		{
			return 0;
		}
	} while (GuiLoop != GUIBTN_OK);

	closeSoundDevice(sounddev, 0);
	memcpy(sounddev, &SndDevCopy, sizeof(SOUNDDEV));
	sounddev->Handle = 0;

	snd_config_update_free_global();

	return &SndDevCopy;
}
#endif // NO_GUI

void makeAlsaCardName(register char * buffer, register SOUNDDEV * sounddev)
{
	sprintf(buffer, &CardSpec[0], sounddev->Alsa.Card, sounddev->Alsa.Dev, sounddev->Alsa.SubDev);
}

snd_ctl_t * openAlsaCtl(register int cardNum)
{
	snd_ctl_t *	cardHandle;
	char			str[64];

	sprintf(str, &CardCtlSpec[0], cardNum);
	if (snd_ctl_open(&cardHandle, str, 0) < 0) cardHandle = 0;
	return cardHandle;
}

void initPickDevVars(void)
{
#if !defined(NO_SEQ_IN_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
	SeqHandle = 0;
#endif

#ifndef NO_ALSA_AUDIO_SUPPORT
	setFrameSize((128/4) - 12);
#endif
}

/*************** positionPickDevGui() ****************
 * Sets initial position/scaling of GUI ctls based
 * upon font size.
 */

void positionPickDevGui(void)
{
#ifndef BB_NO_GUI
	GuiApp->SelectedCtl = &DevTypeCtl.Ctl;
	GuiApp->CreateFlags = 0;
	GuiCtlScale(GuiApp);
#endif // NO_GUI
}
