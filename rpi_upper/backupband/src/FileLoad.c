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
#include "Prefs.h"
#include "MidiIn.h"
#include "MidiOut.h"
#include "AudioPlay.h"
#include "AccompSeq.h"
#include "StyleData.h"
#include "SongSheet.h"
#include "Setup.h"
#include "FileLoad.h"
#include <dirent.h>
#include <errno.h>
#ifndef O_NOATIME
#define O_NOATIME        01000000
#endif

static SOUNDDEV *			SoundDevErr;
const char *				NamePtr;
static const char *		PrefsPath;
static pthread_t			LoadThreadHandle;
#ifndef BB_NO_GUI
static void *				LoadSigHandle;
#endif

char **			CmdLineArgs;
uint32_t 		NumCmdLineArgs;
const uint32_t	MusicianHashes[] = {0x25ED5CBD, 0x77D9AA4A, 0x93087E4C, 0x0AEFADDA, 0xBDF53377};

unsigned short				WhatToLoadFlag;
unsigned char				DataPathFlag, IgnoreFlag;
static unsigned char		StyleCount;

// These must be in the same order as bit definitions of AppFlags/AppFlags2/AppFlags3
static const uint32_t AppFlagsBits[] = {
0x9276A791, // BASSON
0xF076FC81, // BASSLEGATO
0x3F224DDB, // FULLKEY
0xC488D71B, // 1FINGER
0xC00704CA, // 2KEY
0xC1B6F7E0, // WINDCTL
0xA001A4E0, // GTRCHORD
0x1501307D	// DRUMPAD
};

static const uint32_t AppFlags2Bits[] = {
0x1D84DFAA, // CLOCKFAST
0xA8DC8658, // CLOCKFASTEST
0x2304F23F, // TIMEDERR
0x918BD558, // QWERTYKEYS
0xA90A45D3, // POLARITY
0xD13E51A2, // STEREOIN
0x6B812C51, // CHGSTOPPED
0x8674E41D  // CHGMANUAL
};

static const uint32_t AppFlags3Bits[] = {
0xAEB4D549, // NODRUMS
0xA8E8686D, // NOBASS
0x99B876A8, // NOGTR
0x0ABEC700, // NOPAD
0xBC585138, // NOVARCYCLE
0xA331102B, // NOAUTOSTART
0x684E2C36,	// AUTOSTARTARM
0xB4E5E6EC  // NOREVERB
};

static const uint32_t AppFlags4Bits[] = {
0x4CF52356, // NOCHORDHOLD
0xE11AFF2A, // UPPERPAD
0x2C7D7514,	// NOTOOLTIPS
0xD5B4BBD2,	// CMDALWAYSON
0,	// Not used
0,	// Not used
0,	// Not used
0	// Not used
};

// Subdir and filename for config file
static const char		SettingsName[] = "Settings";
static const char		PrefsDirName[] = {'P','r','e','f','s','/'};
#ifndef BB_NO_GUI
// Non-zero if config settings have changed and need to be saved
unsigned char			SaveConfigFlag = 0;
#endif
static unsigned char FoundConfigPath = 0;

const char					TxtExtension[] = ".txt";
static const char			DevCorrupt1[] = "Devices preferences file is either corrupt, or an obsolete version.";
static const char			DevCorrupt2[] = "Devices preferences file is either an obsolete version, or was saved by a custom compiled version of BackBand which is incompatible with this version.";
static const char			AppName[] = {'/','B','a','c','k','u','p','B','a','n','d','/'};
static const char			InstrumentsPath[] = {'I','n','s','t','r','u','m','e','n','t','s','/','4','4','k','h','z','/','.',0};
static const char			StylesDir[] = {'S','t','y','l','e','s','/'};
static const char			CatDir[] = "Categories/";
#ifndef NO_SONGSHEET_SUPPORT
static const char			SongSheetDir[] = "Songs/";
#endif
#ifndef BB_NO_GUI
static void saveDeviceConfig(void);
#endif
static int loadConfig(char *, uint32_t);
static void loadDeviceConfig(char *, uint32_t);
static void resolve_alsa_devs(void);
static char setupDefaultOut(void);
static void process_cmdline(void);


unsigned char getNumOfStyles(void)
{
	return StyleCount;
}




static uint32_t append_appname_path(register char * buffer)
{
	memcpy(buffer, &AppName[0], sizeof(AppName));
	return sizeof(AppName);
}




/******************* get_datapath() *****************
 * Gets the path where data files such as Instruments,
 * Styles, Window layouts, and other such data is
 * found. Since BackupBand only reads (not writes)
 * this data, it may be on readonly media, unlike
 * with our Preferences data which we must write to
 * disk.
 */

static uint32_t get_datapath(register char * path)
{
	register unsigned long	size;

	switch (DataPathFlag)
	{
		case 2:
			size = get_exe_path(path);
			break;
		case 1:
			size = get_home_path(path);
			goto app;
		default:
			strcpy(path, "/opt");
			size = 4;
app:		size += append_appname_path(&path[size]);
	}
	return size;
}





uint32_t get_style_datapath(register char * path)
{
	register unsigned long	size;

	size = get_datapath(path);
	memcpy(&path[size], &StylesDir[0], sizeof(StylesDir));
	return (uint32_t)(size + sizeof(StylesDir));
}

#ifndef NO_SONGSHEET_SUPPORT
uint32_t get_songs_datapath(register char * path)
{
	register unsigned long	size;

	size = get_style_datapath(path);
	strcpy(&path[size], &SongSheetDir[0]);
	return (uint32_t)(size + sizeof(SongSheetDir) - 1);
}
#endif



/******************** post_load_error() *******************
 * Called by the "load thread" to signal the main thread of
 * an error and wait for a user response whether to continue.
 */

static void post_load_error(uint32_t sigmask)
{
	// Don't bother signaling main if it wants us to abort
	// Ditto if user wants to ignore errs
	if ((WhatToLoadFlag & sigmask) && !IgnoreFlag)
	{
#ifndef BB_NO_GUI
		// Signal main and wait for it to read our errmsg. Main will either
		// clear "WhatToLoadFlag" if it wants the load thread to abort, or clear
		// "ErrMsg" if we should continue loading
#ifdef DEBUG_GUIWINSIGNAL
		GuiWinSignal(GuiApp, LoadSigHandle, SIGNALMAIN_LOADERR, "post_load_error");
#else
		GuiWinSignal(GuiApp, LoadSigHandle, SIGNALMAIN_LOADERR);
#endif
		while ((WhatToLoadFlag & sigmask) && getErrorStr()) usleep(500);
#else
		serviceLoadThread();
#endif
	}
	else
	{
		SoundDevErr = 0;
		setErrorStr(0);
	}
}




uint32_t getInstrumentPath(register char * path)
{
	register unsigned long	size;

	// Get path to files
	size = get_datapath(path);
	memcpy(&path[size], &InstrumentsPath[0], sizeof(InstrumentsPath));
	size += (sizeof(InstrumentsPath) - 2);
	if (waveSampleRateFactor(0xFF) & 0x01) path[size - 5] = '8';
	return size;
}


#ifndef BB_NO_GUI

/*
 * Called by LOAD thread to signal main thread to display a filename.
 */
#ifdef DEBUG_GUIWINSIGNAL
#define SIGNALLOADPROGRESS(a,b) signalLoadProgress(a,b)
static void signalLoadProgress(const char * msg, register unsigned char blankFnFlag)
{
	printf("%s called signalLoadProgress()\r\n", msg);
#else
#define SIGNALLOADPROGRESS(a,b) signalLoadProgress(b)
static void signalLoadProgress(register unsigned char blankFnFlag)
{
#endif
	if (lockChord(LOADTHREADID) == LOADTHREADID && WhatToLoadFlag)
	{
		if (blankFnFlag) clearFilename();

		WhatToLoadFlagCopy = WhatToLoadFlag | LOADFLAG_INPROGRESS;
#ifdef DEBUG_GUIWINSIGNAL
		GuiWinSignal(GuiApp, (void *)LOADTHREADID, SIGNALMAIN_LOADMSG, "signalLoadProgress");
#else
		GuiWinSignal(GuiApp, (void *)LOADTHREADID, SIGNALMAIN_LOADMSG);
#endif
	}
	unlockChord(LOADTHREADID);
	sched_yield();
}
#endif // NO_GUI


static uint32_t get_prefs_dir(register char * buffer)
{
	register uint32_t		len;

	if (PrefsPath)
	{
		strcpy(buffer, PrefsPath);
		if ((len = strlen(buffer)) && buffer[len - 1] != '/') buffer[len++] = '/';
	}
	else
	{
		if (FoundConfigPath & 0x01)
			len = get_exe_path(buffer);
		else
		{
			len = get_home_path(buffer);
			len += append_appname_path(&buffer[len]);
		}
		memcpy(&buffer[len], &PrefsDirName[0], sizeof(PrefsDirName));
		len += sizeof(PrefsDirName);
	}
	buffer[len] = 0;
	return len;
}

void find_prefs_dir(void)
{
	struct stat			info;
	register uint32_t	len;
	register char *	buffer;

	FoundConfigPath = DataPathFlag = 0;
	buffer = (char *)TempBuffer;

	// Check for cmd line arg -PREFS. If so, then use this path for
	// locating Prefs files. NOTE: Prefs arg must be first
	PrefsPath = 0;
	if (NumCmdLineArgs)
	{
		register const char *	arg;

		arg = *CmdLineArgs;
		len = hash_string((unsigned char *)&arg[1]);
		if (len == 0xD9B94971)	// PREFS
		{
			CmdLineArgs++;
			NumCmdLineArgs--;
			if (NumCmdLineArgs)
			{
				PrefsPath = *CmdLineArgs++;
				NumCmdLineArgs--;
			}

			goto data;
		}
	}

	// FoundConfigPath is 0 if saving to Home/BackupBand/Prefs, 1 if saving to
	// Prefs in EXE dir, or 2 if we need to create the dir in Home
	for (;;)
	{
		len = get_prefs_dir(buffer);
		if (FoundConfigPath & 2) len -= sizeof(PrefsDirName);
		buffer[len - 1] = 0;
		if (stat(buffer, &info) != -1 && (info.st_mode & S_IFDIR)) break;
		if (!FoundConfigPath) FoundConfigPath++;
		else FoundConfigPath <<= 1;
		if (FoundConfigPath > 2)
		{
			FoundConfigPath = 0x04|0x02;
			break;
		}
	}
data:
	for (;;)
	{
		len = get_style_datapath(buffer);
		buffer[len - 1] = 0;
		if (stat(buffer, &info) != -1 && (info.st_mode & S_IFDIR)) break;
		if (DataPathFlag >= 2) break;
		DataPathFlag++;
	}
}

/******************** loadDataThread() *******************
 * The "load thread". Loads all the kits/basses/patches/styles/sobgs/etc
 * in config or exe dir.
 */

#ifndef BB_NO_GUI
static void * loadDataThread(void * arg)
{
#else
static void loadDataThread(void)
{
#endif
	char							path[PATH_MAX];
	register uint32_t			size;
	register DIR *				dirp;
	register struct dirent *dirEntryPtr;

#ifndef BB_NO_GUI
//	LoadSigHandle = GuiWinSignal(GuiApp, 0, 0);
	LoadSigHandle = (void *)LOADTHREADID;
#endif

	SoundDevErr = 0;

	if (WhatToLoadFlag & (LOADFLAG_CONFIG|LOADFLAG_AUDIODEV))
		size = get_prefs_dir(&path[0]);

	// =================================================
	if (WhatToLoadFlag & LOADFLAG_CONFIG)
	{
		// Load config file containing misc settings
		if (loadConfig(&path[0], size))
		{
			// If error, hand off the error msg to the gui thread so it can
			// display it (only the gui thread does visual output). Wait for the
			// gui thread to prompt the user what to do about the err. The gui
			// thread will then tell us whether to proceed (and if we should
			// just ignore subsequent errs, "IgnoreFlag != 0"), or abort
			// (WhatToLoadFlag = 0)
			setErrorStr((char *)TempBuffer);
			post_load_error(LOADFLAG_CONFIG);
		}

		process_cmdline();
	}

	// =================================================
	// Load audio/midi device config?
	if (WhatToLoadFlag & LOADFLAG_AUDIODEV)
	{
		#ifndef BB_NO_GUI
		copyLoadProgressMsg("audio/midi devices");
		SIGNALLOADPROGRESS("audioThread's AUDIODEV", 0);
		#endif

		// Locate the audio/midi devices the enduser saved to config file. We
		// just verify their status, and obtain info such as alsa's card, dev,
		// and sub-dev numbers. We don't open the devices yet. We wait until
		// after we load the sampled instruments. Why? The sample rate of the
		// device affects which samples we load. Also, we don't want our internal
		// audio engine started until after the samples are ready to play. On the
		// other hand, whether we load any sampled instruments depends upon whether
		// the enduser disabled the internal engine. So we first gather all of the
		// info about the device(s) set by the user, up to point where we're ready
		// to open those devices. Each device's info is stored in a SOUNDDEV struct
		if (!PrefsPath || PrefsPath[0]) loadDeviceConfig(&path[0], size);

		// Now that we've loaded all the previously saved hash #'s for the
		// devices, let's look through all the alsa card/device names for a
		// matching hash, and save each card's alsa card #. We assume that the
		// device/sub-dev #'s never change for pcm/rawmidi (but not seq).
		if (WhatToLoadFlag & LOADFLAG_AUDIODEV) resolve_alsa_devs();

		// ALSA allocates some mem to load its config file when we call some of the
		// above functions. Now that we're done getting the info, let's tell ALSA
		// to unload the info and free up that mem
		snd_config_update_free_global();
	}

	SoundDevErr = 0;

	// =================== Load the midi/mouse/pckey cmd assigns ====================
	if (WhatToLoadFlag & LOADFLAG_ASSIGNS)
	{
#ifndef BB_NO_GUI
		SIGNALLOADPROGRESS("loadThread's ASSIGNS", 1);
#endif
		if (!PrefsPath || PrefsPath[0]) loadCmdAssigns(&path[0], size);
		if (getErrorStr()) post_load_error(LOADFLAG_ASSIGNS);
	}

	// Indicate we're done loading settings
	WhatToLoadFlag &= ~(LOADFLAG_AUDIODEV|LOADFLAG_CONFIG|LOADFLAG_ASSIGNS);

	// If no other bits set, we're done loading what caller wants
	if (!WhatToLoadFlag) goto end;

	// =================== Load the instruments ====================
	if (WhatToLoadFlag & LOADFLAG_INSTRUMENTS)
	{
		register unsigned char	i;

		// Check that the SOUNDDEV devices match up to the robot settings.
		// For example, if the Drummer is set to play on the "Internal Audio"
		// device:
		//
		// 1) Make sure the sampled drum kits (waves) have been loaded.
		// 2) Make sure that the correct set of samples have been loaded per
		//		the user's choice of sample rate. For example, if the user wants
		//		48KHz, then make sure those are loaded (instead of the 44KHz set).
		//
		// On the other hand, if the Drummer is set to play on some MIDI device,
		// then:
		//
		// 1) Make sure the sampled drum kits are unloaded. Not needed.
		// 2) Make sure patch info (Pgm Change #, volume, etc) is loaded.
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
		// If the sample rate changed, we need to dump everything
		if (waveSampleRateFactor(0xff) != setSampleRateCtl(0xff))
		{
			waveSampleRateFactor(setSampleRateCtl(0xff));
			unloadAllInstruments();
		}
#endif
		if (checkMusicianWaves())
		{
#ifndef BB_NO_GUI
			setErrorStr((char *)TempBuffer);
			post_load_error(0x01);
			if (!WhatToLoadFlag) goto end;
#endif
		}

#ifndef BB_NO_GUI
		bannerCopyTo(&TxtExtension[4], 0);
#endif
		// Get path to files
		// Depending on sample rate, open the Drums, Bass, Guitar, or Pad
		// dir in either <data dir>/Instruments/44khz or <data dir>/Instruments/48khz
		size = getInstrumentPath(&path[0]);
		i = MUSICIAN_PAD + 1;
		PgmNum = 0;
		NamePtr = 0;
		do
		{
			--i;
			if ((WhatToLoadFlag & (0x0010 << i)) && !getNextInstrument(0, i))
			{
				strcpy(&path[size], getMusicianName(i));
				size += strlen(&path[size]);
				path[size++] = '/';
				path[size] = '.';
				path[size+1] = 0;

				// Open the dir for searching. If it doesn't exist, that may not be an error
				if ((dirp = opendir(&path[0])))
				{
					while ((dirEntryPtr = readdir(dirp)))
					{
						NamePtr = dirEntryPtr->d_name;
						if (NamePtr[0] != '.')
						{
							strcpy(&path[size], NamePtr);
#ifndef BB_NO_GUI
							if (lockChord(LOADTHREADID) == LOADTHREADID && WhatToLoadFlag)
							{
								WhatToLoadFlagCopy = (0x0010 << i) | LOADFLAG_INPROGRESS;
								bannerCopyTo(NamePtr, 0);
								strcat(&path[size], "/");
#ifdef DEBUG_GUIWINSIGNAL
								GuiWinSignal(GuiApp, LoadSigHandle, SIGNALMAIN_LOADMSG, "loadThread's loadInstruments()");
#else
								GuiWinSignal(GuiApp, LoadSigHandle, SIGNALMAIN_LOADMSG);
#endif
							}
							else
								strcat(&path[size], "/");
							unlockChord(LOADTHREADID);
#else
							strcat(&path[size], "/");
#endif
							loadInstrument(path, size + strlen(NamePtr) + 1, i);

							if (getErrorStr()) post_load_error(0x01);
							if (!WhatToLoadFlag) goto abort;
						}
					}

					closedir(dirp);
				}

				size--;
				while (size && path[--size] != '/');
				size++;
			}

			if (NamePtr) WhatToLoadFlag &= ~(0x0010 << i);

		} while ((WhatToLoadFlag & LOADFLAG_INSTRUMENTS) && i);

		WhatToLoadFlag |= LOADFLAG_SONGS;
	}

	{
	register uint32_t	len;

	// =================== Load the styles ====================
	size = get_datapath(&path[0]);
	if (WhatToLoadFlag & (LOADFLAG_STYLES|LOADFLAG_SONGS))
	{
		memcpy(&path[size], &StylesDir[0], sizeof(StylesDir));
		len = size + sizeof(StylesDir);
	}

	if (WhatToLoadFlag & LOADFLAG_STYLES)
	{
		strcpy(&path[len], CatDir);
		len += sizeof(CatDir) - 1;
		path[len] = '.';
		StyleCount = path[len+1] = 0;
		NamePtr = 0;
		WhatToLoadFlag |= LOADFLAG_SONGS;

		if ((dirp = opendir(&path[0])))
		{
#ifndef BB_NO_GUI
			SIGNALLOADPROGRESS("loadThread's styles", 1);
#endif
			while ((dirEntryPtr = readdir(dirp)))
			{
				NamePtr = dirEntryPtr->d_name;
				if (NamePtr[0] != '.')
				{
					register DIR *				dirp2;
					register void *			cat;
					register unsigned long	len2;

					// Load/create the category info
					if (!(cat = create_style_category(NamePtr)))
					{
						setMemErrorStr();
						post_load_error(LOADFLAG_STYLES);
					}
					else
					{
						strcpy(&path[len], NamePtr);
						len2 = len + strlen(NamePtr);
						path[len2++] = '/';
						path[len2] = '.';
						path[len2+1] = 0;
						if ((dirp2 = opendir(&path[0])))
						{
							while (WhatToLoadFlag && (dirEntryPtr = readdir(dirp2)))
							{
								NamePtr = dirEntryPtr->d_name;
								if (NamePtr[0] != '.')
								{
									strcpy(&path[len2], NamePtr);
									loadStyle(cat, &path[0]);
									if (getErrorStr()) post_load_error(LOADFLAG_STYLES);
									else StyleCount++;
								}
							}

							closedir(dirp2);
						}
					}
				}

				if (!WhatToLoadFlag) goto abort;
			}

			if (NamePtr) WhatToLoadFlag &= ~LOADFLAG_STYLES;

#ifndef NO_SONGSHEET_SUPPORT
			closedir(dirp);
		}
	}

	// =================== Load the song sheets ====================
	if (WhatToLoadFlag & LOADFLAG_SONGS)
	{
		freeSongSheets();

//		memcpy(&path[size], &StylesDir[0], sizeof(StylesDir));
//		len = size + sizeof(StylesDir);
		strcpy(&path[len], SongSheetDir);
		len += sizeof(SongSheetDir) - 1;
		path[len] = '.';
		path[len+1] = 0;
		NamePtr = 0;

		if ((dirp = opendir(&path[0])))
		{
#ifndef BB_NO_GUI
			SIGNALLOADPROGRESS("loadThread's songs", 1);
#endif
			while (WhatToLoadFlag && (dirEntryPtr = readdir(dirp)))
			{
				NamePtr = dirEntryPtr->d_name;
				if (NamePtr[0] != '.')
				{
					strcpy(&path[len], NamePtr);
					loadSongSheet(&path[0]);
					if (getErrorStr()) post_load_error(LOADFLAG_SONGS);
				}
			}

#endif
abort:	closedir(dirp);
		}

		if (NamePtr) WhatToLoadFlag &= ~LOADFLAG_SONGS;
	}
	}

end:
	// Signal main that we're done
	LoadThreadHandle = 0;
#ifndef BB_NO_GUI
#ifdef DEBUG_GUIWINSIGNAL
	GuiWinSignal(GuiApp, LoadSigHandle, SIGNALMAIN_LOAD, "loadDataThread");
#else
	GuiWinSignal(GuiApp, LoadSigHandle, SIGNALMAIN_LOAD);
#endif
//	GuiWinSignal(GuiApp, LoadSigHandle, 0);
	return 0;
#endif
}







/******************* abort_load() *******************
 * Called by Main thread to alert the load thread to abort.
 */

void abort_load(void)
{
	// Signal load thread to terminate by clearing WhatToLoadFlag
#ifndef BB_NO_GUI
	WhatToLoadFlag = WhatToLoadFlagCopy = 0;
	GuiWinUpdate(GuiApp, MainWin, GUIWFLAG_DRAW_CUSTOM);
#else
	WhatToLoadFlag = 0;
#endif
}






/****************** serviceLoadThread() ******************
 * Called by main thread to handle the load thread
 * signaling either it's done, or needs the user to
 * respond to an error msg, or update the progress
 * indicator.
 *
 * RETURN: non-zero if load thread still running.
 */

void * serviceLoadThread(void)
{
	// If Load thread doesn't have an error msg for us (ErrMsg=0),
	// then it just wants us to update the progress. If the Load
	// thread has terminated (LoadThreadHandle=0), then load is
	// done
#ifndef BB_NO_GUI
	if (LoadThreadHandle && (GuiApp->WinInfo.Message = getErrorStr()))
	{
		register char				res;
		register GUIAPPHANDLE 	app;

		app = GuiApp;
		if (app->WinInfo.Message == (char *)TempBuffer && !TempBuffer[0])
			res = setupDefaultOut();
		else
		{
			// Display the error msg (provided by the load thread) to the user and get his response
			app->WinInfo.MessageWait = (AppFlags2 & APPFLAG2_TIMED_ERR) ? 5 : 0;

			if (SoundDevErr)
			{
				app->WinInfo.MsgBoxBtns = GUIBTN_OK_SHOW|GUIBTN_RETRY_SHOW|GUIBTN_ABORT_SHOW|GUIBTN_IGNORE_SHOW;
				app->SelectedSubCtl = GUIBTN_RETRY;
			}
			else
			{
				app->WinInfo.MsgBoxBtns = GUIBTN_IGNORE_SHOW|GUIBTN_ABORT_SHOW|GUIBTN_OK_SHOW;
				app->SelectedSubCtl = GUIBTN_OK;
			}

			do_msgbox_loop();
			res = GuiLoop;

			if (SoundDevErr)
			{
				if (res != GUIBTN_RETRY) clearSoundDev(SoundDevErr);
				SoundDevErr = 0;
			}
		}

		if (res == GUIERR_QUIT || res == GUIBTN_ABORT)
		{
			// Signal load thread to terminate by WhatToLoadFlag = 0
			abort_load();
		}

		// User wants to continue (OK or IGNORE)? Regard a timeout as ignore
		if (res == GUIERR_TIMEOUT || res == GUIBTN_IGNORE) IgnoreFlag = 1;

		// Let load thread resume
		setErrorStr(0);
	}

#else
	register const char *	msg;

	if ((msg = getErrorStr()))
	{
		if (msg == (char *)TempBuffer && !TempBuffer[0])
		{
			if (setupDefaultOut() != GUIBTN_OK) abort_load();
		}
		else
		{
			show_msgbox(msg);
			if (GuiLoop == GUIERR_QUIT) abort_load();
			setErrorStr(0);
		}
	}
#endif

	// Load thread will clear "LoadThreadHandle" when it finishes its job
	return (void *)LoadThreadHandle;
}













// =================================================
// Config file save/load
// =================================================

/************** assign_robot_to_dev() **************
 * Sets the specified robot's ROBOT_INFO->PlayDev to
 * point to the specified SOUNDDEV.
 *
 * arg: Points to the robot's upper-cased name string
 * (ie, "HUMAN", "BASS", etc).
 */

static void assign_robot_to_dev(register SOUNDDEV * sounddev, register const char * arg)
{
	register uint32_t			hash;
	register unsigned char	i;

	hash = hash_string((unsigned char *)arg);
	for (i=0; i < NUM_OF_MUSICIANS; i++)
	{
		if (MusicianHashes[i] == hash)
		{
			RobotInfo[i].PlayDev = sounddev;
			break;
		}
	}
}

static uint32_t process_cmd_args(register SOUNDDEV * sounddev)
{
	register unsigned char	devNumFlag;

	devNumFlag = (!sounddev || sounddev->DevType != DEVTYPE_SEQ) ? 0 : 2; // SEQIN SEQOUT don't have dev subdev numbers
	while (NumCmdLineArgs)
	{
		register const char *	arg;

		arg = *CmdLineArgs;
		if (arg[0] == '-') break;
		CmdLineArgs++;
		NumCmdLineArgs--;
		if (arg[0] >= '0' && arg[0] <= '9')
		{
			register unsigned char	val;

			val = atoi(arg);
			if (!sounddev) return val;
			switch (devNumFlag)
			{
				case 0:
					sounddev->Alsa.Dev = val;
					break;
				case 1:
					sounddev->Alsa.SubDev = val;
			}
			devNumFlag++;
		}
		else if (sounddev && !(sounddev->DevFlags & DEVFLAG_INPUTDEV)) // MIDIIN or SEQIN don't specify robots
			assign_robot_to_dev(sounddev, arg);
	}

	return 0;
}

static void process_cmdline(void)
{
	unsigned char				flag;
	register const char *	arg;

	// Any flags passed on the cmd line?
	flag = 0;
	while (NumCmdLineArgs)
	{
		arg = *CmdLineArgs++;
		NumCmdLineArgs--;
		if (arg[0] == '-')
		{
			SOUNDDEV *				sounddev;
			register uint32_t		hash;

			hash = hash_string((unsigned char *)&arg[1]);

			if (hash == 0xFB316128) // "AUDIOOUT"
			{
				hash = DEVTYPE_AUDIO|0x80000000;
devinfo:		sounddev = getNextAudioOutDev(0);
				flag = 1;
devnums:		sounddev->DevType = (unsigned char)hash;
				sounddev->Alsa.Dev = sounddev->Alsa.SubDev = 0;
				if ((hash & 0x80000000) && NumCmdLineArgs) // JACK doesn't have a card/port name
				{
					arg = *CmdLineArgs;
					if (arg[0] == '-') continue;
					CmdLineArgs++;
					--NumCmdLineArgs;
					sounddev->DevHash = hash_string((unsigned char *)arg);
				}

				process_cmd_args(sounddev);
				continue;
			}
#ifndef NO_JACK_SUPPORT
			if (hash == 0x0E8E5A47) // "JACKOUT"
			{
				hash = DEVTYPE_AUDIO;
				goto devinfo;
			}
#endif
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
			if (hash == 0x88203BD9 || hash == 0x242939DB) // "MIDIOUT", "SEQOUT"
			{
				sounddev = 0;
				while ((sounddev = getNextMidiOutDev(sounddev)))
				{
					if (!sounddev->DevType)
					{
						hash = (hash == 0x88203BD9) ? (DEVTYPE_RAWMIDI|0x80000000) : (DEVTYPE_SEQ|0x80000000);
						goto devnums;
					}
				}
			}
#endif
#if !defined(NO_MIDI_IN_SUPPORT) || !defined(NO_SEQ_IN_SUPPORT)
			if (hash == 0x89137AD7 || hash == 0xAB8515C2) // "MIDIIN", "SEQIN"
			{
				sounddev = getNextMidiInDev(0);
				hash = (hash == 0x89137AD7) ? (DEVTYPE_RAWMIDI|0x80000000) : (DEVTYPE_SEQ|0x80000000);
				goto devnums;
			}
#endif
			if (!parse_config_flags(hash))
			{
				if (hash == 0xBBF3FBFC) // "MASTER"
				{
					MasterMidiChan = 15;
					if (NumCmdLineArgs)
					{
						arg = *CmdLineArgs;
						if (arg[0] != '-')
						{
							MasterMidiChan = process_cmd_args(0) - 1;
							if (MasterMidiChan > 17) MasterMidiChan = 16;
						}
					}
					continue;
				}

				if (hash == 0x6DAA1F52) // "CMDNOTE"
				{
					CmdSwitchNote = process_cmd_args(0);
					continue;
				}

				if (hash == 0x7578647F) // "OFF"
				{
					while (NumCmdLineArgs)
					{
						arg = *CmdLineArgs;
						if (arg[0] == '-') continue;
						CmdLineArgs++;
						--NumCmdLineArgs;
						assign_robot_to_dev(0, arg);
					}
					continue;
				}

				if (hash == 0xBE85DBAC) // "RATE"
				{
					register unsigned char	rate;

					switch ((rate = process_cmd_args(0)))
					{
						case 44:
							rate = 0;
							break;
						case 48:
							rate = 1;
							break;
						case 88:
							rate = 2;
						case 96:
							rate = 3;
					}
#ifndef NO_ALSA_AUDIO_SUPPORT
					waveSampleRateFactor(rate);
					setSampleRateCtl(rate);
#endif
					continue;
				}
			}
		}
	}

	NumCmdLineArgs = flag;
}

#ifndef BB_NO_GUI

/********************* saveConfigOther() *******************
 * Called by saveConfig() to save app-specific data to the
 * config file.
 *
 * buffer =		MAX_PATH size buffer to format data in.
 *
 * RETURN: Ptr to end of bytes formatted.
 */

static unsigned char * saveConfigFlags(register unsigned char * buffer, register const uint32_t * bits, register unsigned char flag)
{
	while (flag)
	{
		if (flag & 0x01)
		{
			*buffer++ = CONFIGKEY_FLAG;
			storeLong(*bits, buffer);
			buffer += 4;
		}

		flag >>= 1;
		bits++;
	}
	return buffer;
}

static unsigned char * saveConfigOther(register unsigned char * buffer)
{
	buffer = saveConfigFlags(buffer, &AppFlagsBits[0], AppFlags);
	buffer = saveConfigFlags(buffer, &AppFlags2Bits[0], AppFlags2);
	buffer = saveConfigFlags(buffer, &AppFlags3Bits[0], AppFlags3);
	buffer = saveConfigFlags(buffer, &AppFlags4Bits[0], AppFlags4);

	buffer[1] = get_click_delay();
	if (buffer[1] != GUI_CLICKDELAY)
	{
		*buffer = CONFIGKEY_DCLICKSPEED;
		buffer += 2;
	}

	buffer = saveAudioConfig(buffer);
	buffer = saveAccompConfig(buffer);
	return buffer;
}

/***************** create_config_file() ******************
 * Opens/creates the binary config file.
 *
 * RETURNS: File handle or -1 if an error.
 *
 * Note: Formats the full path name in GuiBuffer[].
 */

int create_config_file(const char * filename)
{
	register uint32_t		len;
	register int			fh;

	len = get_prefs_dir(GuiBuffer);
	if (FoundConfigPath & 0x04)
	{
		GuiBuffer[len - (sizeof(PrefsDirName) + sizeof(AppName) + 1)] = 0;
		mkdir(GuiBuffer, 0700);
		GuiBuffer[len - (sizeof(PrefsDirName) + sizeof(AppName) + 1)] = '/';
		FoundConfigPath &= ~0x04;
	}

	if (FoundConfigPath & 0x02)
	{
		GuiBuffer[len - (sizeof(PrefsDirName) + 1)] = 0;
		mkdir(GuiBuffer, 0700);
		GuiBuffer[len - (sizeof(PrefsDirName) + 1)] = '/';
		FoundConfigPath &= ~0x02;
	}

	strcpy(&GuiBuffer[len], filename);
	if ((fh = open(GuiBuffer, O_RDWR|O_CREAT|O_TRUNC, S_IRUSR|S_IWUSR)) == -1)
	{
	}

	return fh;
}

void yesno_msg(void)
{
	register GUIAPPHANDLE		app;

	app = GuiApp;
	app->WinInfo.MsgBoxBtns = GUIBTN_NO_SHOW|GUIBTN_YES_SHOW;
	app->SelectedSubCtl = GUIBTN_YES;
	app->WinInfo.MessageWait = 0;
	app->WinInfo.Message = (char *)TempBuffer;
}

/*********************** saveConfig() *******************
 * Saves the "Settings" binary config file, Commands files
 * (mousemap, midimap, notemap, pckeymap), and "Devices"
 * file.
 *
 * NOTE: Displays an error msg.
 */

void saveConfig(void)
{
	if (SaveConfigFlag && (!PrefsPath || PrefsPath[0]))
	{
		// If app is ending, ask user if he wants to save settings
		strcpy((char *)TempBuffer, "Save your changed settings?");
		yesno_msg();
		do_msgbox_loop();
		if (GuiLoop != GUIBTN_YES) SaveConfigFlag = 0;

		if (SaveConfigFlag & SAVECONFIG_OTHER)
		{
			register int				fh;

			if ((fh = create_config_file(&SettingsName[0])) == -1)
				show_msgbox(&SettingsName[0]);
			else
			{
				register unsigned char *	ptr;
				register unsigned long		len;

				// Write out keys
				ptr = saveConfigOther(TempBuffer);
				len = (ptr - &TempBuffer[0]);
				if (write(fh, &TempBuffer[0], len) != len)
				{
					format_syserr((char *)&TempBuffer[0], PATH_MAX);

					close(fh);

					// Delete file
//					unlink(GuiBuffer);
				}
				else
				{
					close(fh);

					// Clear flag indicating that settings need to be saved
					SaveConfigFlag &= ~SAVECONFIG_OTHER;
				}
			}
		}

		// Save midi/mouse/pckey cmd assigns if changed
		saveCmdAssigns();

		// Save device config
		saveDeviceConfig();
	}
}

#endif // NO_GUI

static unsigned char findConfigFlags(register const uint32_t match, register const uint32_t * bits, register unsigned char * flag)
{
	register unsigned char	i;
	for (i=0; i<8; i++)
	{
		if (match == *bits++)
		{
			*flag |= (0x01 << i);
			return 4;
		}
	}
	return 0;
}

unsigned char parse_config_flags(register uint32_t hash)
{
	if (findConfigFlags(hash, &AppFlagsBits[0], &AppFlags) ||
		findConfigFlags(hash, &AppFlags2Bits[0], &AppFlags2) ||
		findConfigFlags(hash, &AppFlags3Bits[0], &AppFlags3) ||
		findConfigFlags(hash, &AppFlags4Bits[0], &AppFlags4))
	{
		TempFlags = AppFlags3;
		TempFlags ^= TEMPFLAG_AUTOSTART;
		return 4;
	}

	return 0;
}

/********************* loadConfigOther() *******************
 * Called by loadConfig() to load app-specific data from the
 * config file.
 *
 * ptr =		Data to parse.
 * len =		# of bytes.
 *
 * RETURN: # of bytes parsed, 0 if unknown opcode, -1 if truncated.
 */

static int loadConfigOther(register unsigned char * ptr, register unsigned long len)
{
	register int	read;

	if (!len)
trun:	read = -1;

	else if (ptr[0] == CONFIGKEY_FLAG)
	{
		if (len < 4) goto trun;
		if (parse_config_flags(getLong(&ptr[1]))) return 4;
		read = 0;
	}

	else switch (ptr[0])
	{
		case CONFIGKEY_DCLICKSPEED:
		{
#ifndef BB_NO_GUI
			set_click_delay(ptr[1]);
#endif
			return 1;
		}
		default:
		{
			if (!(read = loadAudioConfig(ptr, len)) &&
				!(read = loadAccompConfig(ptr, len)))
			{
			}
		}
	}

	return read;
}

/********************** load_config_file() *********************
 * Loads the binary or text config file into TempBuffer[].
 *
 * filename =	Nul-term name of config file, minus path.
 *
 * RETURNS: Size of data, or 0 if config file not found.
 */

uint32_t load_config_file(register const char * filename, register unsigned char flags)
{
	char						buffer[PATH_MAX];
	register uint32_t		len;

	len = get_prefs_dir(&buffer[0]);
	strcpy(&buffer[len], filename);
	return load_text_file(&buffer[0], flags);
}

/*********************** loadConfig() *******************
 * Loads the config file.
 *
 * NOTE: 0=success. -1 if file not found. 1 if an error,
 * and returns an error msg in TempBuffer.
 *
 * Called by Load thread;
 */

static int loadConfig(char * path, uint32_t len)
{
	register uint32_t				size;
	register unsigned char *	ptr;

	if (!PrefsPath || PrefsPath[0])
	{
		#ifndef BB_NO_GUI
		// Tell gui to display progress msg
		copyLoadProgressMsg("BackupBand settings");
		SIGNALLOADPROGRESS("BackupBand settings", 0);
		#endif

		// Load the file
		strcpy(&path[len], &SettingsName[0]);
		if ((len = load_text_file(path, 2|FILEFLAG_NOEXIST|FILEFLAG_NO_NUL)))
		{
			// Transfer settings to globals. Also check file integrity
			// since it's a binary format
			size = 0;
			ptr = TempBuffer;
			while (size < len)
			{
				register int	read;

				if ((read = loadConfigOther(&ptr[size], len - size - 1)) < 0)
				{
					sprintf((char *)TempBuffer, "Truncated %s file at offset %u opcode 0x%02X", &SettingsName[0], size, ptr[size]);
					goto err;
				}

				if (!read)
				{
					sprintf((char *)TempBuffer, "Bad opcode 0x%02X at offset %u in %s file", ptr[size], size, &SettingsName[0]);
err:				return 1;
				}

				size++;
				if (len < size + read) break;
				size += read;
			}
		}
	}

	return 0;
}




char prompt_retry(register const char * str)
{
#ifndef BB_NO_GUI
	register GUIAPPHANDLE	app;

	app = GuiApp;
	app->WinInfo.MsgBoxBtns = GUIBTN_RETRY_SHOW|GUIBTN_ABORT_SHOW|GUIBTN_SKIP_SHOW;
	app->SelectedSubCtl = GUIBTN_RETRY;
	app->WinInfo.MessageWait = (AppFlags2 & APPFLAG2_TIMED_ERR) ? 5 : 0;
	app->WinInfo.Message = str;
	do_msgbox_loop();
	return GuiLoop;
#else
	show_msgbox(str);
	return GUIBTN_SKIP;
#endif
}

static const char DevicesName[] = "Devices";
#ifndef BB_NO_GUI
static const char OutDevPrompt[] = "BackupBand needs to know which audio output to use for its sound. ";
#endif

/******************** setupDefaultOut() *****************
 * Called by gui thread if the load thread can't find any
 * "Devices" config file. This is the case when the user
 * runs this app for the first time. The load thread has
 * signaled the main thread via post_load_error(). The
 * GUI thread is now in a call to serviceLoadThread() (which
 * called here). The load thread is waiting for our return
 * to see if we want to abort, or continue.
 *
 * RETURNS: GUIERR_QUIT or GUIBTN_ABORT to abort load thread,
 * or GUIBTN_TIMEOUT/GUIBTN_IGNORE/GUIBTN_OK to continue.
 */

static char setupDefaultOut(void)
{
	register SOUNDDEV *		sounddev;

#if defined(NO_ALSA_AUDIO_SUPPORT) && defined(NO_JACK_SUPPORT)
#if !defined(NO_SEQ_OUT_SUPPORT)
	sounddev = getNextMidiOutDev(0);
	sounddev->DevType = DEVTYPE_SEQ;
	sounddev->Alsa.Card = 0;
//	sounddev->DevHash = 0;
	return GUIBTN_OK;
#endif
#else
	register unsigned char	origRate;

	sounddev = getNextAudioOutDev(0);
	origRate = setSampleRateCtl(0xFF);

#ifndef BB_NO_GUI
	strcpy((char *)TempBuffer, &OutDevPrompt[0]);

#ifndef NO_JACK_SUPPORT
	strcpy((char *)&TempBuffer[sizeof(OutDevPrompt) - 1], "Do you want to use JACK? (Answer NO if you want to see a list of devices from which you can pick one.)");
	yesno_msg();
	do_msgbox_loop();
	if (GuiLoop == GUIBTN_NO)
	{
#endif
		strcpy((char *)&TempBuffer[sizeof(OutDevPrompt) - 1], "I'll show you a list of devices from which you can pick one.");
		show_msgbox((char *)TempBuffer);
		if (GuiLoop == GUIBTN_OK)
		{
#ifndef NO_JACK_SUPPORT
choose:
#endif
			sounddev->DevType = DEVTYPE_AUDIO;
			GuiApp->WinInfo.Banner.Text = sounddev->DevName;
			doPickSoundDevDlg(sounddev);
			returnToLoadScreen();
			if (GuiLoop != GUIBTN_OK || sounddev->Alsa.Card == -1) goto abort;
		}
#ifndef NO_JACK_SUPPORT
	}
	else
	{
		register const char *	err;

		// If using jack, we need to get the sample rate before loading waveforms. Load/Open jack
		// only up to the point where we get sample rate. But don't actually activate jack
		if ((err = open_libjack()))
		{
			sprintf((char *)TempBuffer, "%s. Would you like to choose another audio output?", err);
			yesno_msg();
			do_msgbox_loop();
			if (GuiLoop == GUIBTN_YES) goto choose;
			goto abort;
		}
		sounddev->DevHash = 0;
		sounddev->DevType = DEVTYPE_AUDIO;
	}

#endif
	SaveConfigFlag |= SAVECONFIG_DEVICES;
	return GUIBTN_OK;

abort:
#else // NO_GUI
	register const char *	err;

	if (!(err = open_libjack()))
	{
//		sounddev->DevHash = 0;
		sounddev->DevType = DEVTYPE_AUDIO;
		return GUIBTN_OK;
	}

	strcpy((char *)TempBuffer, err);
	show_msgbox((char *)TempBuffer);
#endif // NO_GUI
	// Disable the output device
	clearSoundDev(sounddev);

	// Restore orig sample rate
	setSampleRateCtl(origRate);

	// Tell load thread to quit
	return GUIBTN_ABORT;

#endif // ALSA_AUDIO && JACK_SUPPORT
}





/****************** openConfigDevs() *****************
 * Opens MIDI/audio devices at program start. Called by
 * GUI thread.
 * * NOTE: Displays any error msg.
 *
 * May set GuiLoop = GUIERR_QUIT if user clicks
 * window close box in response to error msg.
 *
 * loadDeviceConfig() should have been called prior.
 */

void openConfigDevs(void)
{
	// Open specified audio in/out devs (including JACK)
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
	allocAudio();
#endif

	// Open MIDI/Seq Out devs
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
	{
	register SOUNDDEV *	sounddev;

	sounddev = 0;
	while (GuiLoop != GUIERR_QUIT && (sounddev = getNextMidiOutDev(sounddev)))
	{
		if (sounddev->Alsa.Card != -1)
		{
			switch (sounddev->DevType)
			{
				case DEVTYPE_RAWMIDI:
					openMidiOut(sounddev);
					break;
				case DEVTYPE_SEQ:
					openSeqOut(sounddev);
			}
		}
	}
	}
#endif

	// Open MIDI/Seq In dev
#ifndef NO_MIDI_IN_SUPPORT
	if (GuiLoop != GUIERR_QUIT) openAllMidiIns();
#endif
}




void closeSoundDevice(register SOUNDDEV * sounddev, register unsigned char endFlag)
{
	void *	handle;

	if ((handle = sounddev->Handle))
	{
		if (sounddev->DevFlags & DEVFLAG_INPUTDEV)
		{
			switch (sounddev->DevType)
			{
				#ifndef NO_ALSA_AUDIO_SUPPORT
				case DEVTYPE_AUDIO:
	//				freeAudioIn(endFlag);
					break;
				#endif

				#if !defined(NO_MIDI_IN_SUPPORT) || !defined(NO_SEQ_IN_SUPPORT)
				default:
					closeMidiIn(sounddev);
				#endif
			}
		}
		else switch (sounddev->DevType)
		{
			#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
			case DEVTYPE_AUDIO:
				freeAudio(endFlag);
				break;
			#endif

			#ifndef NO_MIDI_OUT_SUPPORT
			case DEVTYPE_RAWMIDI:
				closeMidiOutDev(sounddev);
				break;
			#endif

			#ifndef NO_SEQ_OUT_SUPPORT
			case DEVTYPE_SEQ:
				closeSeqDev(sounddev);
			#endif
		}

		sounddev->Handle = 0;
	}

	sounddev->Alsa.Card = -1;
}




void closeAllSoundDevices(void)
{
	register SOUNDDEV *	sounddev;

	sounddev = 0;
	while ((sounddev = getNextDevice(sounddev)))
		closeSoundDevice(sounddev, 1);
}




/*************** getNextDevice() ****************
 * Returns the next SOUNDDEV device in the list.
 *
 * sounddev =	Current SOUNDDEV in the list, or 0
 * 				if starting with the first.
 */

SOUNDDEV * getNextDevice(register SOUNDDEV * sounddev)
{
	register SOUNDDEV * nextdev;

	#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
	if (!(nextdev = getNextAudioOutDev(sounddev)))
	{
		if (!(nextdev = getNextAudioInDev(sounddev)))
		{
	#endif
			#if !defined(NO_MIDI_IN_SUPPORT)
			#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
			if (!(sounddev->DevFlags & DEVFLAG_MIDITYPE))
			#else
			if (!sounddev)
			#endif
				nextdev = getNextMidiInDev(sounddev);
			#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
			else
			#endif
			#endif
				#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
				nextdev = getNextMidiOutDev(sounddev);
				#endif
	#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
		}
	}
	#endif
	return nextdev;
}

uint32_t get_out_dev_count(void)
{
	register uint32_t		index;
	register SOUNDDEV *	nextdev;

	index = 0;
	nextdev = 0;
	while ((nextdev = getNextOutDevice(nextdev)))
	{
		if (nextdev->Handle) ++index;
	}

	return index;
}

SOUNDDEV * getNextOutDevice(register SOUNDDEV * sounddev)
{
	#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
	if (!sounddev)
		sounddev = getNextAudioOutDev(0);
	#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
	else
	#endif
	#endif
		#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
		sounddev = getNextMidiOutDev(sounddev);
		#endif
	return sounddev;
}

uint32_t getDeviceIndex(register SOUNDDEV * sounddev)
{
	register SOUNDDEV *	nextdev;
	register uint32_t		index;

	if (sounddev)
	{
		index = 0;
		nextdev = 0;
		while ((nextdev = getNextOutDevice(nextdev)))
		{
			if (nextdev->Handle) ++index;
			if (sounddev == nextdev) goto out;
		}
	}

	index = 0;
out:
	return index;
}

static SOUNDDEV * check_resolved(void)
{
	register SOUNDDEV *		sounddev;

	sounddev = 0;
	while ((WhatToLoadFlag & LOADFLAG_AUDIODEV) && (sounddev = getNextDevice(sounddev)))
	{
		// Unresolved?
		if (sounddev->DevType && sounddev->Alsa.Card == -1)
		{
			register const char *	str;

			switch (sounddev->DevType)
			{
				#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
				case DEVTYPE_AUDIO:
				{
					if (sounddev->DevFlags & DEVFLAG_INPUTDEV)
						str = "Can't find your Microphone input. Make sure it's on.";
					else
						str = "Can't find your computer's audio playback device. Make sure it's on, and JACK isn't running.";
					break;
				}
				#endif

				#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_MIDI_IN_SUPPORT)
				case DEVTYPE_RAWMIDI:
				{
					if (sounddev->DevFlags & DEVFLAG_INPUTDEV)
						str = "Can't find your MIDI controller. Make sure it's on.";
					else
					{
						str = (char *)TempBuffer;
						sprintf((char *)str, "Can't find your hardware device for %s.", sounddev->DevName);
					}
					break;
				}
				#endif
			}

			SoundDevErr = sounddev;
			setErrorStr(str);
			post_load_error(LOADFLAG_AUDIODEV);
			return sounddev;
		}

		#ifdef BB_NO_GUI
		WhatToLoadFlag = 0;
		#endif
	}

	return 0;
}




/****************** resolve_alsa_devs() *******************
 * Takes the hash #'s for all alsa PCM and rawmidi devices, and
 * looks up the card # for each. Saves it in the device's SOUNDDEV,
 * Doesn't open the devices.
 *
 * Called by Load thread.
 */

static void resolve_alsa_devs(void)
{
	register SOUNDDEV *					sounddev;
	#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_MIDI_IN_SUPPORT)
	register unsigned char				alsaDevCount;
	#endif

again:
	// Count the # of alsa pcm/rawmidi devices we need to resolve. Also, resolve jack and
	// alsa sequencer devices
	alsaDevCount = 0;
	sounddev = 0;
	while ((sounddev = getNextDevice(sounddev)))
	{
		const char *	err;
#ifndef BB_NO_GUI
retry:
#endif
		// Assigned? Unresolved?
		if (sounddev->DevType && sounddev->Alsa.Card == -1)
		{
			if (sounddev->DevType == DEVTYPE_AUDIO)
			{
				#ifndef NO_JACK_SUPPORT
				if (!sounddev->DevHash)
				{
					if (!(err = open_libjack()))
					{
						sounddev->Alsa.Card = 0;
						continue;
					}

					goto bad;
				}
				else
				#else
				if (sounddev->DevHash)
				#endif
				{
					#if !defined(NO_ALSA_AUDIO_SUPPORT)
					alsaDevCount++;
					#endif
					continue;
				}

bad:			GuiLoop = GUIBTN_IGNORE;
				if (!IgnoreFlag)
				{
					setErrorStr(err);
					SoundDevErr = sounddev;
					post_load_error(LOADFLAG_AUDIODEV);
				}
				sounddev->DevType = 0;

				#ifndef BB_NO_GUI
				if (GuiLoop == GUIBTN_RETRY) goto retry;
				#endif
			}

			#if !defined(NO_SEQ_IN_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
			if (sounddev->DevType == DEVTYPE_SEQ)
			{
				if (!sounddev->DevHash)
				{
					sounddev->Alsa.Card = 0;
					continue;
				}

				#ifndef BB_NO_GUI
				pickSeqDev(sounddev, GuiApp);
				#else
				pickSeqDev(sounddev, 0);
				#endif
				if (sounddev->Alsa.Card != -1) continue;

				if (sounddev->DevFlags & DEVFLAG_INPUTDEV)
					err = "Can't find the MIDI software sending data to BackupBand. Make sure the program is running, then click retry.";
				else
				{
					sprintf((char *)TempBuffer, "Can't find the %s software synth. Make sure the software is running, then click retry.", sounddev->DevName);
					err = (char *)TempBuffer;
				}

				goto bad;
			}
			#endif

			#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_MIDI_IN_SUPPORT)
			if (sounddev->DevType == DEVTYPE_RAWMIDI) alsaDevCount++;
			#endif
		}
	}

	// Resolve any references to alsa pcm/rawmidi devices. But don't open
	// the devices yet
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_MIDI_IN_SUPPORT)
	{
	register snd_ctl_card_info_t *	cardInfo;
	int										cardNum;

	// We need to get a snd_ctl_card_info_t
	cardInfo = (snd_ctl_card_info_t *)TempBuffer;

	cardNum = -1;
	while (alsaDevCount)
	{
		register snd_ctl_t *		cardHandle;

		// Get next sound card's card number. When "cardNum" == -1, then ALSA
		// fetches the first card
		if (snd_card_next(&cardNum) < 0 ||

			// No more cards? ALSA sets "cardNum" to -1 if so
			cardNum < 0)
		{
			break;
		}

		// Open this card's control interface. We specify only the card number -- not any device nor sub-device too
		if ((cardHandle = openAlsaCtl(cardNum)))
		{
			// Tell ALSA to fill in our snd_ctl_card_info_t with info about this card
			if (snd_ctl_card_info(cardHandle, cardInfo) >= 0)
			{
				register uint32_t		hash;

				// Get card's ID (name) hash
				hash = hash_string((unsigned char *)snd_ctl_card_info_get_id(cardInfo));

				sounddev = 0;
				while (alsaDevCount && (sounddev = getNextDevice(sounddev)))
				{
					if ((sounddev->DevType == DEVTYPE_AUDIO || sounddev->DevType == DEVTYPE_RAWMIDI)
						&& hash == sounddev->DevHash && sounddev->Alsa.Card == -1)
					{
#ifndef BB_NO_GUI
						// Tell GUI thread to display progress
						copyLoadProgressMsg(snd_ctl_card_info_get_id(cardInfo));
#endif
						sounddev->Alsa.Card = cardNum;

						// One less card unresolved
						alsaDevCount--;
					}
				}
			}

			snd_ctl_close(cardHandle);
		}
	}

	// Any dev still not resolved?
	if (alsaDevCount && (sounddev = check_resolved()) && (WhatToLoadFlag & LOADFLAG_AUDIODEV)) goto again;	// retry, ignore, or ok
	}
	#endif
}





/********************* loadDeviceConfig() ********************
 * Loads the "Devices" config file from the Preferences dir,
 * and verifies the existence of those devices. The devices
 * aren't opened yet. They are only verified. NOTE: The config
 * file may not exist, which is not an error, but requires us to
 * prompt the user for a playback dev.
 *
 * Called by Load thread.
 */

static void loadDeviceConfig(char * path, uint32_t len)
{
	register SOUNDDEV *					sounddev;
	register unsigned char *			ptr;
	register const unsigned char *	endptr;

	// Open the "Devices" file if it exists
	strcpy(&path[len], &DevicesName[0]);
	ptr = TempBuffer;
	endptr = ptr + load_text_file(path, 2|FILEFLAG_NOEXIST|FILEFLAG_NO_NUL);
	if (ptr < endptr)
	{
		do
		{
			if (ptr + 4+1 > endptr)
			{
errbad:		endptr = (unsigned char *)&DevCorrupt1[0];
err:			strcpy((char *)TempBuffer, (char *)endptr);
				goto out;
			}
			{
			register uint32_t			devId;

			// Get the bus name HASH and match it to the respective SOUNDDEV
			devId = getLong(&ptr[0]);
			ptr += 4;

			sounddev = 0;
			while ((sounddev = getNextDevice(sounddev)))
			{
				if (hash_string((unsigned char *)sounddev->DevName) == devId) goto found;
			}

			endptr = (unsigned char *)&DevCorrupt2[0];
			goto err;
			}

			// Ignore config file setting if the AUDIOOUT, JACKOUT, SEQOUT, or
			// MIDIOUT were specified on the program's command line, for output. Or
			// AUDIOIN, MIDIIN, or SEQIN were specified for input
found:	if (sounddev->DevType)
			{
				if (*ptr++) ptr += 6;
			}
			else
			{
				// Retrieve DEVTYPE_NONE/AUDIO/MIDI/SEQ
				sounddev->DevType = ptr[0];

				// Not NONE?
				if (*ptr++)
				{
					if (ptr + 6 > endptr) goto errbad;
					sounddev->DevHash = getLong(ptr);
					ptr += 4;
					sounddev->Alsa.Dev = *ptr++;
					sounddev->Alsa.SubDev = *ptr++;
				}
			}
		} while (ptr < endptr);
	}

	// If "BackupBand/Prefs/Devices" doesn't exist, then assume the user has
	// never been prompted to pick a playback device. If that dev wasn't
	// specified on the cmd line, then tell GUI thread to call setupDefaultOut()
	else if (!NumCmdLineArgs)
	{
		TempBuffer[0] = 0;
out:	setErrorStr((char *)TempBuffer);
		post_load_error(LOADFLAG_AUDIODEV);
	}
}




#ifndef BB_NO_GUI

/********************* saveDeviceConfig() ********************
 * Called by the main thread to save the "Devices" config file.
 *
 * If an error, displays an error msg.
 */

static unsigned char * store_dev(register SOUNDDEV * sounddev, register unsigned char * buffer)
{
	storeLong(hash_string((unsigned char *)sounddev->DevName), buffer);
	buffer += 4;
	*buffer = sounddev->DevType;
	if (*buffer++)
	{
		storeLong(sounddev->DevHash, buffer);
		buffer += 4;
		*buffer++ = sounddev->Alsa.Dev;
		*buffer++ = sounddev->Alsa.SubDev;
	}
	return buffer;
}

static void saveDeviceConfig(void)
{
	register unsigned char *	buffer;

	// Has the user changed any device?
	if (SaveConfigFlag & SAVECONFIG_DEVICES)
	{
		{
		register SOUNDDEV * sounddev;

		buffer = TempBuffer;
		sounddev = 0;
		while ((sounddev = getNextDevice(sounddev)))
			buffer = store_dev(sounddev, buffer);
		}

		{
		register int				fh;

		if ((fh = create_config_file(&DevicesName[0])) == -1)
			show_msgbox(&DevicesName[0]);
		else
		{
			register uint32_t		len, written;

			len = (buffer - &TempBuffer[0]);
			written = write(fh, &TempBuffer[0], len);
			close(fh);

			if (written != len)
			{
				// Delete file
				unlink(GuiBuffer);

				show_msgbox("Error saving device configuration");
			}
			else
				SaveConfigFlag &= ~SAVECONFIG_DEVICES;
		}
		}
	}
}

#endif // NO_GUI




/****************** loadDataSets() ******************
 * Called by GUI thread to start a second thread that
 * loads waves, songs, styles, etc.
 *
 * Caller must set loadFlags to a non-zero bitmask of
 * LOADFLAG_xxx.
 *
 * RETURN: 0 = success. Displays an error msg.
 */

int loadDataSets(register unsigned short loadFlags)
{
	// Initially no error
	setErrorStr(0);
	IgnoreFlag = 0;

	WhatToLoadFlag = loadFlags | LOADFLAG_INPROGRESS;

	// Clear out our Header string buffer, which we'll repurpose as a buffer to
	// pass filenames to the GUI for progress display. We don't yet have any
	// file name
	#ifndef BB_NO_GUI
	bannerCopyTo(&TxtExtension[4], 0);

	if (!pthread_create(&LoadThreadHandle, 0, &loadDataThread, 0))
	{
	#endif
		// Present the load screen to the user
		initLoadScreen();

		#ifndef BB_NO_GUI
		// Handle user interaction (with the "Abort" btn), and display
		// progress msgs from the data load thread until it completes or aborts
		while (LoadThreadHandle && do_msg_loop() >= 0);
		#else
		LoadThreadHandle = (intptr_t)1;
		loadDataThread();
		#endif

		// Do final load processing for waveforms
		if (loadFlags & LOADFLAG_INSTRUMENTS) finishWaveLoad(loadFlags);

		#ifndef NO_SONGSHEET_SUPPORT
		if (loadFlags & LOADFLAG_SONGS) finishSongSheetLoad();
		#endif

		#ifndef BB_NO_GUI
		// Now that the sounds are loaded, go through the style/instrument names to
		// determine the minimum width of a selection box
		calcMinBox(loadFlags & (LOADFLAG_STYLES|LOADFLAG_INSTRUMENTS));
		#endif
		return 0;
		#ifndef BB_NO_GUI
	}

	WhatToLoadFlag = 0;
	LoadThreadHandle = 0;
	show_msgbox("Can't start load thread");
	return -1;
#endif
}







/****************** load_text_file() ******************
 * Loads a text file into the temp buffer, and nul
 * terminates it. If an error, returns an error
 * message (in the temp buffer, except for an
 * out-of-mem).
 *
 * RETURN: Size of file, or 0 if error.
 */

uint32_t load_text_file(const char * fn, unsigned char numFileLevels)
{
	register int		len;
	register int		hFile;
	struct stat			buf;

	setErrorStr(0);

	// Open the text file
	if ((hFile = open(&fn[0], O_RDONLY|O_NOATIME)) == -1)
	{
		len = errno;

		// Caller doesn't want ErrMsg set if the file doesn't exist?
		if (!(numFileLevels & FILEFLAG_NOEXIST) || len != ENOENT)
bad:		format_file_err(fn, len, numFileLevels & 0x0f);
	}
	else
	{
		register unsigned char *	ptr;
		unsigned char					nulByte;

		// Get the size
		fstat(hFile, &buf);
		len = buf.st_size;
		nulByte = ((numFileLevels & FILEFLAG_NO_NUL) ? 0 : 1);

		// Allocate a buffer to read in the whole file, plus terminating '\0'.
		// Use existing load buffer if big enough
		if (alloc_temp_buffer(len + nulByte))
		{
			ptr = TempBuffer;
			if (FILEFLAG_LOAD_AT_BUFEND & numFileLevels)
				ptr += (TempBufferSize - (len + nulByte));

			// Read in the file, and close it
			buf.st_size = read(hFile, ptr, len);
			if (buf.st_size != len)
			{
				len = errno;
				goto bad;
			}
			close(hFile);

			// Nul term it
			if (nulByte) ptr[len] = 0;

			return (uint32_t)len;
		}
	}

	if (hFile != -1) close(hFile);
	return 0;
}





/****************** format_text_err() **********************
 *	Formats an error msg (that occurred in a user-edited text
 * file) in the temp buffer.
 */

void format_text_err(register const char * errmsg, register uint32_t lineNum, register unsigned char * field)
{
	register unsigned char *		dest;

	if ((dest = TempBuffer))
	{
		{
		register uint32_t		len, room;

		room = TempBufferSize;

		// If there's an id string, copy it to the end of the temp
		// buffer because we're formatting the error msg in the same temp
		// buffer as the id string. We need to prevent overwriting
		if (field)
		{
			len = strlen((char *)field) + 1;
			room -= len;
			memmove(&dest[room], field, len);
			field = &dest[room];
		}
		else
		{
			field = &dest[room - 1];
			*field = 0;
		}
		}

		// Copy filename
		{
		register const char *		name;

		name = NamePtr;
		while (dest < field && (*dest = (unsigned char)(*name++))) dest++;
		}

		// Copy line #
		if (lineNum != 0xFFFFFFFF && (field - dest) > 6 + 5)
		{
			// For practical purposes line number doesn't exceed 5 digits
			sprintf((char *)dest, " Line %u: ", lineNum);
			dest += strlen((char *)dest);
		}
		else if ((field - dest) > 2)
		{
			*dest++ = ':';
			*dest++ = ' ';
		}
		dest[0] = 0;

		// Insert the error and id strings
		lineNum = strlen(errmsg) - 1;
		if ((field - dest) >= lineNum)
			sprintf((char *)dest, errmsg, field);

		setErrorStr((char *)TempBuffer);
	}
	else
		setMemErrorStr();
}





void format_file_err(register const char * filename, register int errnoValue, register unsigned char numFileLevels)
{
	register const char *	message;
	register const char *	start;

	// Get the err message from errno
	if (!(message = strerror(errnoValue))) message = "error";

	// Extract the filename from the path, plus optionally a few
	// dir names
	{
	register const char *	end;

	end = start = filename + strlen(filename);
	while (start > filename)
	{
		if (*(--start) == '/')
		{
			if (!(--numFileLevels))
			{
				++start;
				break;
			}
		}
	}

	errnoValue = (end - start);
	}

	// Format the message in TempBuffer, so make sure we have it, and it's big
	// enough. Caller must free_temp_buffer()
	{
	register uint32_t		len;
	register char *	end;

	len = strlen(message);
	if (!TempBuffer || (TempBufferSize < len + 3 + errnoValue && (char *)TempBuffer != filename))
	{
		free_temp_buffer();
		TempBufferSize = len + 3 + errnoValue;
		if (!(TempBuffer = (unsigned char *)malloc(TempBufferSize)))
		{
			setMemErrorStr();
			return;
		}
	}

	setErrorStr((end = (char *)TempBuffer));
	if (errnoValue >= TempBufferSize) errnoValue = TempBufferSize - 1;
	memmove(end, start, errnoValue);
	end += errnoValue;
	errnoValue = TempBufferSize - errnoValue;
	if (errnoValue > 3)
	{
		*end++ = ':';
		*end++ = ' ';
		errnoValue -= 3;
		if (errnoValue < len) len = errnoValue - 1;
		memcpy(end, message, len);
		end += len;
	}
	*end = 0;
	}
}
