#ifndef BB_NO_GUI
#include "Main.h"
#include "Robots.h"
#include "FileLoad.h"
#include "MidiIn.h"
#include "MidiOut.h"
#include "Setup.h"
#include "StyleData.h"
#include "AudioPlay.h"
#include "AccompSeq.h"
#include "Editor.h"

// ============================================================
// Style Editor
// We simply put BackupBand into a mode where it uses ALSA's SEQ API
// to connect to a MIDI editor like Muse, QTractor, or Rosegarden, and
// allows us to function like a sound module while the user constructs
// his drum, bass, and gtr variation/ptns in that other app.

#ifndef NO_MIDI_IN_SUPPORT
static SOUNDDEV			TempMidiDev;
static SOUNDDEV			TempAudioDev;
static unsigned char		OrigRate;

static const unsigned char Pluck[] = {6,15,5,13,4,3,9,2,10,1,7,8};

static const unsigned char Step[] = {0,0|GTREVTFLAG_PITCHUP,1,1|GTREVTFLAG_PITCHUP,2,3,3|GTREVTFLAG_PITCHUP,4,4|GTREVTFLAG_PITCHUP,5,5|GTREVTFLAG_PITCHUP,6};

static void * edStyleFilter(register void * signalHandle, register unsigned char * msg)
{
	register unsigned char	data, noteNum;

	data = msg[0];
	noteNum = msg[1];
	if (data < 0xA0)
	{
//		if (data < 0x90) msg[2] = 0;
		data &= 0x0F;
		if (!data || data >= 5)
		{
			if (msg[2] && noteNum > 11) startDrumNote((uint32_t)noteNum | ((uint32_t)msg[2] << 8) | ((uint32_t)MIDITHREADID << 24));
		}
		else switch (data)
		{
			case MUSICIAN_PAD:
			{
				break;
			}

			case MUSICIAN_GTR:
			{
				// Reset the pick attack time
				#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
				RobotInfo[MUSICIAN_GTR].Flags &= ~PICKATTACK_MASK;
				#endif

				if (noteNum >= 60)
				{
					if (noteNum <= 60 + (4*12))
					{
						noteNum -= 60;
						data = ((noteNum / 12) << 3) | GTREVTFLAG_SCALESTEP | Step[noteNum % 12] | (msg[2] ? 0 : GTREVTFLAG_STEPOFFFLAG);
						seq_gtr_event(data, msg[2]);
					}
				}
				else
				{
					noteNum -= (60 - (3*12));
					data = Pluck[noteNum % 12];
					if (data < 7 || msg[2])
					{
						if (noteNum < 60 - 12) data |= (noteNum < 12 ? GTREVTFLAG_PITCHDOWN : GTREVTFLAG_PITCHUP);
						noteNum = msg[2];
						seq_gtr_event(data | (noteNum ? 0 : GTREVTFLAG_STRINGOFF), noteNum);
					}
					else
						seq_gtr_event(GTREVTFLAG_STRINGOFF, 0);
				}
				break;
			}

			case MUSICIAN_BASS:
			{
				// Notes 48 to 71 are normal bass, 72 to 95 are
				// popped, and 24 to 47 are slapped
				if (noteNum >= 60 - 24 && noteNum < 60 + 12)
				{
					if (msg[2])
					{
						noteNum -= (60 - 24);
						data = Step[noteNum % 12];
						if (noteNum >= 12)
						{
							if (noteNum >= 24) data |= BASSEVTFLAG_OCTUP;
						}
						else
							data |= BASSEVTFLAG_OCTDOWN;
						seq_bass_event(data, msg[2]);
					}
					else
						stopAllBassNotes(BEATTHREADID);
				}
//				break;
			}
		}
	}

	// Ignore this
	return (void *)-1;
}

static void restore_midi_connection(void)
{
	register SOUNDDEV *	midiInSoundDev;

	midiInSoundDev = getNextMidiInDev(0);
	if (!TempMidiDev.Handle) closeSoundDevice(midiInSoundDev, 0);

	memcpy(midiInSoundDev, &TempMidiDev, sizeof(TempMidiDev));
	if (!TempMidiDev.Handle)
		openMidiIn(midiInSoundDev);
	else
		snd_seq_connect_from(midiInSoundDev->Handle, midiInSoundDev->Alsa.Card, midiInSoundDev->Alsa.Dev, midiInSoundDev->Alsa.SubDev);
}

static void restore_audio_connection(void)
{
	setSampleRateCtl(OrigRate);
	freeAudio(0);
	memcpy(getNextMidiOutDev(0), &TempAudioDev, sizeof(SOUNDDEV));
	loadDataSets(LOADFLAG_INSTRUMENTS);
	allocAudio();
}

static void retToSetup(void)
{
	bannerShow(0);
	restore_audio_connection();
	restore_midi_connection();
	enterSetupScreen();
}

static void edstyle_handler(void)
{
	if (GuiMsgIsPreset(GuiApp->Command))
		retToSetup();
}

static GUI_DEF_AREA(EdStyleCtls6,0) GUICFLAG_RESERVED, .Ctl.LineNum=-1, .Ctl.Ptr=(void *)CTLSTR_GTRLIST, GUI_NO_NEXT_CTL()
static GUI_DEF_LABEL(EdStyleCtls5, "Guitar:") 0, .Ctl.LineNum=-1, .NumOfLabels=1, GUI_NEXT_CTL(EdStyleCtls6)
static GUI_DEF_AREA(EdStyleCtls4,0) GUICFLAG_RESERVED, .Ctl.LineNum=-1, .Ctl.Ptr=(void *)CTLSTR_BASSLIST, GUI_NEXT_CTL(EdStyleCtls5)
static GUI_DEF_LABEL(EdStyleCtls3,"Bass:") 0, .Ctl.LineNum=-1, .NumOfLabels=1, GUI_NEXT_CTL(EdStyleCtls4)
static GUI_DEF_AREA(EdStyleCtls2,0) GUICFLAG_RESERVED, .Ctl.LineNum=-1, .Ctl.Ptr=(void *)CTLSTR_DRUMLIST, GUI_NEXT_CTL(EdStyleCtls3)
static GUI_DEF_LABEL(EdStyleCtls,"Drum kit:") 0, GUI_NEXT_CTL(EdStyleCtls2)

static void styleEdit(void)
{
	GuiMsgFunc = &edstyle_handler;

	setMidiInSiphon(&edStyleFilter, 1);

	GuiApp->SelectedSubCtl = GUIBTN_OK;
	GuiApp->WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW;
	GuiApp->WinInfo.Options = GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK;
	GuiApp->WinInfo.ControlsList = &EdStyleCtls.Ctl;
	init_setup_panel(GUI_WIN_SET_CONTROLS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_FOCUS);
	setShownCtls(CTLMASK_DRUMLIST|CTLMASK_BASSLIST|CTLMASK_GTRLIST);

	// E Major
	pickChord(4, 0, 0x01);
}

void doStyleEdit(void)
{
	// If not using JACK already, then we need to switch to JACK since apps like Muse, QTractor, etc
	// seem to require audio output via JACK. And we can't share the audio device via ALSA
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
	{
	register SOUNDDEV *	sounddev;

	sounddev = getNextAudioOutDev(0);
	memcpy(&TempAudioDev, sounddev, sizeof(SOUNDDEV));
	if (sounddev->Handle)
	{
		if (!sounddev->DevHash) goto gotJack;
		OrigRate = waveSampleRateFactor(0xff);
		freeAudio(0);
		sounddev->DevHash = 0;
		TempAudioDev.Handle = 0;
	}

	if (RobotInfo[MUSICIAN_DRUMS].PlayDev == sounddev ||
		RobotInfo[MUSICIAN_BASS].PlayDev == sounddev ||
		RobotInfo[MUSICIAN_GTR].PlayDev == sounddev)
	{
		register const char *	err;

		if ((err = open_libjack()))
		{
			show_msgbox(err);
restore:	restore_audio_connection();
			enterSetupScreen();
			return;
		}

		setSampleRateCtl(OrigRate);
		if (!loadDataSets(LOADFLAG_INSTRUMENTS)) goto restore;
		allocAudio();
	}
	}

gotJack:
#endif
	{
	register SOUNDDEV *	midiInSoundDev;

	// Do we already have MIDI IN set up to use the SEQ API?
	midiInSoundDev = getNextMidiInDev(0);
	memcpy(&TempMidiDev, midiInSoundDev, sizeof(SOUNDDEV));
	if (midiInSoundDev->Handle && midiInSoundDev->DevType == DEVTYPE_SEQ)
	{
		// Yes, so just disconnect from whomever we're connected to
		snd_seq_disconnect_from(midiInSoundDev->Handle, midiInSoundDev->Alsa.Card, midiInSoundDev->Alsa.Dev, midiInSoundDev->Alsa.SubDev);
	}
	else
	{
		closeSoundDevice(midiInSoundDev, 0);
		TempMidiDev.Handle = 0;
	}

	// Prompt user for the seq app to connect to
	//~ midiInSoundDev->DevFlags = DEVFLAG_INPUTDEV | DEVFLAG_SOFTMIDI;
	midiInSoundDev->DevType = DEVTYPE_SEQ;
	midiInSoundDev->DevHash = 0;
	midiInSoundDev->Handle = 0;

	GuiApp->WinInfo.Banner.Text = "Pick your Midi editor program";
	if ((doPickSoundDevDlg(midiInSoundDev)))
	{
		openMidiIn(midiInSoundDev);

		bannerShow(0);
		styleEdit();
	}
	else
		retToSetup();
	}
}




void positionEditorGui(void)
{
	fixup_setup_ctls(&EdStyleCtls.Ctl);
	GuiApp->SelectedCtl = &EdStyleCtls.Ctl;
	GuiApp->CreateFlags = 0;
	GuiCtlScale(GuiApp);
}

#else
void positionEditorGui(void)
{
}

void doStyleEdit(void)
{
}
#endif
#endif // NO_GUI
