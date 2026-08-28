/* Converts a WAVE file into BackupBand's proprietary compressed "instrument" format. */

#include "BUTT.h"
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
#include <alsa/asoundlib.h>
#include <pthread.h>
#include <sched.h>
#include "WaveCmp.h"
#ifndef O_NOATIME
#define O_NOATIME        01000000
#endif






//============== CONST DATA ===============
static const char	WindowTitle[] = "WAVE Converter";
static const char	WavExtension[] = ".WAV\0";
static const char	CmpExtension[] = ".CMP\0";
static const char	WaveCmpName[] = "libwavecmp.so";
static const char	HomeStr[] = "HOME";
static const char AppName[] = {'/','B','a','c','k','u','p','B','a','n','d','/'};
static const char	InstrumentsPath[] = {'I','n','s','t','r','u','m','e','n','t','s','/',0};

//============== DATA ===============
static GUIAPPHANDLE			GuiApp;
static GUIWINHANDLE			MainWin;
static WaveCmpConvertPtr *	WaveConvert;
static WaveCmpDirPtr *		DirConvert;
static char						FileBuffer[PATH_MAX];

static GUI_DEF_PUSH(CmpConvertCtl, "CMP Folder\0CMP File\0DeCompress\0\0") GUICFLAG_LABELBOX, .Ctl.LineNum=-1, GUI_NO_NEXT_CTL()
static GUI_DEF_PUSH(WaveConvertCtl, "WAVE Folder\0WAVE File\0Compress\0\0") GUICFLAG_LABELBOX, GUI_NEXT_CTL(CmpConvertCtl)

static unsigned char			DataPathFlag;














#pragma pack(1)

/////////////////////// WAVE File Stuff /////////////////////
// An IFF file header looks like this
typedef struct
{
	unsigned char	ID[4];	// could be {'R', 'I', 'F', 'F'} or {'F', 'O', 'R', 'M'}
	uint32_t			Length;	// Length of subsequent file (including remainder of header). This is in
							// Intel reverse byte order if RIFF, Motorola format if FORM.
	unsigned char	Type[4];	// {'W', 'A', 'V', 'E'} or {'A', 'I', 'F', 'F'}
} FILE_head;

// An IFF chunk header looks like this
typedef struct
{
	unsigned char	ID[4];	// 4 ascii chars that is the chunk ID
	uint32_t			Length;	// Length of subsequent data within this chunk. This is in Intel reverse byte
							// order if RIFF, Motorola format if FORM. Note: this doesn't include any
							// extra byte needed to pad the chunk out to an even size.
} CHUNK_head;

// WAVE fmt chunk
typedef struct {
	short				wFormatTag;
	unsigned short	wChannels;
	uint32_t			dwSamplesPerSec;
	uint32_t			dwAvgBytesPerSec;
	unsigned short	wBlockAlign;
	unsigned short	wBitsPerSample;
  // Note: there may be additional fields here, depending upon wFormatTag
} FORMAT;

typedef struct {
	FILE_head		head;
	CHUNK_head		fmt;
	FORMAT			fmtdata;
} WAVESTART;

// WAVE Sample Loop struct
typedef struct
{
	int32_t			dwIdentifier;
	int32_t			dwType;
	uint32_t			dwStart;
	uint32_t			dwEnd;
	int32_t			dwFraction;
	int32_t			dwPlayCount;
} SAMPLELOOP;

// WAVE Smpl chunk
typedef struct
{
	int32_t	dwManufacturer;
	int32_t	dwProduct;
	int32_t	dwSamplePeriod;
	int32_t	dwMIDIUnityNote;
	int32_t	dwMIDIPitchFraction;
	int32_t	dwSMPTEFormat;
	int32_t	dwSMPTEOffset;
	int32_t	cSampleLoops;
	int32_t	cbSamplerData;
} SAMPLER;

typedef struct
{
	CHUNK_head		head;
	SAMPLER			smpl;
	SAMPLELOOP		smploop;
} SMPL;

#define WAVEFLAG_STEREO		0x01
#define WAVEFLAG_48000		0x10
#define WAVEFLAG_88200		0x20
#define WAVEFLAG_96000		0x30

// Holds info about one loaded waveform
typedef struct {
	uint32_t					WaveformLen;	// Size of data in 16-bit samples -- not frames nor bytes
	uint32_t					CompressPoint;	// Sample offset to 8-bit bytes
	uint32_t					LoopBegin;		// Sample offset to loop start. If LoopBegin >= WaveformLen, then no loop
	uint32_t					LoopEnd;			// Sample offset to loop end
	unsigned char			WaveFlags;
	unsigned char			Unused;
	char						WaveForm[1];	// Loaded wave data. Size=WaveformLen*2
} WAVEFORM_INFO;

typedef struct {
	uint32_t					WaveformLen;	// Size of data in 16-bit samples -- not frames nor bytes
	uint32_t					CompressPoint;	// Sample offset to 8-bit bytes
	uint32_t					LoopBegin;		// Sample offset to loop start. If LoopBegin >= WaveformLen, then no loop
	uint32_t					LoopEnd;			// Sample offset to loop end
	unsigned char			WaveFlags;
} DRUMBOXFILE;
#pragma pack()

static WAVESTART WaveStart = {
	{{'R', 'I', 'F', 'F'}, 4+0, {'W', 'A', 'V', 'E'}},
	{{'f', 'm', 't', ' '}, sizeof(FORMAT)},
	{1, 2, 44100, 0, 0, 16},
};

static CHUNK_head WaveData = {
	{'d', 'a', 't', 'a'}, 0,
};

static SMPL WaveLoop = {
	{{'s', 'm', 'p', 'l'}, sizeof(SMPL) - 8},
	{0,0,22675,60,0,0,0,1,0},
	{0,0,0,0,0,0},
};

static const uint32_t	LoopRates[] = {22676, 20833, 11338, 10417};
static const uint32_t	Rates[] = {44100, 48000, 88200, 96000};
static const char			DidNotOpen[] = " didn't open";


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

/************************** fileCat() ***************************
 * Puts the specified extension on the specified filename,
 * replacing any old extension.
 *
 * pch =	File name to append the extension to. Must be in a
 *			buffer of PATH_MAX size.
 * pchCat=	Extension to append, including the '.'
 */

static void fileCat(char * pchName, const char * pchCat)
{
	register char * pch;

	pch = pchName + (strlen(pchName) - 1);

	// back up to '.' or '\\'
	while (*pch != '.')
	{
		if (*pch == '\\' || pch <= pchName)
		{
			// no extension, add one
			pch = pchName;
			break;
		}

		--pch;
	}

	strcpy(pch, pchCat);
}

/*********************** get_exe_path() **********************
 * Copies the path of this EXE into the passed buffer.
 *
 * RETURNS: Size of path in CHARs.
 */

static uint32_t get_exe_path(char * buffer)
{
	char							linkname[64];
	register unsigned long	offset;

	snprintf(&linkname[0], sizeof(linkname), "/proc/%i/exe", getpid());
	offset = readlink(&linkname[0], buffer, PATH_MAX);
	if (offset == (unsigned long)-1)
	{
		register const char	*ptr;

		// Get the path to the user's home dir
		if (!(ptr = getenv(&HomeStr[0]))) ptr = &HomeStr[4];
		strcpy(buffer, ptr);
		offset = strlen(buffer);
	}
	else
	{
		offset = strlen(buffer);
		while (offset && buffer[offset - 1] != '/') --offset;
	}

	if (offset && buffer[offset - 1] != '/') buffer[offset++] = '/';

	buffer[offset] = 0;

	return offset;
}

static uint32_t get_home_path(register char * buffer)
{
	register const char *	ptr;
	register uint32_t			len;

	if ((ptr = getenv(HomeStr)))
	{
		strcpy(buffer, ptr);
		len = strlen(buffer);
	}
	else
	{
		buffer[0] = '.';
		len = 1;
	}

	return len;
}

static uint32_t append_appname_path(register char * buffer)
{
	memcpy(buffer, &AppName[0], sizeof(AppName));
	return sizeof(AppName);
}

static uint32_t get_datapath(register char * path)
{
	register uint32_t	size;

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

static uint32_t get_instruments_datapath(register char * path)
{
	register uint32_t	size;

	size = get_datapath(path);
	memcpy(&path[size], &InstrumentsPath[0], sizeof(InstrumentsPath));
	return size + sizeof(InstrumentsPath);
}

static void find_prefs_dir(void)
{
	struct stat			info;
	register uint32_t	len;
	register char *	buffer;

	DataPathFlag = 0;
	buffer = FileBuffer;

	for (;;)
	{
		len = get_instruments_datapath(buffer);
		buffer[len - 1] = 0;
		if (stat(buffer, &info) != -1 && (info.st_mode & S_IFDIR)) break;
		if (DataPathFlag >= 2) break;
		DataPathFlag++;
	}
}

static void filename_error(void)
{
	show_msgbox(&FileBuffer[0]);
}

/************************ compressLoad() ********************
 * Reads in a compressed backupband sound file, and writes an
 * uncompressed WAVE.
 *
 * RETURNS: 0 = success, error msg = fail.
 *
 * If an error, copies a nul-terminated msg to FileBuffer[].
 */

static const char * compressLoad(void)
{
	register WAVEFORM_INFO *waveInfo;
	register const char *	message;
	unsigned long				size;
	register int				inHandle;

	message = &DidNotOpen[0];
	waveInfo = 0;

	// Open the WAVE file for reading
	if ((inHandle = open(&FileBuffer[0], O_RDONLY|O_NOATIME)) != -1)
	{
		DRUMBOXFILE					drum;

		message = " is a bad WAVE file";

		// Read in File header
		if (read(inHandle, &drum, sizeof(DRUMBOXFILE)) == sizeof(DRUMBOXFILE))
		{
			struct stat			buf;

			if (drum.WaveformLen >= drum.CompressPoint && (drum.LoopBegin == (uint32_t)-1 || drum.LoopBegin < drum.WaveformLen) && (drum.LoopEnd == (uint32_t)-1 || drum.LoopEnd > drum.LoopBegin))
			{
				// Allocate a WAVEFORM_INFO to load in the wave data
				fstat(inHandle, &buf);
				size = buf.st_size - sizeof(DRUMBOXFILE);
				if (!(waveInfo = (WAVEFORM_INFO *)malloc(size + sizeof(WAVEFORM_INFO) - 1)))
				{
					strcpy(&FileBuffer[0], "No memory");
					close(inHandle);
					goto badout;
				}

				memset(waveInfo, 0, sizeof(WAVEFORM_INFO));
				waveInfo->WaveformLen = drum.WaveformLen;
				waveInfo->CompressPoint = drum.CompressPoint;
				waveInfo->LoopBegin = drum.LoopBegin;
				waveInfo->LoopEnd = drum.LoopEnd;
				waveInfo->WaveFlags = drum.WaveFlags;
				if (read(inHandle, &waveInfo->WaveForm[0], size) == size) message = 0;
			}
		}

		close(inHandle);
	}

	if (!message)
	{
		fileCat(&FileBuffer[0], ".wav");

		if ((inHandle = open(&FileBuffer[0], O_RDWR|O_CREAT|O_TRUNC, S_IRUSR|S_IWUSR)) == -1)
		{
			// Error
			message = " can't create!";
		}
		else
		{
			WaveData.Length = (waveInfo->WaveformLen << 1);
			WaveStart.head.Length = sizeof(WAVESTART) + WaveData.Length;
			if (waveInfo->LoopEnd > waveInfo->LoopBegin) WaveStart.head.Length += sizeof(SMPL);
			WaveStart.fmtdata.wChannels = (waveInfo->WaveFlags & WAVEFLAG_STEREO) ? 2 : 1;
			WaveStart.fmtdata.dwSamplesPerSec = Rates[waveInfo->WaveFlags >> 4];
			WaveStart.fmtdata.dwAvgBytesPerSec = WaveStart.fmtdata.dwSamplesPerSec * 2 * WaveStart.fmtdata.wChannels;
			WaveStart.fmtdata.wBlockAlign = 2 * WaveStart.fmtdata.wChannels;
			message = " can't save";

			if (write(inHandle, &WaveStart, sizeof(WAVESTART)) == sizeof(WAVESTART))
			{
				if (waveInfo->LoopEnd > waveInfo->LoopBegin)
				{
					WaveLoop.smpl.dwSamplePeriod = LoopRates[waveInfo->WaveFlags >> 4];
					WaveLoop.smploop.dwStart = waveInfo->LoopBegin >> 1;
					WaveLoop.smploop.dwEnd = waveInfo->LoopEnd >> 1;
					if (write(inHandle, &WaveLoop, sizeof(SMPL)) != sizeof(SMPL)) goto end2;
				}

				if (write(inHandle, &WaveData, 8) == 8)
				{
					size = (waveInfo->CompressPoint << 1);
					if (write(inHandle, &waveInfo->WaveForm[0], size) == size)
					{
						char *		ptr;
						short			pt;

						ptr = ((char *)&waveInfo->WaveForm[0]) + size;
						size = waveInfo->WaveformLen - waveInfo->CompressPoint;
						while (size--)
						{
							pt = *ptr++;
							if (write(inHandle, &pt, 2) != 2) goto end2;
						}

						message = 0;
					}
				}
			}

end2:		close(inHandle);
		}
	}

	if (message)
	{
		// Error
		register char *pstr;
		register char *copy;
		register unsigned char	two;

		two = 2;
		pstr = &FileBuffer[0] + strlen(&FileBuffer[0]);
		while (pstr > &FileBuffer[0])
		{
			if (*(--pstr) == '/')
			{
				if (!(--two))
				{
					++pstr;
					copy = &FileBuffer[0];
					while ((*(copy)++ = *(pstr)++));
					break;
				}
			}
		}

		strcat(&FileBuffer[0], message);
	}

	if (waveInfo) free(waveInfo);
badout:
	return message;
}

static void WaveDeCmpDir(void)
{
	register struct dirent *	dirEntryPtr;
	register uint32_t				size;
	register DIR *					dirp;

	size = strlen(FileBuffer);
	if (FileBuffer[size - 1] == '/') size--;
	FileBuffer[size] = 0;

	// Open the dir for searching
	if (!(dirp = opendir(&FileBuffer[0])))
		show_msgbox("Can't access folder");
	else
	{
		FileBuffer[size++] = '/';

		// Get next file/dir in the dir
		while ((dirEntryPtr = readdir(dirp)))
		{
			register uint32_t	len;

			// Check that name ends in .cmp
			len = strlen(dirEntryPtr->d_name);
			if (len > 4 && !strcasecmp(&dirEntryPtr->d_name[len - 4], &CmpExtension[0]))
			{
				strcpy(&FileBuffer[size], dirEntryPtr->d_name);
				if (compressLoad())
				{
					filename_error();
					break;
				}
			}
		}

		closedir(dirp);
	}
}





/************************* open_wavecmp() **************************
 * Loads the WaveCmp library, and fills in our global WaveConvert
 * with a pointer to the DLL's function that we need to call.
 *
 * RETURNS: A handle to the open DLL if all goes well, or 0 if an
 * error.
 */

static void * open_wavecmp(void)
{
   register void *	handle;
	register char *	name;

	// =============================
	name = (char *)&WaveCmpName[0];
again:
	if (!(handle = dlopen(name, RTLD_LAZY)))
	{
		if (name != &FileBuffer[0])
		{
			register unsigned long	offset;

			offset = get_exe_path(&FileBuffer[0]);
			strcpy(&FileBuffer[offset], name);
			name = &FileBuffer[0];
			goto again;
		}

		show_msgbox("Can't load WaveCmp!");
	}
	else
	{
		if (!(DirConvert = (WaveCmpDirPtr *)dlsym(handle, "WaveCmpDir")) || !(WaveConvert = (WaveCmpConvertPtr *)dlsym(handle, "WaveCmpConvert")))
		{
			dlclose(handle);
			show_msgbox("Need a later version of WaveCmp!");
			handle = 0;
		}
	}

	return handle;
}








/************************** main() **********************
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
		GuiApp->SelectedCtl = GuiApp->WinInfo.ControlsList = &WaveConvertCtl.Ctl;
		GuiApp->SelectedSubCtl = 0;
		GuiApp->WinInfo.Options = GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK;
		GuiApp->CreateFlags = 0;
		if (GuiWinSetValue(GuiApp, GUI_WIN_SCALE_CONTROLS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_FOCUS|
				GUI_WIN_CREATE|GUI_WIN_OPEN|GUI_WIN_SET_TITLEBAR|GUI_WIN_SHOW|GUI_WIN_SET_MINSIZE))
		{
			printf("Error creating window.\r\n");
		}
		else
		{
			register void *	handle;

			if ((handle = open_wavecmp()))
			{
				find_prefs_dir();

				while (GuiAppGetMsg(GuiApp) >= 0)
				{
					if (GuiMsgAction(GuiApp->Command) == GUIMSG_ACTION_WINDOW_CLOSE) goto done;

					if (GuiMsgIsValueChange(GuiApp->Command))
					{
						register GUICTL *			ctl;
						register unsigned char	operation;

						ctl = GuiApp->SelectedCtl;
						operation = GuiApp->SelectedSubCtl;
						if (ctl <= &WaveConvertCtl.Ctl && ctl >= &CmpConvertCtl.Ctl)
						{
							register int32_t		response;

  							GuiApp->WinInfo.FileDlgBtns = GUIBTN_OK_SHOW|GUIBTN_CANCEL_SHOW;
							GuiApp->PathBuffer = &FileBuffer[0];
							if (ctl == &WaveConvertCtl.Ctl || !FileBuffer[0]) get_instruments_datapath(&FileBuffer[0]);
							response = GUIFILE_NO_HEADING;

							if (ctl == &WaveConvertCtl.Ctl)
							{
								GuiApp->WinInfo.TitleBar = "Pick Wave file";
								if (!operation)
								{
									GuiApp->WinInfo.TitleBar = "Pick Wave folder";
									response = GUIFILE_NO_HEADING|GUIFILE_DIR;
								}
							}

							else
							{
								GuiApp->WinInfo.TitleBar = "Pick Cmp file";
								if (!operation)
								{
									GuiApp->WinInfo.TitleBar = "Pick Cmp folder";
									response = GUIFILE_NO_HEADING|GUIFILE_DIR;
								}
							}

							GuiFileDlg(GuiApp, MainWin, ctl == &CmpConvertCtl.Ctl ? &CmpExtension[1] : &WavExtension[1], response);
							while ((response = GuiAppGetMsg(GuiApp)) >= 0) ;

							// Convert WAVE to BackupBand format
							if (response == GUIERR_DONE)
							{
								if (ctl == &WaveConvertCtl.Ctl)
								{
									if (!operation)
									{
										if (DirConvert(&FileBuffer[0])) filename_error();
									}
									else
									{
										if (WaveConvert(&FileBuffer[0])) filename_error();
									}
								}
								else if (!operation)
								{
									WaveDeCmpDir();
								}
								else
									compressLoad();
							}
						}
					}
				}

done:			dlclose(handle);
			}
		}

		GuiDone(GuiApp);
	}

	return 0;
}
