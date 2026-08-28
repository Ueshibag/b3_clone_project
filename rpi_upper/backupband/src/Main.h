//#define DEBUG_GUILOCK	1
//#define JG_NOTE_DEBUG 1

// X Windows and cairo for GUI
#ifndef BB_NO_GUI
#define GUICTLDATATYPE const void
#include "BUTT.h"
#else
typedef void * GUIAPPHANDLE;
#define GUIBTN_CANCEL   0
#define GUIBTN_NO       1
#define GUIBTN_YES      2
#define GUIBTN_OK       3
#define GUIBTN_ABORT    10
#define GUIBTN_IGNORE   11
#define GUIBTN_RETRY    12
#define GUIBTN_SKIP     13
#endif

// ALSA for midi/audio
#include <alsa/asoundlib.h>

#include <dlfcn.h>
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
#include <pthread.h>
#include <sched.h>

#include "Options.h"
#include "Utility.h"
#include "PickDevice.h"

#pragma pack(1)
typedef int (CHECKREQS_FUNC)(void);
typedef void (GUIMSGFUNC)(void);
typedef void (*VOIDRETFUNC)(void);
#ifndef BB_NO_GUI
typedef uint32_t (GUICTLFUNCPTR)(register GUICTL *);
typedef void (GUICTLVOIDFUNCPTR)(register GUICTL *);

#define SETFUNC_ONLY_PTR	GUICFLAG_APPUSE_1
#define DRAW_ON_UPDATE		GUICFLAG_APPUSE_3

typedef struct _GUICTLFUNCS
{
	GUICTLFUNCPTR	*	UpdateFunc;
	GUICTLFUNCPTR	*	SetFunc;
} GUICTLFUNCS;

#else
#define GUIERR_QUIT	-1
#define GUIERR_ERROR	-2
#endif

#pragma pack()

// ======================== Functions ==========================
#ifndef BB_NO_GUI
void			fixup_setup_ctls(register GUICTL *);
void			clearMainWindow(void);
void			move_window(void);
void			set_color_black(void);
void			set_color_red(void);
void			setMainTitle(register uint32_t);
void			set_large_text(void);
void			set_small_text(void);
void			signal_stop(register void *, register uint32_t);
GUICTL_LIST *	doPickItemDlg(void);
uint32_t		lightPianoKey(register uint32_t);
void			handle_ctl_click(void);
void			setMainSignal(register unsigned char, register unsigned char);
void			do_msgbox_loop(void);
#else
void			signal_stop(void);
#endif // NO_GUI
int32_t		do_msg_loop(void);
const char * getVariationName(register unsigned char);
void		 	display_syserr(register int);
void			show_msgbox(register const char *);
void			yesno_msg(void);

// ===================== Global variables ======================
#ifndef BB_NO_GUI
extern GUIAPPHANDLE	GuiApp;
extern GUIWINHANDLE	MainWin;
extern GUIBOX			MainWinArea;
extern const char		TransStr[];
extern unsigned char	WindowFlags;
extern const char		BassStr[];
extern const char		ReverbStr[];
extern const char		GuitarStr[];
extern const char		DrumsStr[];
extern const char		VolStr[];
extern const char		AutoStartStr[];
extern GUICTL_LIST	ListGuiCtls;
extern char *			GuiBuffer;
extern GUIMSGFUNC *	GuiMsgFunc;
#endif
extern const char		WindowTitle[];
extern unsigned char	NumOfTaps;
extern unsigned char	SaveConfigFlag;
extern unsigned short WhatToLoadFlagCopy;
extern char				GuiLoop;

#define CTLID_DRUMVOL		0
#define CTLID_BASSVOL		(CTLID_DRUMVOL+1)
#define CTLID_GTRVOL			(CTLID_BASSVOL+1)
#define CTLID_PADVOL			(CTLID_GTRVOL+1)
#define CTLID_PATCHVOL		(CTLID_PADVOL+1)
#define CTLID_DRUMLIST		5
#define CTLID_BASSLIST		(CTLID_DRUMLIST+1)
#define CTLID_GTRLIST		(CTLID_BASSLIST+1)
#define CTLID_PADLIST		(CTLID_GTRLIST+1)
#define CTLID_PATCHLIST		(CTLID_PADLIST+1)
#define CTLID_DRUMMUTE		10
#define CTLID_BASSMUTE		(CTLID_DRUMMUTE+1)
#define CTLID_GTRMUTE		(CTLID_BASSMUTE+1)
#define CTLID_ACCOMPMUTE	(CTLID_GTRMUTE+1)
#define CTLID_MASTERVOL		(CTLID_ACCOMPMUTE+1)
#define CTLID_TEMPO				15
#define CTLID_TAPTEMPO			16
#define CTLID_VARIATION			17
#define CTLID_VOLBOOST			18
#define CTLID_PLAY				19
#define CTLID_STYLES				20
#define CTLID_CHORDS				21
#define CTLID_TRANSPOSE			22
#define CTLID_AUTOSTART			23
#define CTLID_CYCLEVARIATION	24
#define CTLID_BACKINGPAD		25
#define CTLID_REVERBMUTE		26
#define CTLID_REVERBVOL			27
#ifndef NO_REVERB_SUPPORT
#define CTLID_SONGSHEET			28
#define CTLID_SONGSHEETLIST	29
#else
#define CTLID_SONGSHEET			26
#define CTLID_SONGSHEETLIST	27
#endif

#define CTLMASK_NONE				0

// The bitmasks for ShownCtlsMask
#define CTLMASK_DRUMVOL			(1 << CTLID_DRUMVOL)
#define CTLMASK_BASSVOL			(1 << CTLID_BASSVOL)
#define CTLMASK_GTRVOL			(1 << CTLID_GTRVOL)
#define CTLMASK_PADVOL			(1 << CTLID_PADVOL)
#define CTLMASK_PATCHVOL		(1 << CTLID_PATCHVOL)
#define CTLMASK_DRUMLIST		(1 << CTLID_DRUMLIST)
#define CTLMASK_BASSLIST		(1 << CTLID_BASSLIST)
#define CTLMASK_GTRLIST			(1 << CTLID_GTRLIST)
#define CTLMASK_PADLIST			(1 << CTLID_PADLIST)
#define CTLMASK_PATCHLIST		(1 << CTLID_PATCHLIST)
#define CTLMASK_DRUMMUTE		(1 << CTLID_DRUMMUTE)
#define CTLMASK_BASSMUTE		(1 << CTLID_BASSMUTE)
#define CTLMASK_GTRMUTE			(1 << CTLID_GTRMUTE)
#define CTLMASK_ACCOMPMUTE		(1 << CTLID_ACCOMPMUTE)
#define CTLMASK_MASTERVOL		(1 << CTLID_MASTERVOL)
#define CTLMASK_CHORDS			(1 << CTLID_CHORDS)
#define CTLMASK_TEMPO			(1 << CTLID_TEMPO)
#define CTLMASK_TAPTEMPO		(1 << CTLID_TAPTEMPO)
#define CTLMASK_VARIATION		(1 << CTLID_VARIATION)
#define CTLMASK_VOLBOOST		(1 << CTLID_VOLBOOST)
#define CTLMASK_PLAY				(1 << CTLID_PLAY)
#define CTLMASK_STYLES			(1 << CTLID_STYLES)
#define CTLMASK_TRANSPOSE		(1 << CTLID_TRANSPOSE)
#define CTLMASK_REVERBMUTE		(1 << CTLID_REVERBMUTE)
#define CTLMASK_SONGSHEET		(1 << CTLID_SONGSHEET)
#define CTLMASK_AUTOSTART		(1 << CTLID_AUTOSTART)
#define CTLMASK_REVERBVOL		(1 << CTLID_REVERBVOL)
#define CTLMASK_CYCLEVARIATION	(1 << CTLID_CYCLEVARIATION)
#define CTLMASK_SONGSHEETLIST		(1 << CTLID_SONGSHEETLIST)
#define CTLMASK_BACKINGPAD			(1 << CTLID_BACKINGPAD)
#define CTLMASK_SETCONFIGSAVE		(1 << 31)

#define CTLMASK_CMDNOTEBROWSE 	(1 << 0)
#define CTLMASK_XRUN					(1 << 1)
#define CTLMASK_BEATSTOP			(1 << 2)
#define CTLMASK_MIDIVIEWMSG		(1 << 3)
#define CTLMASK_MIDIVIEWCLOCK		(1 << 4)
#define CTLMASK_SONGEVTGRID		(1 << 5)

#define CTLSTR_TEMPO			0x654A4C60
#define CTLSTR_PATCHLIST	0x487EE589
#define CTLSTR_BACKINGPAD	0xDF23BC62
#define CTLSTR_PADLIST		0x0AEFADDA
#define CTLSTR_VARIATION	0x83BF1C5C
#define CTLSTR_VOLBOOST		0x656FF4B8
#define CTLSTR_PATCHVOL		0x9069381B
#define CTLSTR_PLAY			0xABDC5960
#define CTLSTR_STYLES		0xA006361D
#define CTLSTR_CHORDS		0x6147F3CC
#define CTLSTR_TRANSPOSE	0x81D5FE06
#define CTLSTR_REVERBMUTE	0xD6AA9F83
#define CTLSTR_DRUMMUTE		0x09A42922
#define CTLSTR_BASSMUTE		0xC2C4C4E2
#define CTLSTR_GTRMUTE		0xCF3E9F40
#define CTLSTR_ACCOMPMUTE	0x2B8489C7
#define CTLSTR_MASTERVOL	0xE3B8F935
#define CTLSTR_SONGSHEET		0xDC21EF6B
#define CTLSTR_SONGSHEETLIST	0x369A2D04
#define CTLSTR_PANIC			0xA05AAF91
#define CTLSTR_CLOCK			0x121DBC01
#define CTLSTR_AUTOSTART		0xDA517681
#define CTLSTR_REVERBVOL		0x87CA32C2
#define CTLSTR_XRUN			0xDD87D1A8
#define CTLSTR_GTR_PATCH		0x819FBCE4
#define CTLSTR_CYCLEVARIATION	0x496EE2D2
#define CTLSTR_TAPTEMPO			0x054534A9
#define CTLSTR_RITARD			0x28FEEFF7
#define CTLSTR_ACCELERANDO	0xE0B03993
#define CTLSTR_DRUMVOL		0x4B00C5B7
#define CTLSTR_BASSVOL		0x3A9256C6
#define CTLSTR_PADVOL		0x6C40D9D7
#define CTLSTR_GTRVOL		0x4798FF03
#define CTLSTR_BASSLIST		0x77D9AA4A
#define CTLSTR_DRUMLIST		0x25ED5CBD
#define CTLSTR_GTRLIST		0x93087E4C
#define CTLSTR_BASSLIST		0x77D9AA4A
#define CTLSTR_DRUMBTN		0xDEFBEA52
#define CTLSTR_GTRBTN		0x3C8FE863
#define CTLSTR_BASSBTN		0x88E881E4
#define CTLSTR_PADBTN		0x899CAF72
#define CTLSTR_PATCHBTN		0xC335C493

#define APPFLAG_BASS_ON			0x01
#define APPFLAG_BASS_LEGATO	0x02
#define APPFLAG_FULLKEY			0x04
#define APPFLAG_1FINGER			0x08
#define APPFLAG_2KEY				0x10
#define APPFLAG_WINDCTL			0x20
#define APPFLAG_GTRCHORD		0x40
#define APPFLAG_DRUMPAD			0x80
extern unsigned char				AppFlags;

#define APPFLAG2_CLOCKMASK				0x03
#define APPFLAG2_CLOCK_NORMAL	 0
#define APPFLAG2_CLOCK_FAST	 1
#define APPFLAG2_CLOCK_FASTEST 2
#define APPFLAG2_CLOCK_MIDI	 3
#define APPFLAG2_TIMED_ERR				0x04
#define APPFLAG2_QWERTYKEYS			0x08
#define APPFLAG2_POLARITY				0x10
#define APPFLAG2_STEREO_IN				0x20
#define APPFLAG2_PATCHCHG_STOPPED	0x40
#define APPFLAG2_PATCHCHG_MANUAL		0x80
extern unsigned char				AppFlags2;

#define APPFLAG3_NODRUMS		0x01
#define APPFLAG3_NOBASS			0x02
#define APPFLAG3_NOGTR			0x04
#define APPFLAG3_NOPAD			0x08
#define APPFLAG3_NOVARCYCLE	0x10
#define AUTOSTART_SHIFT 6
#define APPFLAG3_NOAUTOSTART	0x20
#define TEMPFLAG_AUTOSTART		0x20
#define APPFLAG3_AUTOSTARTARM	0x40
#define APPFLAG3_NOREVERB		0x80
extern unsigned char				AppFlags3;
extern unsigned char				TempFlags;
#define ACCOMP_ON					0x40
#define ACCOMP_TOGGLE			0x80

#define APPFLAG4_NOCHORDHOLD		0x01
#define APPFLAG4_UPPER_PAD			0x02
#define APPFLAG4_CMD_NOSTATUSBAR	0x04
#define APPFLAG4_CMD_ALWAYS_ON	0x08
extern unsigned char				AppFlags4;

#ifndef BB_NO_GUI
int32_t			play_button_label(void *, GUIAPPHANDLE);
int32_t			doNumeric(const char *, char, unsigned char);
char *			bannerCopyTo(register const char *, register char *);
void				bannerShow(register unsigned char);
void				showMainScreen(void);
void				adjustTranspose(register GUICTL *);
void				setVariationBlink(register unsigned char, register unsigned char);
uint32_t			setShownCtls(register uint32_t);
void 				calcMinBox(register unsigned char);
void				copyLoadProgressMsg(register const char *);
int32_t			draw_songsheets(void *, GUIAPPHANDLE);
const GUICTLFUNCS *	getVolCtlDataPtr(register unsigned char);
unsigned char	isMainScreen(void);
void				setupScreenIsOn(void);
void				clearMainWindowNoSize(void);
void				present_patches(register unsigned char);
void				present_styles(void);
GUI_PANEL_ITEM * get_panel_item(register GUI_PANEL_ITEM *, register unsigned char);
uint32_t			get_tempo_mask(void);
void				redraw_panel_ctls(register uint32_t);
uint32_t			requestGuiUpdate(register uint32_t, register unsigned char);
GUICTLFUNCS *	isExtendedCtl(register GUICTL *);
void				handleThreadMsg(void);
void				set_default_lower_preset(register unsigned char);
uint32_t			ctl_update_full_ctl(register GUICTL *);
void				update_ctl_value(register GUICTL *);
unsigned char * doTempoNumpad(register char, unsigned char *);
void				set_play_btn(register GUICTL *);
void				set_update_mask(register uint32_t);
void				init_setup_panel(register uint32_t);
void				testAppFlags(register GUICTL_CHECK *, register unsigned char);
void				setAppFlags(register unsigned char, register unsigned char);
#endif
unsigned char	setAudioDevErrNum(register void *, register unsigned char);
void				update_xrun(void);
void				clearFilename(void);
void				returnToLoadScreen(void);
void 				initLoadScreen(void);
unsigned char	setCountOff(register char);
unsigned char	getNumOfStyles(void);

#ifndef BB_NO_GUI
#define SIGNALMAIN_NOTEMAP_ERR 	0x00000001
#define SIGNALMAIN_UNDERRUN_ERR	0x00000002
#define SIGNALMAIN_AUDIO_ERR		0x00000004
#define SIGNALMAIN_LOAD				0x00000100
#define SIGNALMAIN_MIDIIN			0x00000200
#define SIGNALMAIN_NOTEASSIGN		0x00000400
#define SIGNALMAIN_CMDSWITCHERR 	0x00000800
#define SIGNALMAIN_NOTE_ERR		0x00001000
#define SIGNALMAIN_LOADMSG 		0x00002000
#define SIGNALMAIN_LOADERR 		0x00004000
#define SIGNALMAIN_REDRAW	 		0x00008000
#define SIGNALMAIN_SIG				0x00010000
#define REPORT_IS_ENABLED(a)		((a)<<4)
unsigned char reportPersistantError(register unsigned char, register unsigned char);
void query_error(register const char *, register uint32_t);
void errorEnable(register unsigned char, register unsigned char);
extern unsigned char	ErrorNoteNum;

#define GUIBTN_EDIT			GUIBTN_APP1
#define GUIBTN_EDIT_SHOW	GUIBTN_SHOW(GUIBTN_APP1)
#define GUIBTN_EDIT_DEFAULT	GUIBTN_DEFAULT(GUIBTN_APP1)
#define GUIBTN_EXITSETUP	(GUIBTN_APP1+1)
#define GUIBTN_EXITSETUP_SHOW	GUIBTN_SHOW(GUIBTN_APP1+1)
#define GUIBTN_EXITSETUP_DEFAULT	GUIBTN_DEFAULT(GUIBTN_APP1+1)
#endif

#define GUITHREADID		0x80	// GUI,BEAT,and MIDI need to be
#define BEATTHREADID		0x40	// high bits because of bit-packed
#define MIDITHREADID		0x20	// arg passed to some functions
#define BEATTHREADID2	0x10
#define CLOCKTHREADID	0x08
#define LOADTHREADID		0x04
#define AUDIOTHREADID	0x02
