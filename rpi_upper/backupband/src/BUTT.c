/* A simple "toolkit" (push/check/radio/spin buttons, panelbar, text entry widget,
 * etc) which uses cairo for drawing, and XWindows API for input. It is designed
 * to work as a GUI for an LV2 plugin, and also on small touchscreens.
 */

// Barebones UI ToolKit (BUTT.c)
// Copyright 2013 Jeff Glatt

// BUTT.c is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// BUTT.c is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with BUTT. If not, see <http://www.gnu.org/licenses/>.

//#define DEBUG_GETMSG_RET
//#define DEBUG_XLOOP
//#define DEBUG_SIGNAL
//#define DEBUG_CTL
//#define DEBUG_CTL_DRAW
//#define DEBUG_CTL_RESIZE
//#define DEBUG_WINDOW_DRAW
//#define DEBUG_TIMER
//#define DEBUG_GRAB
//#define DEBUG_CTLSCALE
//#define DEBUG_PRESETDLG
#if defined(DEBUG_XLOOP) || defined(DEBUG_WINDOW_DRAW) || defined(DEBUG_CTL_DRAW) || defined(DEBUG_GETMSG_RET) || defined(DEBUG_CTL) || defined(DEBUG_SIGNAL) || defined(DEBUG_TIMER) || defined(DEBUG_GRAB) || defined(DEBUG_CTL_RESIZE) || defined(DEBUG_CTL_SCALE) || defined(DEBUG_PRESETDLG)
#define DEBUG_ALL
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <math.h>
#include <time.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/param.h>
#include <dlfcn.h>
#include <sys/eventfd.h>
#include <sys/epoll.h>

#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>

#include <cairo/cairo-xlib.h>

#define I_AM_A_BUTT
typedef struct GUIAPP2 * GUIAPPHANDLE;
typedef struct GUIWIN * GUIWINHANDLE;
#include "BUTT.h"
#define GUICFLAG_NEWLABEL	GUICFLAG_RESERVED

#ifndef O_NOATIME
#define O_NOATIME        01000000
#endif

#define GUI_TITLEBAR_SPACE 4

#pragma pack(1)

typedef struct {
	uint16_t				ParentCurrRight, ParentCurrBottom;
	union {
	GUICTL_GROUPBOX *	GroupCtl;
	GUIPOINT				MainLevel;
	};
} GROUPLEVEL;

struct GUIBANNER  {
	const char *   Text;
	unsigned char  Color;
	unsigned char  Options;
};

struct NUMPADDLG {
	GUINUMPAD		NumpadResult;
	GUICTL_NUMPAD	NumpadCtl;
};

struct KEYPADDLG {
	char *			ResultStr;
	GUICTL_PUSH		NumRow;
	GUICTL_PUSH		Row1;
	GUICTL_PUSH		Row2;
	GUICTL_PUSH		Row3;
	GUICTL_PUSH		SpecialRow;
};

struct HELPDLG {
	GUICTL_DOC		DocCtl;
};

#define FILEDLG_SIZEOF_FILENAME 64

struct FILEDLG {
	char *			PathBuffer;
	char				FileBuffer[FILEDLG_SIZEOF_FILENAME];
	GUILIST_LINK *	CurrentList;
	GUICTL_PUSH		NavigateBtns;
	GUICTL_ARROWS	Filter;
	GUICTL_AREA		PathDesc;
	GUICTL_EDIT		Filename;
	GUICTL_LIST		FileList;
	unsigned char  FileFlags;
	unsigned char  DirCount;
};

typedef struct {
	uint32_t					TimeoutAmt, LowPresets;
	// Leave these in this order --------
	uint32_t					Flags;
	uint32_t					WinOptions;
	union {
	GUIWINHANDLE			Former;
	GUICTL *					WinCtls;
	};
	GUICTL *					CurrentCtl;
	GUI_PANEL_ITEM *		Panel;
	struct GUIBANNER		Banner;
	unsigned char			CurrentSubCtl;
	// ----------------------------------
	unsigned char			UpperNumOfLabels;
} PRESETDLG_SAVEBUF;

// GUIWIN->InternalFlags
#define GUIWFLAG_PANEL_FORMAT		0x00000400
#define GUIWFLAG_BANNER_ERASE		0x00000800
#define GUIWFLAG_NUMPAD_DLG		0x00001000
#define GUIWFLAG_FILE_DLG			0x00002000
#define GUIWFLAG_HELP_DLG			0x00004000
#define GUIWFLAG_MSG_DLG			0x00008000
#define GUIWFLAG_DRAW_CLIP			0x00010000
#define GUIWFLAG_RECYCLED			0x00020000
#define GUIWFLAG_DRAW_IN_PROGRESS 0x00040000
#define GUIWFLAG_SMALLTEXT			0x00080000
#define GUIWFLAG_IS_VISIBLE		0x00100000
#define GUIWFLAG_AUTO_CLOSE		0x00200000
#define GUIWFLAG_NOTITLEBAR		0x00400000
#define GUIWFLAG_MODAL				0x00800000
#define GUIWFLAG_EDIT_DONE			0x01000000
#define GUIWFLAG_MSGBOX_BTN		0x02000000
#define GUIWFLAG_HAS_CENTERED		0x04000000
#define GUIWFLAG_HAS_SIZEABLE		0x08000000
//#define GUIWFLAG_SET_SIZE		GUI_WIN_SIZE
//#define GUIWFLAG_SHOW				GUI_WIN_SHOW

struct GUIWIN {
	// ------- Keep the PRESETDLG_SAVEBUF fields first
	uint32_t					InternalFlags;
	uint32_t					Options;
	GUICTL *					Ctls;
	GUICTL *					CurrentCtl;
	GUI_PANEL_ITEM *		Panel;
	struct GUIBANNER		Banner;
	unsigned char			CurrentSubCtl;
	// -------------------------------------------
	unsigned char			PanelSelect;
	uint16_t					PanelReserve;
	GUIBOX         		BannerArea;
	GUIBOX					WinPos;
	void *					AppData;
	cairo_t *				CairoGraphics;
	cairo_surface_t *		CairoWindow;
	struct GUIWIN *		Next;
	Window					BaseWindow;
	GUISCREENINFO			Minimum;
	GUICTL_PUSH				UpperBtnsCtl;
	GUICTL_PUSH				LowerBtnsCtl;
	union {
	uint16_t					SiphonKey;
	uint16_t					ResolveCnt;		// GuiCtlScale only
	};
	unsigned char			Color;
	union {
	struct HELPDLG			HelpDlg;
	struct NUMPADDLG		NumpadDlg;
	struct FILEDLG			FileDlg;
	};
	PRESETDLG_SAVEBUF		SaveBuf;
	unsigned short			DrawFlags;
};

typedef struct {
	uint16_t       Height, CharWidth, HeightOffset, SmallHeightOffset, SmallHeight;
	unsigned char  QuarterWidth, Spacing;
} GUIFONTS;

struct MOUSEDATA {
	uint16_t       X, Y;
	uint16_t       AbsX, AbsY;
};

struct KEYDATA {
	uint16_t       Key;
	uint16_t       RawKey;
	unsigned char  Keycap;
};

struct POSTPONE {
	struct GUIWIN * 	Window;
	GUICTL *    		Ctl;
	uint32_t   			Action;
	unsigned char		SubCtl;
	unsigned char		Qualifiers;
	union {
	uint16_t				TempColumns;	// resize_ctls
	uint32_t   			RunningCount;	// GuiCtlScale
	struct MOUSEDATA	Mouse;			// GuiTextDrawMsg, but not for banner
	struct KEYDATA		Key;
	};
};

struct GUIGRAB {
	struct GUIWIN *	Win;
	GUICTL *				Ctl;
	uint32_t				Timeout;
	unsigned char		SubCtl;
	unsigned char		MouseBtn;
};

#define GROUPSTACKSIZE  9
#define GROUPFLAG_ABS			0x01
#define GROUPFLAG_INC_UPPER	0x02
#define GROUPFLAG_Y_EXPAND		0x10	// GUICFLAG_Y_EXPAND >> 24
#define GROUPFLAG_X_EXPAND		0x20	// GUICFLAG_X_EXPAND >> 24

struct GUIAPP2 {
	union {
	struct GUIAPP		 Shared;
	struct epoll_event PollEvent;
	};
	PRESETDLG_SAVEBUF	SaveBuf;
	struct GUIWIN		MainWin;
	unsigned char		GroupStackIndex;
	struct GUIWIN *	BlockingWin;
	// X Windows structs
	Display *			XDisplay;
	Atom					WmDeleteWindowAtom;
	Atom					WmProtocolsAtom;
	Atom					NoTitleAtom;
	unsigned short		Arrows[4];
	unsigned short		SuperKeycode;
	// ------------------
	GROUPLEVEL			GroupStack[GROUPSTACKSIZE];
	uint32_t				ThreadSignal;
	union {
	unsigned char		MsgBoxTime;
	unsigned char		CtlIdNum;
	};
	uint32_t				DblClickTime;
	uint32_t				TimeoutAmt;
	int					EventHandle, EventQueue;
	struct GUIGRAB		Grab;
	struct POSTPONE	Postpone;
	GUIFONTS				GuiFont;
	unsigned char		GroupParseFlags;
	unsigned char		AppOptions;
	unsigned char		InternalAppFlags;
	unsigned char		DClickFlag;
	unsigned char		KeyFlags;
	unsigned char		Lock;
	unsigned char		UsedSignals;
	unsigned char  	SmallFontSize;
};

#pragma pack()

#define MWM_HINTS_DECORATIONS   (1L << 1)
#define PROP_MWM_HINTS_ELEMENTS 5
typedef struct
{
	uint32_t    flags;
	uint32_t    functions;
	uint32_t    decorations;
	int32_t     input_mode;
	uint32_t    status;
} MWMHints;

typedef struct {
	XSizeHints	size_Hints;
	XWMHints		wm_Hints;
} XWIN_SETUP;

// GUIAPP->InternalAppFlags. App can't directly change these
#define GUIAPP_MODAL						0x01
#define GUIAPP_WINKEY					0x02
#define GUIAPP_RESTRICT_CALLS			0x04
#define GUIAPP_POSTPONED_EDIT			0x10
#define GUIAPP_GRAB_IN_PROGRESS		0x20
#define GUIAPP_BYPASS_RESTRICT		0x40
#define GUIAPP_IN_EVENT_LOOP			0x80

// GUIAPP->AppOptions
#define GUIAPP_OPT_POLL				0x01
#define GUIAPP_OPT_PLUGIN			0x02
#define GUIAPP_OPT_ERROR_BELL		0x04
#define GUIAPP_OPT_ONESHOTTIMER	0x08
#define GUIAPP_OPT_PENDING_DRAW	0x10
#define GUIAPP_OPT_TIMEOUT_MSGBOX 0x20
#define GUIAPP_OPT_PATH				0x40

#define GUICMD_USES_BUFFER			(GUICMD_GET_LABEL|GUICMD_GET_STR_WIDTH|GUICMD_GET_STR)
#define GUICMD_USES_STRCOUNT		(GUICMD_GET_COLOR|GUICMD_GET_OPTIONS|GUICMD_GET_STR)
#define GUICMD_USES_LABELCOUNT	GUICMD_GET_LABEL

//============== CONST DATA ===============

#pragma pack(1)
typedef struct {
	float    Red,Green,Blue;
} COLORVALUE;
#pragma pack()

// Must match the order of GUICOLOR_ symbols in BUTT.h
static const COLORVALUE ColorVal[] = {
	{.95f,.95f,.95f}, // BACKGROUND
	{0.f,0.f,0.f},    // BLACK
	{.6f,.6f,.6f},    // GRAY
	{.9f,0.f,0.f},    // RED
	{.7f,.5f,0.f},    // ORANGE
	{0.f,.9f,0.f},    // GREEN
	{.55f,.6f,.8f},   // LIGHTBLUE
	{1.f,.5f,.5f},    // PINK
	{.55f,.55f,.35f}, // GOLD
	{0.f,.5f,0.f},    // DARKGREEN
	{.25f,.25f,.8f},  // PURPLE
	{.75f,.5f,.65f},  // VIOLET
	{0.f,0.f,.9f},    // BLUE
	{.3f,.3f,.3f},    // DARKGRAY
	{.8f,.8f,.4f},    // LIGHTGOLD
	{.5f,.7f,.9f}};   // PANEL

static const uint16_t   ScreenSizes[] = {1080,1024,864,768,600,480,0};

static const unsigned char KeyActions[] = {GUIMSG_ACTION_HOME, GUIMSG_ACTION_LEFT, GUIMSG_ACTION_UP, GUIMSG_ACTION_RIGHT, GUIMSG_ACTION_DOWN,
	 GUIMSG_ACTION_PAGE_UP, GUIMSG_ACTION_PAGE_DOWN, GUIMSG_ACTION_END};
static const unsigned char KeyMatch[] = {8, 9, 0x0d,  0x1b, 0x63, 0x8D, 0};

static const char NoBackStr[] = "Home\0Desktop\0Root\0 \0Go to";
static const char BackStr[] = "Home\0Desktop\0Root\0Back\0Go to";

static const char WmDeleteAtomName[] = "WM_DELETE_WINDOW";
static const char WmProtocolsName[] = "WM_PROTOCOLS";
static const char WmNoTitleBarName[] = "_MOTIF_WM_HINTS";

static const unsigned char BtnNums[] = {0,7,8,9,4,5,6,1,2,3,10,11,12};
#define GUI_NULPTR &BtnNums[0]
static const char TestStr[] = "X X";
static const char FontName[] = "Serif";

static const char PresetStrs[] = {GUICOLOR_GRAY, 'C','a','n','c','e','l', 0,
'N','o', 0,
GUICOLOR_LIGHTGOLD, 'Y','e','s', 0,
GUICOLOR_LIGHTGOLD, 'O','k', 0,
GUICOLOR_LIGHTGOLD, 'S','a','v','e', 0,
GUICOLOR_LIGHTGOLD, 'L','o','a','d', 0,
'H','e','l','p', 0,
GUICOLOR_LIGHTGOLD, 'N','e','w', 0,
'D','e','l','e','t','e', 0,
'C','o','p','y', 0,
'A','b','o','r','t', 0,
'I','g','n','o','r','e', 0,
GUICOLOR_LIGHTGOLD, 'R','e','t','r','y', 0,
'S','k','i','p', 0,
'B','a','c','k', 0,
'N','e','x','t', 0,
'N','e','w','\n','F','o','l','d','e','r', 0,
0};

static const unsigned char DefColors[] = {(GUICOLOR_BLUE<<4)|GUICOLOR_GRAY,
(GUICOLOR_BLACK<<4)|GUICOLOR_BLUE,
(GUICOLOR_BLACK<<4)|GUICOLOR_BLUE,
(GUICOLOR_BLUE<<4)|GUICOLOR_LIGHTGOLD,
(GUICOLOR_BLACK<<4)|GUICOLOR_PURPLE,
(GUICOLOR_BLACK<<4)|GUICOLOR_BACKGROUND,
(GUICOLOR_BLACK<<4)|GUICOLOR_BACKGROUND,
(GUICOLOR_BLACK<<4)|GUICOLOR_BACKGROUND,
(GUICOLOR_DARKGREEN<<4)|GUICOLOR_DARKGRAY};

static const char Extension[] = ".txt";
static const char UserShare[] = {'/','u','s','r','/','s','h','a','r','e','/'};
static const char CancelStr[] = "Cancel";
static const char AllFilesStr[] = "All files";
// ========================================

static void setColor(register GUIWINHANDLE, register unsigned char);
static uint32_t filter_flags(register GUIWINHANDLE, register uint32_t);
static uint16_t cancel_btn_size(register GUIAPPHANDLE);
static void list_get_cnt(GUIAPPHANDLE, register GUIAREA *);
static void winDraw(register GUIAPPHANDLE, register GUIWINHANDLE);
static uint16_t getMaxItems(GUIAPPHANDLE, register GUILIST *, register GUIPOINT *);
static void ctlSetSelect(GUIAPPHANDLE);
static unsigned char index_to_presetId(register GUICTL *, register unsigned char);
static char checkGrab(register GUIAPPHANDLE, register uint32_t);
#if defined(DEBUG_GRAB)
static void resetGrab(register GUIAPPHANDLE, const char *);
#define RESETGRAB(a,b) resetGrab(a, b)
#else
static void resetGrab(register GUIAPPHANDLE);
#define RESETGRAB(a, b) resetGrab(a)
#endif
static GUICTL * handleEditFocusLoss(GUIAPPHANDLE, GUIWINHANDLE);
static void clearCtlFlags(register GUICTL *, register uint32_t);
static uint16_t get_one_ctl_width(GUIAPPHANDLE, register GUICTL *);
#if defined(DEBUG_WINDOW_DRAW)
static void submit_update(register GUIAPPHANDLE, register GUIWINHANDLE, uint32_t, const char *);
static void guiCtlUpdate(GUIAPPHANDLE, register GUIWINHANDLE, register GUICTL *, uint32_t, const char *);
#define SUBMIT_UPDATE(a,b,c,d) submit_update(a,b,c,d)
#define GUICTLUPDATE(a,b,c,d,e) guiCtlUpdate(a,b,c,d,e)
#else
static void submit_update(register GUIAPPHANDLE, register GUIWINHANDLE, uint32_t);
static void guiCtlUpdate(GUIAPPHANDLE, register GUIWINHANDLE, register GUICTL *, uint32_t);
#define SUBMIT_UPDATE(a,b,c,d) submit_update(a,b,c)
#define GUICTLUPDATE(a,b,c,d,e) guiCtlUpdate(a,b,c,d)
#endif
static int32_t handle_misc(register GUIAPPHANDLE);
static uint32_t markCtlsInsideArea(register GUIAPPHANDLE, register GUIBOX *);
static char * ctl_error(register GUIAPPHANDLE, register GUICTL *);
static GUIWINHANDLE getGuiWin(register GUIAPPHANDLE, register GUIWINHANDLE);
static void init_preset_btns(GUIAPPHANDLE, register GUICTL_PUSH *);
static void virtkey_to_keymap(register GUIAPPHANDLE, register unsigned char);
static void listCtlDraw(GUIAPPHANDLE);
static uint16_t getMetric(register GUIAPPHANDLE app, register uint32_t);
static void init_guiwin(register GUIAPPHANDLE, register GUIWINHANDLE);
static void clear_current_ctl(register GUIWINHANDLE);
static unsigned char guiCtlIsPreset(register GUIWINHANDLE, register GUICTL *);
static uint16_t get_numpad_grpsize(register GUIAPPHANDLE);
static void guiDrawText(GUIAPPHANDLE, register cairo_t *, register uint16_t, register uint16_t, register const char *);
static void remove_labelbox(register GUIAPPHANDLE, register GUIBOX *);
static uint16_t guiCtlGetFullHeight(GUIAPPHANDLE, GUIWINHANDLE, GUICTL *);
static uint16_t get_numpad_btnsize(register GUIAPPHANDLE, register GUIPOINT *);
static void draw_numpad(GUIAPPHANDLE, GUIBOX *);
static void sys_close_win(register void *, register GUIWINHANDLE);
static int32_t sendToCmdFunc(register GUIAPPHANDLE);
static void set_mouse_type(register GUIAPPHANDLE, register GUICTL *);
static GUICTL * push_groupbox(register GUIAPPHANDLE, register GUICTL_GROUPBOX *, register GUIBOX *);
static void add_group_offsets(register GUIAPPHANDLE, register GUIPOINT *);
static GUICTL * pop_groupbox(register GUIAPPHANDLE, register GUIBOX *, int16_t *);
static void add_margin(register GUIAPPHANDLE app, register GUIPOINT *);
static void init_groupstack(register GUIAPPHANDLE, register GUIBOX *);
static unsigned char listUserAction(GUIAPPHANDLE);
static void initCtlVals(GUIAPPHANDLE, register GUICTL *);
static uint16_t set_ctl_font(register GUIAPPHANDLE, register uint32_t);
static char change_focus(register GUIAPPHANDLE);
static int32_t insertEditboxKey(GUIAPPHANDLE);
static void trim_spaces(register char *);
static uint16_t draw_btn_text(GUIAPPHANDLE, register GUIBOX *, register uint32_t);
static void emptyMsgQueue(register GUIAPPHANDLE, register GUIWINHANDLE, register uint32_t);
static GUICTL * findReferenceCtl(register GUIAPPHANDLE, register GUICTL *);
static uint16_t group_label_width(register GUIAPPHANDLE, register cairo_t *);
#if 0
static void print_groups(register GUIAPPHANDLE, register GUICTL *);
#endif
static int32_t handle_numpad_msg(register GUIAPPHANDLE, register GUIWINHANDLE);
static int32_t handle_file_msg(register GUIAPPHANDLE, register GUIWINHANDLE);
static void free_dir(register GUIWINHANDLE);
static GUIWINHANDLE createDialog(GUIAPPHANDLE, register GUIWINHANDLE, uint32_t);
static void destroyDialog(register GUIAPPHANDLE, register GUIWINHANDLE);
static int32_t numpadOperation(GUIAPPHANDLE);
static GUIWINHANDLE check_valid_win(GUIAPPHANDLE, register GUIWINHANDLE);
static void get_screen_size(register GUIAPPHANDLE, register GUISCREENINFO *);
static void free_one_doc(register GUICTL *);
static void clear_pending(register GUIAPPHANDLE);
static uint32_t ctlArrowsInit(register GUICTL_ARROWS *, uint32_t);
static uint16_t xyToListnum(GUIAPPHANDLE, register GUICTL_LIST *, register uint16_t, register uint16_t);
#ifdef DEBUG_CTLSCALE
static void print_groups(register GUIAPPHANDLE, register GUICTL *);
#endif
static void set_edit_done(GUIAPPHANDLE, register GUICTL_EDIT *, register uint32_t);
#define GUIBANNER_DRAW		0x10000000
#define GUIBANNER_REFRESH	0x20000000
static int32_t close_win(register GUIAPPHANDLE, register GUIWINHANDLE);
static void blankBox(register GUIAPPHANDLE, register GUIWINHANDLE, register GUIBOX *);
static void get_min_size(register GUIAPPHANDLE, register GUISCREENINFO *);
static uint16_t alt_width_calc(register GUIAPPHANDLE, register GUICTL *);
static void get_win_rb(register GUIAPPHANDLE, register GUIPOINT *);
static char check_for_preset(register GUIAPPHANDLE, register unsigned char);






// =======================================
// Debug -- included only when DEBUG_xxx #defines uncommented above
// =======================================

#if defined(DEBUG_ALL)

static const char * caller_name(GUIWINHANDLE win)
{
	const char *	evtType;

	switch (win->InternalFlags & (GUIWFLAG_HELP_DLG|GUIWFLAG_FILE_DLG|GUIWFLAG_MSG_DLG|GUIWFLAG_NUMPAD_DLG))
	{
		case GUIWFLAG_FILE_DLG:
			evtType = "GuiFileDlg";
			break;
		case GUIWFLAG_HELP_DLG:
			evtType = "GuiHelpShow";
			break;
		case GUIWFLAG_MSG_DLG:
			evtType = "GuiMsgBox";
			break;
		case GUIWFLAG_NUMPAD_DLG:
			evtType = "GuiNumpadShow";
			break;
		default:
			evtType = "Application";
	}

	return evtType;
}
#endif

#if defined(DEBUG_WINDOW_DRAW) || defined(DEBUG_CTL_RESIZE) || defined(DEBUG_XLOOP)

static void window_name(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	GUIWINHANDLE   ptr;

	printf(caller_name(win));
	ptr = &app->MainWin;
	if (win == ptr) printf(" Main window");
	else
	{
		unsigned char  cnt;

		cnt = 1;
		while ((ptr = ptr->Next) && ptr != win) cnt++;
		if (ptr) printf(" window #%u", cnt);
		else printf(" unknown window");
	}
}

#if defined(DEBUG_WINDOW_DRAW)
static const char WinIFlagsStrs[] = "DRAW_UPPER\0DRAW_LOWER\0DRAW_CLOSE\0DRAW_PANEL\0DRAW_CTLS\0DRAW_BANNER\0DRAW_BACKGROUND\0\
DRAW_PANEL_CUSTOM\0DRAW_CUSTOM\0PANEL_FORMAT\0BANNER_ERASE\0NUMPAD_DLG\0FILE_DLG\0HELP_DLG\0MSG_DLG\0DRAW_CLIP\0HAS_SIZEABLE\0\
RECYCLED\0DRAW_IN_PROGRESS\0SMALLTEXT\0IS_VISIBLE\0AUTO_CLOSE\0NOTITLEBAR\0MODAL\0EDIT_DONE\0MSGBOX_BTN\0MINSIZE_SET\0";

static const char RedrawFlagNames[] = "upper presets\0lower presets\0close box\0panel\0app ctls\0banner\0background\0custom panel\0custom window\0PANEL_FORMAT\0BANNER_ERASE\0 \0 \0 \0 \0DRAW_CLIP\0HAS_SIZEABLE\0RECYCLED\0DRAW_IN_PROGRESS\0";
#endif

static void prt_flags(uint32_t flags, const char *strs)
{
	unsigned char i;

	i=0;
	if (flags)
	{
		while (*strs && flags)
		{
			if ((flags & 1) && *strs != ' ')
			{
				printf(++i == 1 ? "%s" : ", %s", strs);
			}
			flags >>= 1;
			strs += strlen(strs) + 1;
		}
	}
}

#endif

#if defined(DEBUG_PRESETDLG)

const char BtnNames[] = "CANCEL\0\
NO\0\
YES\0\
OK\0\
SAVE\0\
LOAD\0\
HELP\0\
NEW\0\
DEL\0\
COPY\0\
ABORT\0\
IGNORE\0\
RETRY\0\
SKIP\0\
BACK\0\
NEXT\0\
NEW_FOLDER\0";

static void debug_btn_name(unsigned char btn)
{
	register const char * names;

	if (btn < GUIBTN_APP1)
	{
		names = BtnNames;
		while (names[0] && btn--)
		{
			while (*names++);
		}

		printf(names);
	}
	else
		printf("app-defined btn %u", btn);
}

#endif

#if 0
static const char MsgFlags[] = "SHIFT\0LOCK\0CTRL\0ALT\0";
static const char AppOptsStrs[] = "POLL\0PLUGIN\0ERROR_BELL\0ONESHOTTIMER\0DO_RECYCLE\0";
static const char AppFlagsStrs[] = "MODAL\0WINKEY\0RESTRICT_CALLS\0WINDRAW_ALLOWED\0POSTPONED_EDIT\0GRAB_IN_PROGRESS\0\
BYPASS_RESTRICT\0IN_EVENT_LOOP\0";
#endif

#if defined(DEBUG_XLOOP) || defined(DEBUG_CTL)

static const char XMsgTypes[] = "KeyPress\0KeyRelease\0ButtonPress\0ButtonRelease\0MotionNotify\0EnterNotify\0LeaveNotify\0FocusIn\0FocusOut\0KeymapNotify\0\
Expose\0GraphicsExpose\0NoExpose\0VisibilityNotify\0CreateNotify\0DestroyNotify\0UnmapNotify\0MapNotify\0MapRequest\0ReparentNotify\0\
ConfigureNotify\0ConfigureRequest\0GravityNotify\0ResizeRequest\0CirculateNotify\0CirculateRequest\0\
CirculateRequest\0PropertyNotify\0SelectionClear\0SelectionRequest\0SelectionNotify\0ColormapNotify\0ClientMessage\0MappingNotify\0GenericEvent\0";

static const char * xmsg_str(register unsigned int evt_type)
{
	register const char *   str;

	str = "unknown";
	if (evt_type >= KeyPress && evt_type <= GenericEvent)
	{
		str = XMsgTypes;
		evt_type -= (KeyPress - 1);
		while (--evt_type)
		{
			while (*str++);
		}
	}

	return str;
}
#endif

#if defined(DEBUG_GETMSG_RET) || defined(DEBUG_XLOOP) || defined(DEBUG_TIMER) || defined(DEBUG_PRESETDLG) || defined(DEBUG_CTL)

static const char GuiMsgTypes[] = "MOUSE_ON\0\
MOUSE_OFF\0\
MOUSE_DBLCLICK\0\
PRESET\0\
VALUE_CHANGE\0\
BACKGROUND\0\
KEY_ON\0\
KEY_OFF\0\
PANEL\0\
WINDOW\0\
SERVICE\0\
GRAB\0\
FOCUS_ON\0\
SUBFOCUS_ON\0\
FOCUS_OFF\0";

static const char MouseMsgTypes[] = "CLICK\0\
POPUPMENU\0\
WHEEL_CLICK\0\
WHEEL_UP\0\
WHEEL_DOWN\0\
EXTRABUTTON\0";

static const char KeyMsgTypes[] = "OTHER\0\
LEFT\0\
RIGHT\0\
UP\0\
DOWN\0\
PAGE_UP\0\
PAGE_DOWN\0\
HOME\0\
END\0\
BACK\0\
TAB\0\
RETURN\0\
ESC\0\
INSERT\0\
DEL\0\
EDIT_DONE\0\
LIST_DONE\0";

static const char MenuMsgTypes[] = "PANEL_SELECT\0\
PANEL_CUSTOM\0\
PANEL_HOVER_ON\0\
PANEL_HOVER_OFF\0";

static const char MiscMsgStrs[] = "WINDOW_CLOSE\0\
WINDOW_DRAW\0\
SIGNAL\0\
SHOW_HELP\0\
HELP_DONE\0\
TIMER_TICK\0\
FOCUS_PANEL\0\
FOCUS_CTL\0";

static const unsigned char MiscMsgVals[] = {GUIMSG_ACTION_WINDOW_CLOSE,
GUIMSG_ACTION_WINDOW_DRAW,
GUIMSG_ACTION_SIGNAL,
GUIMSG_ACTION_SHOW_HELP,
GUIMSG_ACTION_HELP_DONE,
GUIMSG_ACTION_TIMER_TICK,
GUIMSG_ACTION_FOCUS_PANEL,
GUIMSG_ACTION_FOCUS_CTL};

static void debug_guimsg_cmd(GUIAPPHANDLE app)
{
	const char *         str;
	register uint32_t    msgType;
	register unsigned char i;
	char                 buf[6];

	printf("GUIAPP->Command == ");

	msgType = app->Shared.Command & ~GUIMSG_ACTION_MASK;
	str = &GuiMsgTypes[0];
	while (*str && msgType)
	{
		if (msgType & 0x80000000) printf("GUIMSG_TYPE_%s | ", str);
		msgType <<= 1;
		while (*str++);
	}

	// =============================

	msgType = app->Shared.Command & GUIMSG_ACTION_MASK;

	if (msgType <= GUIMSG_ACTION_LIST_DONE)
	{
		str = &KeyMsgTypes[0];
find:	do
		{
			if (!msgType) goto done;
			msgType--;
			while (*str++);
		} while (*str);
		goto unknown;
	}

	if (msgType >= GUIMSG_ACTION_F1)
	{
		msgType -= (GUIMSG_ACTION_F1 - 1);
		str = &buf[0];
		sprintf(&buf[0], "F%u", msgType);
		goto done;
	}

	if (msgType <= GUIMSG_ACTION_EXTRABUTTON)
	{
		if (msgType == GUIMSG_ACTION_SPACE)
		{
			str = "SPACE";
			goto done;
		}

		if (msgType < GUIMSG_ACTION_CLICK) goto unknown;

		str = &MouseMsgTypes[0];
		msgType -= GUIMSG_ACTION_CLICK;
		goto find;
	}

	if (msgType <= GUIMSG_ACTION_PANEL_HOVER_OFF)
	{
		if (msgType < GUIMSG_ACTION_PANEL_SELECT) goto unknown;

		str = &MenuMsgTypes[0];
		msgType -= GUIMSG_ACTION_PANEL_SELECT;
		goto find;
	}

	str = &MiscMsgStrs[0];
	i = 0;
	do
	{
		if (msgType <= MiscMsgVals[i]) goto done;
		++i;
		while (*str++);
	} while (*str);

unknown:
	str = "???";
done:
	printf("GUIMSG_ACTION_%s", str);
}

static const char DbugErr[] = "DONE\0TIMEOUT\0CANCEL\0NO_MSG\0QUIT\0ERROR\0";
static const char DbugErr2[] = "IGNORE\0\
SAME_VALUE\0\
VAL_LIMIT\0\
BADCTLTYPE\0\
BADCMD\0\
RECURSIVE\0\
WINDOW\0\
GRAB\0\
MEM\0\
WINDOW_SYS\0\
SYSTEM\0\
BADPTR\0\
NOCTL\0\
MSGBOXBLOCK\0\
NOSTRWIDTH\0\
NOTONDRAW\0\
TOO_MANYGRPS\0";

static void debug_guimsg_err(GUIAPPHANDLE app, register int32_t result)
{
	const char *	err;

	if (!result)
	{
		err = "NONE";
		goto gerr;
	}

	if (result < 0)
	{
		err = DbugErr;
		result = -result;
	}
	else
	{
		err = DbugErr2;
		result -= (GUIERR_IGNORE - 1);
	}
	do
	{
		if (!(--result)) goto gerr;
		while (*err++);
	} while (*err);

	err = "???";
gerr:
	printf("GUIERR_%s", err);
}

#endif



















// =======================================
// Help preset dialog, and DOC GUICTL
// =======================================

/***************** docDraw() ****************
 * Draws the text for a GUICTL_DOC. Called for
 * an XWindow Expose event.
 *
 * Uses GUIAPP's String[] buffer.
 */

static int32_t docDraw(GUIAPPHANDLE app)
{
	GUIWINHANDLE				win;
	register GUICTL_DOC *   ctl;
	register const char *   ptr;
	GUIBOX * 					box;
	uint16_t						yPos, xPos, lineHeight, lineNum, widest;
	unsigned char				color;

	win = app->Shared.Window;
	ctl = (GUICTL_DOC *)app->Shared.SelectedCtl;
	box = &app->Shared.Area->Box;

	// Position at upper left corner
	xPos = box->Left;
	yPos = box->Top;

	// Use IdNumber as a count of lines remaining below VisibleLines (ie, page scroll amount)
	widest = lineNum = ctl->VisibleLines = ctl->Ctl.IdNumber = 0;

	if (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
	{
		color = ctl->Ctl.Color >> 4;
		setColor(win, color);
	}

	lineHeight = set_ctl_font(app, ctl->Ctl.Flags);

	if (!(ptr = ctl->Ctl.Text)) goto done;

	goto start;

	for (;;)
	{
		char *						dest;
		cairo_text_extents_t		textExtents;
		register char				chr;

		// If <= ' ' or '\n' or '\0', or color byte, then flush word
		if ((chr = *ptr++) <= ' ' || dest >= &app->Shared.String[PATH_MAX - 8])
		{
			// We first need to flush any pending output at the current color/position
loop:		*dest = 0;
			if (app->Shared.String[0])
			{
				uint16_t		width;

				// See if it fits on the current line
				cairo_text_extents(win->CairoGraphics, &app->Shared.String[0], &textExtents);
				width = textExtents.width;
				if (xPos + width <= box->Right)
				{
					// The word fits, so print it
forcefit:		if (lineNum >= ctl->TopLineNum && lineNum != 0xffff)
					{
						if (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
						{
							setColor(win, color);
							GuiTextDraw(app, xPos, yPos, &app->Shared.String[0]);
						}

						if (widest < xPos + width) widest = xPos + width;
					}

					// Advance xPos cursor position, but not line #
					xPos += width;

					// Leave a space after the text just displayed if next char or current char is a space
					if (chr == ' ' || ptr[0] == ' ') xPos += (app->GuiFont.CharWidth / 2);

					// Get rid of the text we just output
					goto nul_buf;
				}

				// Substitute a newline char. But first, save any color byte
				if (chr >= 16 && chr < ' ') color = chr - 16;
				if (chr) chr = '\n';

				// If flush was due to window not wide enough for a single word, print whatever we have, clipped to
				// right edge, and start a new line with the next word
				if (xPos <= box->Left)
				{
					ptr--;
					goto forcefit;
				}
			}
			else
			{
				// We haven't yet gotten anything to print
nul_buf:		app->Shared.String[0] = 0;
			}

			// Skip leading spaces, newlines, and color bytes before the next word
			while (chr <= ' ')
			{
				// No more text to display?
				if (!chr)
				{
					// A partial line at the end?
					if (xPos > box->Left)
					{
						if (lineNum == 0xffff) ++ctl->Ctl.IdNumber;
						else ++ctl->VisibleLines;
					}
					goto done;
				}

				// Advance to the next line. Could be either because we overflowed the righthand
				// border above, or because of an actual newline in the text. In the former
				// case, we still have some text to output
				if (chr >= 16 && chr < ' ') color = chr - 16;
				else if (chr == '\n')
				{
					// Reset to left margin
					xPos = box->Left;

					// Are we still outputting text?
					if (lineNum != 0xffff)
					{
						// Next line #. We're counting lines displayed -- not line breaks
						if (++lineNum >= ctl->TopLineNum)
						{
							++ctl->VisibleLines;

							// Increase yPos to next line
							yPos += lineHeight;

							// Can another line fit in the window? If not, then we're done with
							// VisibleLines. Now count remaining lines to see what's left
							// to PAGE DOWN to
							if (yPos + lineHeight > box->Bottom) lineNum = 0xFFFF;

							// Do we have to move our above word to a newline?
							if (app->Shared.String[0])
							{
								chr = ' ';
								goto loop;
							}
						}
					}

					// We're counting lines after "VisibleLines"
					else if (++ctl->Ctl.IdNumber >= ctl->VisibleLines) goto done;
				}

start:		chr = *ptr++;
			}

			// Reset to buffer start
			dest = &app->Shared.String[0];
		}

		// Save next char of word
		*dest++ = chr;
	}

done:
	{
	register uint32_t		flags;

	flags = ctl->Ctl.Flags & ~(GUICFLAG_DOWN_ARROW|GUICFLAG_UP_ARROW);
	if (ctl->Ctl.IdNumber) flags |= GUICFLAG_DOWN_ARROW;
	if (ctl->TopLineNum) flags |= GUICFLAG_UP_ARROW;
	if (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
	{
		if (ctl->Ctl.Flags != flags) ctl->Ctl.Flags = flags | GUICFLAG_ARROW_UPDATE;
	}
	else
	{
		if (ctl->Ctl.Flags & GUICFLAG_X_EXPAND) ctl->Ctl.Width = widest;
		if (ctl->Ctl.Flags & GUICFLAG_Y_EXPAND) ctl->Ctl.Height = (lineHeight * ctl->VisibleLines);
	}
	}
	return 0;
}

/***************** free_doc_mem() ***************
 * Frees text buffers of all GUICTL_DOC's marked
 * GUICFLAG_ALLOCATED.
 */

static void free_doc_mem(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register GUICTL *    ctl;

	app->GroupStackIndex = 0;
	ctl = win->Ctls;

group:
	while (ctl)
	{
		if (GuiCtlIsGroup(ctl))
		{
			app->GroupStack[++app->GroupStackIndex].GroupCtl = (GUICTL_GROUPBOX *)ctl;
			ctl = ((GUICTL_GROUPBOX *)ctl)->Child;
			goto group;
		}

		free_one_doc(ctl);

next: ctl = ctl->Next;
	}

	if (app->GroupStackIndex)
	{
		ctl = (GUICTL *)app->GroupStack[app->GroupStackIndex--].GroupCtl;
		goto next;
	}
}

static void free_one_doc(register GUICTL * ctl)
{
	if ((ctl->Flags & (GUICTL_ENUM_MASK|GUICFLAG_ALLOCATED|GUICFLAG_CMD_FUNC)) == (GUI_DOC_TYPE|GUICFLAG_ALLOCATED) && ctl->Text)
	{
		free((void *)ctl->Text);
		ctl->Text = 0;
		ctl->Flags &= ~GUICFLAG_ALLOCATED;
	}
}

static GUICTL * findCtlByType(register GUICTL * ctl, register uint32_t type)
{
	while (ctl)
	{
		register GUICTL *    temp;

		if (GuiCtlTypeIs(ctl, type)) break;

		if (GuiCtlIsGroup(ctl) && (temp = findCtlByType(((GUICTL_GROUPBOX *)ctl)->Child, type)))
			return temp;
		ctl = ctl->Next;
	}

	return ctl;
}

/***************** doc_handler() ******************
 * Processes user input in a GUICTL_DOC (embedded) ctl.
 */

static char doc_handler(register GUIAPPHANDLE app)
{
	register GUICTL_DOC *   ctl;
	register uint16_t       cnt;

	ctl = (GUICTL_DOC *)app->Shared.SelectedCtl;
	cnt = ctl->VisibleLines;

	switch (GuiMsgAction(app->Shared.Command))
	{
		case GUIMSG_ACTION_DOWN:
			cnt = 2;
			goto down;

		case GUIMSG_ACTION_UP:
			cnt = 2;
			// fall through

		case GUIMSG_ACTION_PAGE_UP:
		{
			if (ctl->TopLineNum <= cnt) goto home;
			ctl->TopLineNum -= cnt;
			goto upd;
		}

		case GUIMSG_ACTION_SPACE:
		case GUIMSG_ACTION_PAGE_DOWN:
		{
down:		if (cnt <= ctl->Ctl.IdNumber || (cnt = ctl->Ctl.IdNumber))
			{
				ctl->TopLineNum += cnt;
upd:			if (!(app->Shared.Window->InternalFlags & GUIWFLAG_HELP_DLG))
				{
					app->Shared.SelectedCtl = (GUICTL *)ctl;
					app->Shared.SelectedSubCtl = 0;
					ctlSetSelect(app);
				}

				GUICTLUPDATE(app, app->Shared.Window, (GUICTL *)ctl, GUICFLAG_VALUE_CHANGE, "doc_keypress");
			}
		}

		case GUIMSG_ACTION_CLICK:
		{
			break;
		}

		case GUIMSG_ACTION_HOME:
		{
			if (ctl->TopLineNum)
			{
home:       ctl->TopLineNum = 0;
				goto upd;
			}
		}

		default:
			return GUIERR_IGNORE;
	}

	return (ctl->Ctl.Flags & GUICFLAG_REPORTDOC) ? 0 : GUIERR_IGNORE;
}

/***************** handle_help_msg() ******************
 * Processes user input for a window in GUIWFLAG_HELP_DLG mode.
 */

static int32_t handle_help_msg(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register uint32_t			cmd;
	register int32_t			result;

	win = app->Shared.Window;
	result = GUIERR_IGNORE;
	cmd = app->Shared.Command;

	// If he clicked the OK button, end this help window
	if (GuiMsgIsPreset(cmd))
	{
		result = GUIERR_DONE;
		goto done;
	}

	if (cmd == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_DRAW))
		winDraw(app, win);
	if (cmd == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_CLOSE))
	{
		result = GUIERR_QUIT;
done:	close_win(app, win);
	}

	return result;
}

/******************* GuiExeGetPath() *******************
 * Copies the path of this EXE into the passed buffer.
 *
 * RETURNS: Size of path in CHARs.
 */

uint32_t GuiExeGetPath(char * buffer)
{
	char              linkname[64];
	register pid_t    pid;
	register long     offset;

	pid = getpid();
	snprintf(&linkname[0], sizeof(linkname), "/proc/%i/exe", pid);
	offset = readlink(&linkname[0], buffer, PATH_MAX);
	if (offset == -1)
		offset = 0;
	// Chop off exe name
	while (offset && buffer[offset - 1] != '/') --offset;
	buffer[offset] = 0;
	return (uint32_t)offset;
}

/**************** loadHelpPage() ******************
 * Loads the specified (nul-terminated) text file
 * into allocated ram, and stores the pointer in
 * "GUICTL_DOC->Ctl.Text" (which must be freed by caller).
 *
 * name =   Nul-term filename, minus .txt extension and path.
 */

static int loadHelpPage(GUIAPPHANDLE app, GUICTL_DOC * docCtl)
{
	register int               hFile;
	register unsigned char     flag, customname;
	register uint32_t          len;
	char *                     ptr;
	int                        err;

	ptr = &app->Shared.String[0];

	// Get name of file in exe dir
	flag = 0;

	if (*ptr)
	{
		len = strlen(ptr);
		if (ptr[len - 1] !=  '\\') ptr[len++] =  '\\';
		customname = 1;
	}
	else
	{
again:
		customname = 0;
		len = GuiExeGetPath(ptr + flag) + flag;
	}
	strcpy(&ptr[len], docCtl->Ctl.Text);
	strcat(&ptr[len], &Extension[0]);   // .txt

	// Open the file
	if ((hFile = open(&app->Shared.String[0], O_RDONLY|O_NOATIME)) != -1)
	{
		{
		register struct stat *  buf;

		// Get the size
		buf = (struct stat *)(ptr + PATH_MAX - sizeof(struct stat));
		err = fstat(hFile, buf);
		len = buf->st_size;
		}
		if (err == -1)
			err = errno;
		else
		{
			// Allocate a buffer to read in the whole file
			if (!(ptr = (char *)malloc(len + 1)))
				err = ENOMEM;
			else
			{
				// nul-terminate
				err = ptr[len] = 0;

				// Read in the file
				if (read(hFile, ptr, len) != len)
				{
					err = errno;
					free(ptr);
					ptr = 0;
				}
				else
				{
					docCtl->Ctl.Text = ptr;
					docCtl->Ctl.Flags |= GUICFLAG_ALLOCATED;
				}
			}
		}

		close(hFile);
	}
	else
		err = errno;

	// If not in exe dir, look in /usr/share/(exeName)
	if (err == ENOENT && !flag)
	{
		if (customname) goto again;
		memcpy(ptr, &UserShare[0], sizeof(UserShare));
		flag = sizeof(UserShare);
		goto again;
	}

	if ((app->Shared.SystemErrno = err)) err = GUIERR_SYSTEM;
	return err;
}

/******************* GuiHelpShow() ********************
 * Loads/displays a help page.
 *
 * win = GUIWIN in which the help page is
 *       displayed. 0 if open a new window.
 * GUIAPP->HelpText = Ptr to nul-terminated text to display.
 * GUIAPP->HelpColor
 * GUIAPP->HelpFlags = GUIHELP_LOADFILE set if the text needs to be
 * 			loaded. In this case GUIAPP->HelpText is the nul-term
 * 			filename of help page, minus .txt extension and path.
 * 			GUIAPP->String is any path name, or nul string if default.
 * GUIAPP->String = The path to the help file, or "" if
 *          use the default path. Valid only when Help.Flags=GUIHELP_LOADFILE.
 *
 * The default path to help files is assumed to be the
 * executable's path, or secondly the executable's /usr/share path.
 *
 * NOTE: Returns 0 if success, otherwise GUIERR_xxx.
 */

int32_t GuiHelpShow(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	register unsigned char	flags;
	int32_t						err;

	// Can't show the help window if this window is showing a file, numpad, or help preset dlg
	if (app->BlockingWin || (win && ((win->InternalFlags & (GUIWFLAG_FILE_DLG|GUIWFLAG_NUMPAD_DLG|GUIWFLAG_HELP_DLG)) ||

	// Also can't show help if this window is currently being drawn
		(win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS))))
	{
#ifdef DEBUG_PRESETDLG
		if (win && win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
			printf("ERROR: Called GuiHelpShow while the window is being drawn!\r\n");
		else
			printf("ERROR: GuiHelpShow called recursively!\r\n");
#endif
		err = GUIERR_ERROR;
	}
	else
	{
		register GUICTL_DOC *	ctl;

		err = 0;
		flags = app->Shared.HelpFlags;

		// If user wants to open a new help window, but has set
		// the reuse flag, he wants us to first use any popup help
		// window currently open
		if (!win && (flags & GUIHELP_REUSE_WIN))
		{
			win = &app->MainWin;
			do
			{
				if (win->InternalFlags & (GUIWFLAG_HELP_DLG|GUIWFLAG_AUTO_CLOSE)) break;
			} while ((win = win->Next));
		}

		// If not opening a new win, make sure the one we're using has any allocated mem freed first
		if (win && (win->InternalFlags & GUIWFLAG_HELP_DLG)) free_one_doc(&win->HelpDlg.DocCtl.Ctl);

		win = createDialog(app, win, GUIWFLAG_HELP_DLG|GUIWFLAG_HAS_SIZEABLE);

		ctl = &win->HelpDlg.DocCtl;
		memset(ctl, 0, sizeof(GUICTL_DOC));
		ctl->Ctl.Text = app->Shared.HelpText;
		ctl->Ctl.Flags = GUI_DOC_TYPE|GUICFLAG_SMALLTEXT|GUICFLAG_ARROW_UPDATE|GUICFLAG_X_EXPAND|GUICFLAG_Y_EXPAND;
		if (!(ctl->Ctl.Color = app->Shared.HelpColor)) ctl->Ctl.Color = DefColors[GUI_DOC_TYPE];
		ctl->Ctl.X = ctl->Ctl.Y = getMetric(app, GUIMETRIC_XBORDER);
		ctl->Ctl.Width = win->WinPos.Width - app->GuiFont.CharWidth; // (ctl->Ctl.X << 1);
		ctl->Ctl.Height = win->WinPos.Height - GuiGetMetric(app, GUIMETRIC_BUTTON|GUIMETRIC_2YBORDER);

		win->Options = GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ESC_KEY_CANCEL|GUIWIN_OPT_DOC_KEYS;

		// Load text?
		if ((flags & GUIHELP_LOADFILE) && (err = loadHelpPage(app, ctl)))
			close_win(app, win);
		else
		{
			app->Shared.WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW;
			app->Shared.SelectedCtl = GUISELECT_LOWERBTN;
			app->Shared.SelectedSubCtl = GUIBTN_OK;
			app->Shared.WinInfo.Banner.Text = 0;
			app->Shared.WinInfo.ControlsList = &win->HelpDlg.DocCtl.Ctl;
			GuiWinSetValue(app, GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_FOCUS|GUI_WIN_SHOW|GUI_WIN_SET_BANNER_TEXT|GUI_WIN_SET_CONTROLS);
			win->InternalFlags |= GUIWFLAG_HAS_SIZEABLE;
		}

		app->InternalAppFlags &= ~GUIAPP_BYPASS_RESTRICT;
	}

	return err;
}






















// ===============================
// Panel
// ===============================

/****************** panelHover() ******************
 * Tests if the mouse pointer is over the panel bar.
 *
 * Returns ptr to the GUI_PANEL_ITEM the mouse is over.
 *
 * Sets GUIAPP->PanelNum to the panel number the
 * mouse is over where 0 is the first panel, 1 is the
 * second, etc. A panel number of GUIPANEL_WINDOWCLOSE
 * means the mouse is over the window close box. A panel
 * number of GUIPANEL_RESERVE means the mouse is over any
 * panel bar area you reserved with GUIPANEL_SET->Reserve.
 * A panel number of GUIPANEL_NONE means the mouse pointer
 * is not over the panel bar.
 */

static uint16_t panel_reserved(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	// If the window has no titlebar, leave room on right for a window close box. Regardless, leave
	// room for app-requested space
	return ((win->InternalFlags & GUIWFLAG_NOTITLEBAR) ? getMetric(app, GUIMETRIC_WINDOWCLOSE) : 0) + win->PanelReserve;
}

static uint16_t panel_right_edge(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register uint16_t    reserve, rightEdge;

	reserve = panel_reserved(app, win);
	rightEdge = win->WinPos.Width;
	if (rightEdge < reserve) reserve = rightEdge;
	return rightEdge - reserve;
}

static void getPanelReserveArea(register GUIAPPHANDLE app, register GUIWINHANDLE win, register GUIBOX * box)
{
	if (win->Panel && win->PanelReserve)
	{
		box->Left = panel_right_edge(app, win);
		box->Right = box->Left + win->PanelReserve;
		if (box->Right > win->WinPos.Width) box->Right = win->WinPos.Width;
		box->Top = 0;
		box->Bottom = getMetric(app, GUIMETRIC_PANELHEIGHT);
	}
	else
		memset(box, 0, sizeof(GUIBOX));
}

static uint16_t calcPanelPadding(register GUIAPPHANDLE app, GUIWINHANDLE win)
{
	register uint16_t          totalWidth;
	register unsigned char     labelNum;

	{
	register GUI_PANEL_ITEM *  panel;

	// Get the total width of all labels
	panel = win->Panel;
	totalWidth = labelNum = 0;
	do
	{
		totalWidth += panel->Width;
		labelNum++;
	} while ((panel = panel->Next));
	}

	{
	register uint16_t          rightEdge;

	// Leave room for any close box, and other app customizations to titlebar
	rightEdge = panel_right_edge(app, win);

	// Get the amount of padding around each label
	if (rightEdge > totalWidth)
		return ((rightEdge - totalWidth) / labelNum);
	return 0;
	}
}

static GUI_PANEL_ITEM * panelHover(register GUIAPPHANDLE app, GUIWINHANDLE win, unsigned char * panelNumPtr)
{
	register GUI_PANEL_ITEM *  panel;
	unsigned char              panelNum;
	uint16_t                   rightEdge;

	// If not a click on the panel, set panelNum=GUIPANEL_NONE
	panel = 0;
	panelNum = GUIPANEL_NONE;
	if (app->Shared.Mouse.AbsY <= getMetric(app, GUIMETRIC_PANELHEIGHT) &&
		(rightEdge = panel_right_edge(app, win)))
	{
		register uint16_t       x;

		// Is it in the reserved area? Set PanelNum to GUIPANEL_RESERVE
		x = app->Shared.Mouse.AbsX;
		if (x >= rightEdge)
		{
			panelNum = GUIPANEL_RESERVE;

			// Close box? PanelNum=GUIPANEL_WINDOWCLOSE
			if ((win->InternalFlags & GUIWFLAG_NOTITLEBAR) && x >= win->WinPos.Width - getMetric(app, GUIMETRIC_WINDOWCLOSE))
				panelNum = GUIPANEL_WINDOWCLOSE;
		}
		else
		{
			register uint16_t          padding, nextX;

			padding = calcPanelPadding(app, win);
			panel = win->Panel;
			nextX = panelNum = 0;
			do
			{
				nextX += panel->Width + padding;
				if (nextX > rightEdge) nextX = rightEdge;
				if (x < nextX) goto done;
				panelNum++;
			} while ((panel = panel->Next));

			panelNum =  GUIPANEL_NONE;
		}
	}

done:
	*panelNumPtr = panelNum;
	return panel;
}

/****************** panelCalcLabelWidths() ******************
 * Sets each GUI_PANEL_ITEM->Width field to the pixel width of its
 * label in the panel bar.
 */

static uint16_t panelCalcLabelWidths(GUIAPPHANDLE app, register uint16_t flag)
{
	GUIWINHANDLE					win;
	register GUI_PANEL_ITEM *	panel;
	register uint16_t				total;

	win = app->Shared.Window;
	panel = win->Panel;
	total = 0;

	// Measure the widths, or simply sum up uptodate widths
	if (flag)
	{
		// Add 2 chars worth of spacing around each label
		flag = (2 * getMetric(app, GUIMETRIC_CHARWIDTH));

		GuiTextSetSmall(app, win);
		do
		{
			// Set default colors (selected/unselected) if app didn't specify it
			if (!panel->Color) panel->Color = (GUICOLOR_PINK << 4) | GUICOLOR_PANEL;

			panel->Width = (uint16_t)GuiTextWidth(app, win, panel->Label) + flag;
			total += panel->Width;
		} while ((panel = panel->Next));
	}
	else
	{
		do
		{
			total += panel->Width;
		} while ((panel = panel->Next));
	}

	return total;
}

/******************** panelDraw() *********************
 * Draws the panel bar.
 */

static void panelDraw(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	register GUI_PANEL_ITEM *  panel;
	uint16_t                   rightEdge, y;

	if ((panel = win->Panel))
	{
		if (win->DrawFlags & GUIWFLAG_PANEL_FORMAT)
			panelCalcLabelWidths(app, 1);

		// Leave room for any close box, and other app customizations to panel
		if ((rightEdge = panel_right_edge(app, win)))
		{
			register uint16_t          x, padding;
			register unsigned char     labelNum;

#ifdef DEBUG_WINDOW_DRAW
			printf("Drawing panel...\r\n");
#endif
			// Calculate the amount of blank space around each
			// label in the panel bar, to fill the window width
			padding = calcPanelPadding(app, win);

			GuiTextSetSmall(app, win);
			x = labelNum = 0;
			y = getMetric(app, GUIMETRIC_PANELHEIGHT);

			do
			{
				uint16_t    nextX;

				// Background color
				nextX = x + panel->Width + padding;
				if (nextX > rightEdge) nextX = rightEdge;

				// Label
				setColor(win, (labelNum++ == win->PanelSelect ? (panel->Color >> 4) : panel->Color));
				cairo_rectangle(win->CairoGraphics, x, 0, nextX, y);
				cairo_fill(win->CairoGraphics);

				// Separation line
				x += getMetric(app, GUIMETRIC_CHARWIDTH) + (padding >> 1);
				if (x + panel->Width < rightEdge)
				{
					setColor(win, GUICOLOR_BLACK);
					GuiTextDraw(app, x, y >> 2, panel->Label);
				}

				x = nextX;
				cairo_move_to(win->CairoGraphics, x, 0);
				cairo_line_to(win->CairoGraphics, x, y);
				cairo_stroke(win->CairoGraphics);

			} while ((panel = panel->Next) && x < rightEdge);

			setColor(win, GUICOLOR_BLACK);
			cairo_move_to(win->CairoGraphics, 0, y);
			cairo_line_to(win->CairoGraphics, rightEdge, y);
			cairo_stroke(win->CairoGraphics);
		}
	}
	// NOTE: Caller draws app custom drawing area

	GuiTextSetLarge(app, win);
}

/**************** panelOperation() *******************
 * Called by app to perform operations upon the panelbar.
 *
 * RETURN: The PANEL number affected by the operation. 0xff
 * if none.
 *
 * NOTE: Sets GUIAPP->SelectedPanelItem to the affected
 * GUI_PANEL_ITEM.
 */

#define GUIPANEL_REFRESH		0x01
#define GUIPANEL_CLICK			0x02
#define GUIPANEL_HOVER			0x04
#define GUIPANEL_NEXT			0x08

static unsigned char panelOperation(GUIAPPHANDLE app, uint32_t operation)
{
	GUIWINHANDLE               win;
	register GUI_PANEL_ITEM *  panel;
	register unsigned char     val;

	win = app->Shared.Window;
	val = GUIPANEL_NONE;
	if ((panel = win->Panel))
	{
		if (operation & GUIPANEL_HOVER)
		{
			unsigned char	panelNum;

			panel = panelHover(app, win, &panelNum);
			if ((val = panelNum) >= GUIPANEL_RESERVE)
			{
				if (operation & GUIPANEL_CLICK)
				{
					if (val == GUIPANEL_RESERVE) goto click;

					// If over the close box, change the event to a TYPE_WINDOW event with a WINDOW_CLOSE action. But
					// only if a left mouse down. Ignore all other mouse
					if (val == GUIPANEL_WINDOWCLOSE)
					{
						if ((app->Shared.Command & GUIMSG_ACTION_MASK) == GUIMSG_ACTION_PANEL_HOVER_OFF || app->Grab.MouseBtn != 1)
						{
							val = GUIPANEL_NONE;
							goto store;
						}

						app->Shared.Command = GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_CLOSE;
					}
				}

				goto out;
			}

			// Change MOUSE_ON/OFF to HOVER_ON/OFF
			app->Shared.Command = (!(app->Shared.Command & GUIMSG_TYPE_MOUSE_OFF)) ? GUIMSG_TYPE_PANEL|GUIMSG_ACTION_PANEL_HOVER_ON : GUIMSG_TYPE_PANEL|GUIMSG_ACTION_PANEL_HOVER_OFF;
		}
		else if (operation & GUIPANEL_NEXT)
		{
			register GUI_PANEL_ITEM *  nextPanel;

			nextPanel = panel;
			val = 0;
			do
			{
				if (!(nextPanel = nextPanel->Next))
				{
					nextPanel = panel;
					val = 0;
					break;
				}
			} while (++val <= win->PanelSelect);
			panel = nextPanel;
			if (win->PanelSelect != val)
			{
				win->PanelSelect = val;
				operation |= GUIPANEL_REFRESH;
				app->Shared.Command = GUIMSG_TYPE_FOCUS_ON | GUIMSG_ACTION_FOCUS_PANEL;
			}
			else
				val = GUIPANEL_NONE;
		}

		if (operation & GUIPANEL_CLICK)
		{
			// If caller asked for both a HOVER and CLICK operation, change the
			// TYPE_HOVER/HOVER_PANEL event only if HOVER detected the mouse
			// over the panel bar. Otherwise leave the GUIPANEL_NONE result.
			//
			// Ditto with a NEXT and CLICK operation. (But here it's a
			// TYPE_FOCUS/FOCUS_PANEL event).
			//
			// If a CLICK without HOVER/NEXT, then caller wants a TYPE_PANEL/PANEL_SELECT
			// event for the current panel
			if (val == GUIPANEL_NONE)
			{
				if (operation & (GUIPANEL_NEXT|GUIPANEL_HOVER)) goto out;

				val = 0;
				while (val < win->PanelSelect && panel->Next)
				{
					panel = panel->Next;
					val++;
				}
			}
			else
			{
				win->PanelSelect = val;
				operation |= GUIPANEL_REFRESH;
			}

click:	app->Shared.Command = (app->DClickFlag ?	GUIMSG_TYPE_PANEL|GUIMSG_ACTION_PANEL_SELECT|GUIMSG_TYPE_MOUSE_DBLCLICK :
																GUIMSG_TYPE_PANEL|GUIMSG_ACTION_PANEL_SELECT);
		}

		if (operation & GUIPANEL_REFRESH)
			SUBMIT_UPDATE(app, win, val == GUIPANEL_RESERVE ? GUIWFLAG_DRAW_PANEL_CUSTOM : GUIWFLAG_DRAW_PANEL, "panelOperation");
	}
out:
	if (val != GUIPANEL_NONE)
	{
store:
		app->Shared.PanelNum = val;
		app->Shared.SelectedPanelItem = panel;
	}

	return val;
}























// ====================================
// Preset Dialogs
// ====================================

/******************* set_modal() ******************
 * Begins "modal mode" for the specified window.
 *
 * When we make a window modal, all other (not modal) windows
 * don't receive any events. So the user can't interact with them.
 *
 * NOTE: Our design allows more than 1 window to simultaneously be
 * modal.
 */

static void set_modal(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	win->InternalFlags |= GUIWFLAG_MODAL;
	app->InternalAppFlags |= GUIAPP_MODAL;
}

static void quarter_size(register GUIAPPHANDLE app)
{
	GUISCREENINFO	screenSize;

	// Fill in a GUISCREENINFO with info about the computer's screen size
	get_screen_size(app, &screenSize);

	// Let's arbitrarily calculate our window size to 1/4 of the screen size
	app->Shared.WinInfo.Area.Width = screenSize.Width / 4;
	app->Shared.WinInfo.Area.Height = screenSize.Height / 4;
	app->Shared.WinInfo.Area.X = screenSize.Width / 8;
	app->Shared.WinInfo.Area.Y = screenSize.Height / 8;
}

static void reset_win_state(GUIAPPHANDLE app, register GUIWINHANDLE win, register uint32_t winIntFlags)
{
	win->Banner.Text = 0;
	win->Panel = 0;
	win->Ctls = 0;
	win->Banner.Options = win->UpperBtnsCtl.NumOfLabels = win->LowerBtnsCtl.NumOfLabels = 0;
	win->InternalFlags &= ~winIntFlags;
	emptyMsgQueue(app, win, GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_KEY_ON);
}

/******************* createDialog() ******************
 * Creates/inits one of our preset dialogs: Message box,
 * help window, file/dir picker, Numeric pad, or on-screen
 * keyboard.
 *
 * win =    0 if opening a new window. In this case, you must
 *          also set GUIAPP->WinInfo.TitleBar
 *
 * RETURNS: Ptr to the GUIWIN.
 */

static GUIWINHANDLE createDialog(GUIAPPHANDLE app, register GUIWINHANDLE win, uint32_t flags)
{
	register GUIWINHANDLE	prevWin;

#ifdef DEBUG_ALL
	printf("createDialog()\r\n");
#endif

#ifdef DEBUG_GRAB
	printf("\tGrab cancelled by a preset dialog being opened.\r\n");
#endif
	clear_pending(app);

	// Our preset dlgs need to get around security checks
	app->InternalAppFlags |= GUIAPP_BYPASS_RESTRICT;

	// Open a new window (win=0), or setup the existing window?
	if (!(prevWin = win))
	{
		register uint32_t		operation;

		// A new window. Note which win (if any) we're grabbing the focus from
		prevWin = app->Shared.Window;

		operation = GUI_WIN_CREATE|GUI_WIN_OPEN|GUI_WIN_SET_TITLEBAR;

		// If dialog doesn't have a specific width/height, then use a default. For help and msg,
		// we use 1/4 screen size
		if (flags & (GUIWFLAG_MSG_DLG|GUIWFLAG_HELP_DLG)) quarter_size(app);

		// GuiNumpadShow sets GUIAPP->Area.Width/Height
		if (flags & (GUIWFLAG_MSG_DLG|GUIWFLAG_HELP_DLG|GUIWFLAG_NUMPAD_DLG))
			operation = GUI_WIN_CREATE|GUI_WIN_OPEN|GUI_WIN_SET_TITLEBAR|GUI_WIN_SIZE|GUI_WIN_MOVE;

		// Open our new window
		app->Shared.Window = 0;
		if (!GuiWinSetValue(app, operation))
		{
			// GUI_WIN_OPEN has now made it the current win
			win = app->Shared.Window;

			// Flag that we need to close when we're later dismissed
			flags |= GUIWFLAG_AUTO_CLOSE;

			goto good;
		}

		// Damn! We couldn't open a new win. Fallback on using the current (existing) win
		// (could be MainWin)
		win = prevWin;
	}
	if (!(win = check_valid_win(app, win)))
		win = &app->MainWin;

	{
	PRESETDLG_SAVEBUF *		save;
good:
	save = (flags & GUIWFLAG_MSG_DLG) ? &app->SaveBuf : &win->SaveBuf;

	// Save some settings temporarily, so we can restore them on exit from modal mode. If we're
	// using an existing window, we must save all the fields we intend to change (and must later
	// restore). If a new window, all we need save is which window is current.
	//
	// But for both cases, we must save a GUIAPP field we'll change. We need to disable timeout
	save->TimeoutAmt = app->TimeoutAmt;
	app->TimeoutAmt = 0;

	// Make sure this is the current window
	app->Shared.Window = win;

	if (flags & GUIWFLAG_AUTO_CLOSE)
	{
		// Save which win we re-select when we're dismissed
		save->Former = prevWin;
	}
	else
	{
		// Since we're using an existing win, we need to save its state (well... only the part that
		// we're going to alter)
		memcpy(&save->Flags, &win->InternalFlags, (2 * sizeof(uint32_t)) + (3 * sizeof(void *)) + (sizeof(struct GUIBANNER)) + sizeof(char));
		save->LowPresets = win->LowerBtnsCtl.Ctl.PresetMask;
		save->UpperNumOfLabels = win->UpperBtnsCtl.NumOfLabels;

		// Reset state as if a new window. We'll later restore from PRESETDLG_SAVEBUF
		reset_win_state(app, win, GUIWFLAG_DRAW_ALL_CUSTOM|GUIWFLAG_DRAW_CLIP|GUIWFLAG_DRAW_RESIZE|GUIWFLAG_BANNER_ERASE|GUIWFLAG_PANEL_FORMAT|
							GUIWFLAG_MODAL|GUIWFLAG_EDIT_DONE|GUIWFLAG_RECYCLED|GUIWFLAG_HAS_SIZEABLE|GUIWFLAG_HAS_CENTERED|GUIWFLAG_MSGBOX_BTN|
							GUIWFLAG_AUTO_CLOSE|GUIWFLAG_FILE_DLG|GUIWFLAG_MSG_DLG|GUIWFLAG_NUMPAD_DLG|GUIWFLAG_HELP_DLG);
	}
	}

	win->Banner.Color = GUICOLOR_BLUE;

	win->InternalFlags |= flags;

	GuiTextSetLarge(app, win);

	return win;
}

/*************** update_modal() ***************
 * Updates GUIAPP's GUIAPP_MODAL based upon whether
 * there are still any modal windows.
 */

static void update_modal(register GUIAPPHANDLE app)
{
	register GUIWINHANDLE      enumerate;

	app->InternalAppFlags &= ~GUIAPP_MODAL;

	enumerate = &app->MainWin;
	do
	{
		if (enumerate->InternalFlags & GUIWFLAG_MODAL) app->InternalAppFlags |= GUIAPP_MODAL;
	} while ((enumerate = enumerate->Next));

	// Drop out of modal mode only after app clears modal from all windows,
	// and all error/numpad modal dialogs are closed
#if defined(DEBUG_XLOOP)
	printf("\t%s MODAL mode.\r\n", (app->InternalAppFlags & GUIAPP_MODAL) ? "Still in" : "Dropped out of");
#endif
}

static void clear_pending(register GUIAPPHANDLE app)
{
	RESETGRAB(app, "clear_pending cancelled grab.");
	app->InternalAppFlags &= ~GUIAPP_POSTPONED_EDIT;
}

/*************** destroyDialog() ***************
 * Closes/frees a preset dialog created above. For
 * a normal window, just frees resources and ends
 * any modal state.
 */

static void destroyDialog(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register uint32_t			flags;

	// Cache the flags in case some routine alters them below
	flags = win->InternalFlags;

	// Discard extraneous mouse/key events for this win
	emptyMsgQueue(app, win, GUIMSG_TYPE_KEY_ON|GUIMSG_TYPE_MOUSE_ON);

	// Closing a preset dialog?
	if (flags & (GUIWFLAG_FILE_DLG|GUIWFLAG_MSG_DLG|GUIWFLAG_NUMPAD_DLG|GUIWFLAG_HELP_DLG))
	{
		register PRESETDLG_SAVEBUF *	save;

		// If closing the msg dlg, then clear any blocking
		if (win == app->BlockingWin)
		{
			save = &app->SaveBuf;
			app->BlockingWin = 0;
		}
		else
		{
			save = &win->SaveBuf;

			// File dialog needs filename list freed
			if (flags & GUIWFLAG_FILE_DLG) free_dir(win);

			// Help win needs any loaded file freed
			else if ((flags & GUIWFLAG_HELP_DLG) && (win->Ctls->Flags & GUICFLAG_ALLOCATED)) free((void *)(win->Ctls->Text));
			win->Ctls = 0;
		}

		app->TimeoutAmt = save->TimeoutAmt;

		// Restore win to pre-modal state. If createDialog() opened the win,
		// then we didn't save the previous state. We saved only the GUIWIN
		// that was active when the dialog opened
		if (flags & GUIWFLAG_AUTO_CLOSE)
		{
			if (!(app->Shared.Window = check_valid_win(app, save->Former))) goto main;
			goto close;
		}

		memcpy(&win->InternalFlags, &save->Flags, (2 * sizeof(uint32_t)) + (3 * sizeof(void *)) + (sizeof(struct GUIBANNER)) + sizeof(char));

		win->UpperBtnsCtl.NumOfLabels = save->UpperNumOfLabels;

		app->Shared.Window = win;

		win->LowerBtnsCtl.NumOfLabels = 0;
		if ((win->LowerBtnsCtl.Ctl.PresetMask = save->LowPresets))
		{
			win->LowerBtnsCtl.Ctl.IdNumber = 0xff;
			init_preset_btns(app, &win->LowerBtnsCtl);
		}

		// Delay complete redrawing, in case the app changes the contents of the win. Otherwise,
		// we may filter out flags we want
		app->AppOptions |= GUIAPP_OPT_PENDING_DRAW;
		win->InternalFlags |= GUIWFLAG_RECYCLED;
	}

	// App window (not a preset dialog)
	else
	{
		free_doc_mem(app, win);

		// If the current window, then switch to the main window. For
		// preset dialogs, this means that GUIERR_DONE, GUIERR_CANCEL,
		// GUIERR_TIMEOUT, etc, are reported to the main window, and
		// the dialog no longer exists when the app gets these GUIERR_xxx
		// returns from GuiAppGetMsg()
		if (win == app->Shared.Window)
main:		app->Shared.Window = &app->MainWin;
close:
		sys_close_win(app->XDisplay, win);

		// DeAllocate GUIWIN unless it's the main window (embedded in the GUIAPP). For MainWin,
		// return it to "new" state
		if (win != &app->MainWin) free(win);
		else
		{
			memset(win, 0, sizeof(struct GUIWIN));
			init_guiwin(app, win);
		}
	}

	// Check if we've dropped out of modal mode
	if (flags & GUIWFLAG_MODAL) update_modal(app);
}

static void emptyMsgQueue(register GUIAPPHANDLE app, register GUIWINHANDLE win, register uint32_t flags)
{
	register uint16_t		bits;

	bits = 0;
	if (flags & GUIMSG_TYPE_MOUSE_ON) bits = ButtonPressMask|ButtonReleaseMask;
	if (flags & GUIMSG_TYPE_KEY_ON)  bits |= KeyPressMask|KeyReleaseMask;
	if (flags & GUIMSG_TYPE_WINDOW)
	{
		win->InternalFlags &= ~GUIWFLAG_DRAW_ALL_CUSTOM;
		bits |= ExposureMask;
	}
	if (flags & GUIMSG_TYPE_SERVICE)
	{
		if (!(app->AppOptions & GUIAPP_OPT_PLUGIN))
		{
			while (__atomic_or_fetch(&app->Lock, 0x80, __ATOMIC_RELAXED) != 0x80)
			{
//				__atomic_and_fetch(&app->Lock, ~0x80, __ATOMIC_RELAXED);
				usleep(500);
			}
		}
		app->ThreadSignal = 0;
		if (!(app->AppOptions & GUIAPP_OPT_PLUGIN)) __atomic_and_fetch(&app->Lock, ~0x80, __ATOMIC_RELAXED);
	}

	if (bits && win->BaseWindow)
	{
		while (XCheckTypedWindowEvent(app->XDisplay, win->BaseWindow, flags, (XEvent *)&app->Shared.BinaryData[PATH_MAX - sizeof(XEvent)]));
	}
}



















// ==============================
// Message Box preset dialog
// ==============================

/*********************** GuiMsgBox() ***********************
 * Displays the specified text in specified window, using
 * "modal mode", and returns when the user clicks upon a
 * response button.
 *
 * win =    GUIWIN displaying the string. If 0, then a new
 *          window is opened (and automatically closed upon
 *          completion).
 *
 * GUIAPP_>WinInfo.TitleBar must be set if opening a new window.
 *
 * GUIAPP->WinInfo.Message =	Ptr to the nul-terminated string to display.
 *
 * GUIAPP->WinInfo.MsgBoxBtns =   GUIBTN_SHOW symbols mask to choose which
 *                response (preset) btns to show.
 *
 * GUIAPP->SelectedSubCtl = GUIBTN_xxx_DEFAULT macro to select the default button.
 *
 * GUIAPP_>MessageWait = How many seconds to wait before the
 *                message box times out. 0 = No timeout.
 *
 * RETURNS: 0 for success, or a GUIERR_xxx value.
 */

int32_t GuiMsgBox(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	if (app->AppOptions & GUIAPP_OPT_ERROR_BELL) XBell(app->XDisplay, 50);

	// Can't show the dialog if a MsgBox already being shown
	if (app->BlockingWin ||

	// Also can't show msgbox if this window is currently being drawn
		(win && (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)))
	{
#ifdef DEBUG_PRESETDLG
		if (!app->BlockingWin)
			printf("ERROR: Called GuiMsgBox while the window is being drawn!\r\n");
		else
			printf("ERROR: GuiMsgBox called recursively!\r\n");
#endif
		return GUIERR_ERROR;
	}

	// Save current level's state, and setup window for modal GuiAppGetMsg() msg box
	app->BlockingWin = win = createDialog(app, win, GUIWFLAG_MSG_DLG|GUIWFLAG_MSGBOX_BTN);

	win->Options = GUIWIN_OPT_ESC_KEY_CANCEL|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_CUSTOM_DRAWING;

	// Caller wants time out?
	app->MsgBoxTime = (app->AppOptions & GUIAPP_OPT_TIMEOUT_MSGBOX) ? 5 : app->Shared.WinInfo.MessageWait;
	if (app->MsgBoxTime) app->TimeoutAmt = 1000;

	app->Shared.WinInfo.ControlsList = 0;

	// The Banner string is the message being displayed. Center it in the window
	win->Banner.Options = (GUIDRAW_Y_CENTER >> 24);

	app->Shared.SelectedCtl = GUISELECT_LOWERBTN;
	app->Shared.CreateFlags = GUICREATE_MODAL_ON;
	GuiWinSetValue(app, GUI_WIN_SHOW|GUI_WIN_SET_MODAL|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_FOCUS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_BANNER_TEXT);

	app->InternalAppFlags &= ~GUIAPP_BYPASS_RESTRICT;

#ifdef DEBUG_PRESETDLG
	printf("GuiMsgBox succeeds.\r\n");
#endif

	return 0;
}

static int32_t handle_msgbox_msg(register GUIAPPHANDLE app, register int32_t response)
{
	register GUIWINHANDLE	win;
	register uint32_t			cmd;

	win = app->BlockingWin;
	cmd = app->Shared.Command;
	app->Shared.Command |= GUIMSG_TYPE_MSGBOX;

	// Ignore all errors
	if (!response)
	{
		// Are we doing a timed error msg?
		if (cmd == (GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_TIMER_TICK))
		{
			if (app->MsgBoxTime)
			{
				// If the last tick, close this dialog and return TIMEOUT to app
				if (!(--app->MsgBoxTime))
				{
					#ifdef DEBUG_PRESETDLG
					printf("GuiMsgBox time-out reached. Reporting GUIERR_TIMEOUT to app\r\n");
					#endif
					response = GUIERR_TIMEOUT;
					goto out;
				}

				// Otherwise flag a Custom redraw
				SUBMIT_UPDATE(app, win, GUIWFLAG_DRAW_CUSTOM, "handle_msgbox_msg timer");
			}

			goto ignore;
		}

		// Not for me?
		if (win != app->Shared.Window)
		{
			// Return only WINDOW DRAW and SIGNAL events to app
			if (GuiMsgIsDrawWin(cmd) || cmd == (GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_SIGNAL))
			{
				#ifdef DEBUG_PRESETDLG
				printf("GuiMsgBox is allowing another window to receive %s\r\n",
					cmd == (GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_SIGNAL) ? "SIGNAL" : "WINDOW_DRAW");
				#endif

				goto ret;
			}

			#ifdef DEBUG_PRESETDLG
			printf("GuiMsgBox blocked another window from receiving ");
			debug_guimsg_cmd(app);
			printf(".\r\n");
			#endif

			goto ignore;
		}

		// One of our preset btns? Close this dialog, return GUIERR_DONE to app and Btn # in GUIAPP->SelectedSubCtl
		if (GuiMsgIsPresetClick(cmd))
		{
			#ifdef DEBUG_PRESETDLG
			printf("GuiMsgBox reporting GUIERR_DONE to app. Button = ");
			debug_btn_name(app->Shared.SelectedSubCtl);
			printf(".\r\n");
			#endif

			response = GUIERR_DONE;
			goto out;
		}

		switch (GuiMsgAction(cmd))
		{
			case GUIMSG_ACTION_WINDOW_DRAW:
			{
				// ============================ Draw ProgressBar if timeout set
				if (app->MsgBoxTime && (win->DrawFlags & (GUIWFLAG_DRAW_CUSTOM|GUIWFLAG_DRAW_BACKGROUND)))
				{
					register uint16_t    width, x, y, space, leftedge;
					unsigned char        cnt, i;

					width = getMetric(app, GUIMETRIC_CHECKBOX);
					space = getMetric(app, GUIMETRIC_XSPACE);
					x = win->WinPos.Width;
					if (x > width)
					{
						y = (width * 5) + (space * 4);
						if (y > x) y = x;
						leftedge = (x - y) / 2;
						x -= leftedge;
						y = win->BannerArea.Bottom + getMetric(app, GUIMETRIC_LINEHEIGHT|GUIMETRIC_PRESET_YSPACE);
						i = app->MsgBoxTime > 5 ? 5 : app->MsgBoxTime;
						cnt = i - (app->MsgBoxTime % i);

						setColor(win, GUICOLOR_RED);
						do
						{
							if (--cnt == 0) setColor(win, GUICOLOR_ORANGE);
							x -= width;
							cairo_rectangle(win->CairoGraphics, x, y, width, width);
							cairo_fill(win->CairoGraphics);
							x -= space;
						} while (x >= leftedge + width && --i);
					}
				}

				winDraw(app, win);
				break;
			}

			case GUIMSG_ACTION_WINDOW_CLOSE:
			{
				response = GUIERR_QUIT;
				#ifdef DEBUG_PRESETDLG
				printf("GuiMsgBox reporting dlg close to app.\r\n");
				#endif
out:			close_win(app, win);
				goto ret;
			}

			#ifdef DEBUG_PRESETDLG
			default:
				printf("GuiMsgBox silently handled ");
				debug_guimsg_cmd(app);
				printf(".\r\n");
			#endif
		}
	}

	#ifdef DEBUG_PRESETDLG
	else
	{
		printf("GuiMsgBox silently handled ");
		debug_guimsg_err(app, response);
		printf(".\r\n");
	}
	#endif

ignore:
	response = GUIERR_IGNORE;
ret:
	return response;
}





static uint16_t get_ctl_xspan(GUIAPPHANDLE app, register GUICTL * ctl, GUIPOINT * pt)
{
	register uint16_t		left, right;
	uint16_t					refX;

	left = -1;
	right = 0;
	refX = pt->X;

	do
	{
		register uint16_t	x;

		x = refX + ctl->X;

		// Check if this is a new left or right
		if (x < left) left = x;
		if (x + ctl->Width > right) right = x + ctl->Width;

		// NOTE: If a group, its width/height encompasses all its child ctls.
		// So no need to go through all the ctls or subgroups

	} while (!(ctl->Flags & GUICFLAG_CENTER_OFF) && (ctl = ctl->Next));

	pt->X = left;
	pt->Y = right;

	return right -= left;
}




/****************** center_ctls() ****************
 * Centers ctls along the x axis in the window.
 */

static void center_ctls(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	GUIPOINT						pt;
	register uint16_t			left, right;
	register GUICTL *			ctlList;
	GUIBOX						box;

	// ======================================
	ctlList = win->Ctls;

	// Get the absolute X offset to the first ctl
	app->GroupStackIndex = 0;
	init_groupstack(app, &box);
group:
	while (ctlList)
	{
//		if (!(ctlList->Flags & GUICFLAG_HIDE))
		{
			if (ctlList->Flags & GUICFLAG_CENTER_ON) goto got_it;
			if (GuiCtlIsGroup(ctlList))
			{
				app->GroupStack[++app->GroupStackIndex].GroupCtl = (GUICTL_GROUPBOX *)ctlList;
				ctlList = ((GUICTL_GROUPBOX *)ctlList)->Child;
				goto group;
			}
		}
next:
		ctlList = ctlList->Next;
	}

	if (app->GroupStackIndex)
	{
		ctlList = (GUICTL *)app->GroupStack[app->GroupStackIndex--].GroupCtl;
		goto next;
	}
	return;

got_it:
	// ======================================
	// Get the total width of all ctls to be centered
	right = get_ctl_xspan(app, ctlList, &pt);

	// ==================================
	// Get how much padding to add on the left and right to center the ctls.
	// Then get the difference between the old padding and new padding
	{
	register int16_t		delta;

	left = pt.X;
	delta = app->GroupStackIndex ? app->GroupStack[app->GroupStackIndex].GroupCtl->Ctl.Width : win->WinPos.Width;
	if (delta <= right)
		delta = -left;
	else
		delta = ((delta - right) / 2) - left;

	// ==================================
	// Add padding to each ctl's X
	do
	{
		ctlList->X += delta;
	} while (!(ctlList->Flags & GUICFLAG_CENTER_OFF) && (ctlList = ctlList->Next));
	}

	if (ctlList) goto next;
}




/******************* ctlArrowsInit() ********************
 * Sets an ARROWS GUICTL->Value. Enables/disables the
 * up/down buttons, depending upon the new value (but
 * caller must GuiCtlUpdate using the return value).
 *
 * RETURNS: 0 if the ctl is already set to VAL. SEL_CHANGE
 * if the VAL is the same, but the arrows need redrawing.
 * VALUE_CHANGE if the VAL has changed.
 *
 * NOTE: If VAL is not in range, it's set to the high limit.
 */

static uint32_t ctlArrowsInit(register GUICTL_ARROWS * ctl, uint32_t val)
{
	register uint32_t    flags, orig;

	flags = GUICFLAG_DOWN_ARROW|GUICFLAG_UP_ARROW;
	if (!val) flags &= ~GUICFLAG_DOWN_ARROW;
	if (val >= ctl->Range.High - ctl->Range.Low)
	{
		flags &= ~GUICFLAG_UP_ARROW;
		val = ctl->Range.High - ctl->Range.Low;
	}

	orig = (ctl->Ctl.Flags & (GUICFLAG_UP_ARROW|GUICFLAG_DOWN_ARROW)) - flags;
	if (orig || ctl->Value != val)
	{
		ctl->Ctl.Flags = (ctl->Ctl.Flags & ~(GUICFLAG_UP_ARROW|GUICFLAG_DOWN_ARROW)) | flags;
		ctl->Value = val;
		orig = GUICFLAG_VALUE_CHANGE;
	}

	return orig;
}

/***************** getNewArrowsValue() ****************
 * Sets GUIAPP->ArrowsValue to the updated value of the
 * ctl, according to whether the up or down arrow was
 * clicked.
 *
 * direction = 0 for Up, 1 for down.
 *
 * RETURNS: -1 if the ctl is already at its max limit,
 * 0 if after the update the ctl would be at its limit
 * (ie this is its final update), or 1 if the ctl can
 * be updated without reaching its limit.
 *
 * NOTE: Sets GUIAPP->ArrowsValue to the new value only if in
 * range.
 */

static char getNewArrowsValue(GUIAPPHANDLE app, register GUICTL_ARROWS * ctl, unsigned char direction)
{
	register uint32_t    val;
	register char        result;

	result = 1;
	val = ctl->Value;
	if (direction)
	{
		if (!val)
		{
range:   result = -1;
			goto ret;
		}

		if (--val == 0)
limit:   result = 0;
	}
	else
	{
		register uint32_t upper;

		upper = ctl->Range.High - ctl->Range.Low;
		if (val >= upper) goto range;
		if (++val >= upper) goto limit;
	}
	app->Shared.ArrowsValue = val;
ret:
	return result;
}

static uint16_t get_pushbtn_width(GUIAPPHANDLE app, register GUICTL * ctl, register uint16_t widestLabel)
{
	register uint16_t    numOfLabels;

	// PUSH needs inner left/right spacing
	if (GuiCtlTypeIs(ctl, GUI_PUSH_TYPE))
		widestLabel += (getMetric(app, GUIMETRIC_XSPACE) * ((ctl->Flags & GUICFLAG_SMALLTEXT) ? 4 : 8));

	if (!(ctl->Flags & GUICFLAG_VERTICAL))
	{
		numOfLabels = ((GUICTL_PUSH *)ctl)->NumOfLabels;

		// Set total width of all ctls arranged horizontally (on the same line), with spacing
		widestLabel = (numOfLabels * widestLabel) + ((numOfLabels - 1) * getMetric(app, GUIMETRIC_XSPACE));
	}

	return widestLabel;
}

static const char * set_label_color(register GUIWINHANDLE win, register GUICTL * ctl, register const char * label, register unsigned char labelNum)
{
	register unsigned char  color;

	if ((color = *label) && color < 16 /* && color != '\n' */) label++; // If a color byte, use it
	else color = ctl->Color >> 4;
	if (!(ctl->Flags & GUICFLAG_NO_HIGHLIGHT) && ctl == win->CurrentCtl && win->CurrentSubCtl == labelNum) color = GUICOLOR_RED;
	setColor(win, color);
	return label;
}


/******************* sendToCmdFunc() ********************
 * Calls a ctl's CmdFunc, sending any of the commands below.
 *
 * GUIAPP->Command = Lib sets one of the GUICMD_xxx opcodes.
 * GUIAPP->SelectedCtl = Lib sets to the GUICTL ptr.
 * GUIAPP->Window = Lib sets the win containing the ctl.
 *
 * For GUICMD_RESIZE;
 * GUIAPP->Area = Lib sets this.
 * App should update the GUIAREA Bottom and/or Right.
 *
 * For GUICMD_DRAW
 * GUIAPP->Area = Lib sets this.
 * GUIAPP->DrawFlags = GUIWFLAG_DRAW_xxx values OR'ed.
 *
 * For GUICMD_GET_STR
 * GUIAPP->StrCount = Lib sets to the string number
 * it wants returned (where 0 is the first string).
 * GUIAPP->Buffer = Lib sets to point to a buffer where you
 * should copy the requested string. GUIAPP->BufferSize
 * indicates the size of Buffer. Alternately, instead of
 * copying your string, you can change Buffer to point to
 * your string. The lib will make its own copy.
 *
 * For GUICMD_GET_STR_WIDTH
 * GUIAPP->LongestString = Pixel width of widest string or...
 * GUIAPP->Buffer = Ptr to where to copy the widest string, or set
 * your own const ptr. Like GUICMD_GET_STR.
 * GUIAPP->BufferSize
 *
 * For GUICMD_GET_LABEL
 * GUIAPP->Buffer = Where to copy the string for any LABELBOX, or set
 * your own const ptr.
 * GUIAPP->BufferSize
 *
 * For GUICMD_GET_STR_COUNT
 * App must set GUIAPP->SelectedCtl's range. For ARROWS, app sets
 * GUICTL_ARROWS->Range.High. For all others, sets GUICTL->NumOfLabels.
 */

static int32_t sendToCmdFunc(register GUIAPPHANDLE app)
{
	register GUICTL *       ctl;
	register uint32_t			cmd;

	ctl = app->Shared.SelectedCtl;
	if (ctl->Label)	// CmdFunc too
	{
		register const char *   ptr;
		uint32_t 				   type;
		uint32_t						labelNum;

		type = GuiCtlType(ctl);

		cmd = app->Shared.Command;

		// Error-check StrCount
		if (cmd & (GUICMD_USES_STRCOUNT|GUICMD_USES_LABELCOUNT))
		{
			labelNum = 1;
			if (type == GUI_ARROWS_TYPE)
				labelNum = ((GUICTL_ARROWS *)ctl)->Range.High + 1;
			else if (type <= GUI_RADIO_TYPE)
				labelNum = ((GUICTL_RADIO *)ctl)->NumOfLabels;

			if ((cmd & GUICMD_USES_STRCOUNT) && app->Shared.StrCount >= labelNum) return GUIERR_VAL_LIMIT;
		}

		if (cmd & GUICMD_USES_BUFFER)
		{
			ptr = app->Shared.Buffer = &app->Shared.String[sizeof(uint32_t)];
			app->Shared.BufferSize = 80;
			app->Shared.String[sizeof(uint32_t)] = 0;
		}

		if (ctl->Flags & GUICFLAG_CMD_FUNC)
		{
			int32_t	err;

			if ((err = (ctl->CmdFunc)(app->Shared.Window->AppData, app))) return err;
		}

		else if (cmd & GUICMD_GET_LABEL)
		{
			// For PUSH/CHECK/RADIO/ARROWS, gets any LABELBOX's text.
			// Gets an EDIT's Label
			if (type > GUI_ARROWS_TYPE)
				app->Shared.Buffer = ctl->Label;
			else if (ctl->Flags & GUICFLAG_LABELBOX)
				goto copy;
		}

		else if (cmd & GUICMD_GET_STR)
		{
			labelNum = app->Shared.StrCount;
copy:		ptr = ctl->Label;
			while (ptr[0] && labelNum--)
			{
				while (*ptr++);
			}
			app->Shared.Buffer = ptr;
		}

		if (!(cmd & GUICMD_USES_BUFFER) || ((ptr = app->Shared.Buffer) && *ptr)) return 0;
	}

	return GUIERR_IGNORE;
}











static void final_ctl_width(GUIAPPHANDLE app, GUICTL * ctl)
{
	register uint16_t		spacing;
//	register uint16_t		adjust;
	register uint16_t		width;
	register uint32_t		ctlflags;

	ctlflags = ctl->Flags;
//	adjust = (ctlflags & GUICFLAG_LABELBOX) ? getMetric(app, GUIMETRIC_2XBORDER) : 0;
//	width = ctl->Width - adjust;
	width = ctl->Width;

	switch (GuiCtlTypeF(ctlflags))
	{
		case GUI_PUSH_TYPE:
		{
			width = get_pushbtn_width(app, ctl, width);
			break;
		}

		case GUI_ARROWS_TYPE:
		{
			const char *	label;
			uint16_t			width2;

			// We need to account for Heading width
			if ((label = ((GUICTL_ARROWS *)ctl)->Heading))
			{
				GuiTextSetSmall(app, app->Shared.Window);
				width2 = GuiTextWidth(app, app->Shared.Window, label);
				GuiTextSetLarge(app, app->Shared.Window);
				if (width2 > width) width = width2;
			}

			// If no heading, then ARROWS are automatically displayed with 1 (not 2) line height
			// and small up/down arrows
			else
				ctlflags = GUICFLAG_SMALLTEXT;

			// Add the width of 2 arrows, plus space between
			width += (getMetric(app, (ctlflags & GUICFLAG_SMALLTEXT) ?
						GUIMETRIC_ARROWSMALL|GUIMETRIC_XSPACE : GUIMETRIC_ARROW|GUIMETRIC_XSPACE) * 2);

			break;
		}

		case GUI_CHECK_TYPE:
		case GUI_RADIO_TYPE:
		{
			// Add in width of the ctl box, plus spacing
			spacing = getMetric(app, GUIMETRIC_XBORDER|GUIMETRIC_CHECKBOX);

			if (!(ctlflags & GUICFLAG_VERTICAL))
			{
				width += (getMetric(app, GUIMETRIC_CHECKBETWEEN) * (((GUICTL_CHECK *)ctl)->NumOfLabels - 1));
				spacing *= ((GUICTL_CHECK *)ctl)->NumOfLabels;
			}

			width += spacing;
			break;
		}

//		default:
//			break;
	}

//	ctl->Width = width + adjust;
	ctl->Width = width;
}

static int32_t upd_ctl_info(register GUIAPPHANDLE app, register GUICTL * ctl)
{
	register const char *	ptr;
	register uint16_t			width;

	// Are we waiting for a response to our GET_STR_COUNT?
	if (app->Shared.Command & GUICMD_GET_STR_COUNT)
	{
		register uint32_t		count;

		// Yes. Did the app respond? If so, it should have set ARROWS->Range.High or
		// PUSH/CHECK/RADIO->NumOfLabels to how many strings there are
		if (GuiCtlType(ctl) == GUI_ARROWS_TYPE)
			count = ((GUICTL_ARROWS *)ctl)->Range.High;
		else
			count = ((GUICTL_RADIO *)ctl)->NumOfLabels;

		if (!(app->Postpone.Action = count))
		{
			// No reponse. We'll have to ask for each string, and count them
			app->Postpone.Action = -1;		// Keep querying until app's CmdFunc returns no more
		}

		// If we've got both our count, and width, we're done
		else if (ctl->Width)
			goto done;
	}

	// PUSH/CHECK/RADIO have a max limit of 8 subctls
	if (GuiCtlType(ctl) <= GUI_RADIO_TYPE && app->Postpone.RunningCount >= 8) return GUIERR_VAL_LIMIT;

	ptr = app->Shared.Buffer;

	// If we're asking for GET_STR, then we're in the process of querying
	// each individual str, to calc the longest string and/or the number of
	// strings
	if (app->Shared.Command & GUICMD_GET_STR)
	{
		// Did the ctl actually give us a string?
		if (!ptr[0])
		{
			// No. If we got at least 1 previously, then the app is signaling
			// us there are no more, and we're done. Otherwise, this is an app bug
			if (app->Postpone.RunningCount) goto done;
			return GUIERR_NO_STRWIDTH;
		}

		// Count this string
		app->Postpone.RunningCount++;
	}

	// Are we still calculating the width?
	if (!ctl->Width)
	{
		// Yes. Is this the ctl's CmdFunc response to our GET_STR_WIDTH? If the ctl responded,
		// then it should have either set GUIAPP->LongestWidth to the desired pixel width,
		// or placed a ptr/copy of the longest str in GUIAPP->Buffer. If it did neither,
		// (LongestWidth=0 and Buffer="") then it didn't respond
		if (app->Shared.Command & GUICMD_GET_STR_WIDTH)
		{
			// Let's see if the app responded. Did he calc the width for us?
			if (!(width = app->Shared.LongestWidth) && (ctl->Flags & GUICFLAG_CMD_FUNC))
			{
				// No. Did he provide a copy/ptr to the str?
				// If no CmdFunc, then all we have is a ptr to the first label string. Its length
				// hasn't yet been determined
				if (ptr[0])
				{
					// Yep. Run it through GuiTextWidth. Actually since a PUSH label
					// can span 2 lines, let draw_btn_text() measure the width for PUSH. It
					// won't actually draw at this time (no DRAW_ALLOWED)
					if (GuiCtlType(ctl))
						width = GuiTextWidth(app, app->Shared.Window, ptr);
					else
						width = draw_btn_text(app, 0, ctl->Flags);
				}
			}

			// Did we REALLY get a valid width?
			if (!width)
			{
				if (GuiCtlIsGroupF(ctl->Flags)) return GUIERR_IGNORE;

				// Nope. We need to determine the width another way
				width = alt_width_calc(app, ctl);
			}

#ifdef DEBUG_CTLSCALE
			if (width)
			{
				if (ptr && ptr[0])
					printf("%s width = %u\r\n", ptr, width);
			}
#endif

			// Have we resolved both the count and width?
			goto resolve;
		}

		// Process the CmdFunc response to our GET_STR
//		if (app->Shared.Command & GUICMD_GET_STR)
//		{
		while (*ptr && *ptr <= ' ') ptr++;

		if (GuiCtlType(ctl))
		{
			// For PUSH/CHECK/RADIO/ARROWS, we have to process this str,
			// and keep asking for the rest of them
			width = GuiTextWidth(app, app->Shared.Window, ptr);
			if (GuiCtlType(ctl) < GUI_ARROWS_TYPE) goto vert;
			if (GuiCtlType(ctl) == GUI_ARROWS_TYPE) goto expand;

			// If not PUSH/CHECK/RADIO/ARROWS, then there is only
			// 1 value string. Now that we've got it, we're done
resolve:	if ((ctl->Width = width) && app->Postpone.Action != -1) goto done;
		}
		else
		{
			// A blank space indicates an omitted subctl (ie, the app wants some blank space)
			if (ptr[0] != ' ')
				width = draw_btn_text(app, 0, ctl->Flags);
			else
				width = app->Shared.LongestWidth;

vert:		if (GuiCtlType(ctl) && !(ctl->Flags & GUICFLAG_VERTICAL))
				app->Shared.LongestWidth += width;
			else
expand:		if (width > app->Shared.LongestWidth) app->Shared.LongestWidth = width;
#ifdef DEBUG_CTLSCALE
			if (width)
			{

				if (ptr && ptr[0])
					printf("%s width = %u\r\n", ptr, width);
				else
					printf("%s width = %u\r\n", ptr, width);
			}
#endif
		}
//		}
	}

	app->Shared.Command = GUICMD_GET_STR;
	app->Shared.StrCount = app->Postpone.RunningCount;

	if (app->Postpone.RunningCount >= app->Postpone.Action)
done:	app->Shared.Command = 0;

	return 0;
}

static uint16_t alt_width_calc(register GUIAPPHANDLE app, register GUICTL * ctl)
{
	register uint16_t		width;
	register uint32_t		ctlflags;

	width = 0;

	ctlflags = ctl->Flags;

	// ARROWS/PUSH ctl can display either a choice of text "labels" or a numeric value (NOSTRINGS).
	// If NOSTRINGS option, get the width by measuring the width of the largest numeric value
	if (GuiCtlTypeF(ctlflags) <= GUI_ARROWS_TYPE && (ctlflags & GUICFLAG_NOSTRINGS))
	{
		register int32_t	val;
		register char *	ptr;

		switch (GuiCtlTypeF(ctlflags))
		{
			case GUI_ARROWS_TYPE:
				val = (int32_t)((GUICTL_ARROWS *)ctl)->Range.High + (int32_t)((GUICTL_ARROWS *)ctl)->Range.Low;
				goto num;
			case GUI_PUSH_TYPE:
				val = (int32_t)((GUICTL_PUSH *)ctl)->NumOfLabels + (int32_t)ctl->IdNumber;
num:			app->Shared.Buffer = ptr = &app->Shared.String[sizeof(int32_t)];
				sprintf(ptr, "%d", val);
				width = GuiTextWidth(app, app->Shared.Window, ptr);
		}
	}

	// For EDIT ctl, use the MaxChars value
	else if (GuiCtlTypeF(ctlflags) == GUI_EDIT_TYPE)
	{
		width = (uint16_t)app->GuiFont.CharWidth;

		// If size is growable, just start off with one space
		if (!(ctlflags & GUICFLAG_X_EXPAND))
		{
			// Width = Max character limit * CharWidth
			width *= (uint16_t)(((GUICTL_EDIT *)ctl)->MaxChars);
		}
	}

	return width;
}


/*************** get_ctl_info() **************
 * Counts the # of sub-ctls in PUSH/CHECK/RADIO
 * ctl, or the # of strings (high/low range) in ARROWS.
 *
 * Also sets the ctl's width if not already set.
 */

static int32_t get_ctl_info(register GUIAPPHANDLE app, register GUICTL * ctl)
{
	register uint32_t			ctlflags;
	register const char *	ptr;
	int32_t						err;
	uint32_t						cmdCopy;

	ctlflags = ctl->Flags;
	err = 0;

	// Make sure there's either a CmdFunc or string. If no GUICFLAG_CMDFUNC, GUICTL->Label is
	// a ptr to a buffer containing all the labels/values, each separated by a nul char. If
	// LABELBOX, then the last str is the groupbox label. Finally the buffer ends with an extra
	// nul char if the app didn't provide a non-zero count of strings
	if (!(ptr = ctl->Label))
	{
		if (GuiCtlIsGroupF(ctlflags)) goto out;
		if ((ctl->Width = alt_width_calc(app, ctl))) goto final;
		return GUIERR_BADPTR;
	}

	// If a ctl displays any text labels, then it must tell us how wide to draw the ctl in order to
	// fully show the longest string. If it didn't do that by setting GUICTL->Width, then we'll
	// try sending its CmdFunc a GET_STR_WIDTH first. If it doesn't respond, we'll then have to ask
	// for each string, one at a time (GET_STR) and measure each string to determine the longest. Of
	// course if the ctl doesn't have a CmdFunc, then it had better have supplied a buffer containing all
	// the text labels, each separated by a nul char. And it also needs to either respond to a
	// GET_STR_COUNT we send the ctl's CmdFunc (to tell us how many "sub-strings" are in that buffer),
	// or by putting one final, extra nul char at the buffer end. One caveat: ARROWS can alternately
	// display a numeric value (GUICFLAG_NOSTRINGS) instead of a set of strings. If NOSTRINGS, and the
	// ctl has no CmdFunc, the way we determine how wide to draw the ctl is by converting the highest
	// numeric value to a string, and measuring the latter

	cmdCopy = app->Shared.Command;	// temp save
	app->Shared.LongestWidth = app->Postpone.RunningCount = 0;
	do
	{
		if (!(ctlflags & GUICFLAG_CMD_FUNC))
		{
			// Add this string into the width calc. Exception:
			// If LABELBOX, check if this is the last label. If so, it's
			// the group label, so don't factor it into the ctl width
			#pragma GCC diagnostic push
			#pragma GCC diagnostic ignored "-Wpointer-sign"
			app->Shared.Buffer = GUI_NULPTR;
			#pragma GCC diagnostic pop
			if (app->Shared.Command & GUICMD_GET_STR)
			{
				app->Shared.Buffer = ptr;
				if (!ptr[0]) break;
				while (*ptr++);
				if ((ctlflags & GUICFLAG_LABELBOX) && !ptr[0]) break;
			}
		}
		else
		{
			// The first time we do this loop, ask the ctl's CmdFunc to specifically return
			// the info we need. If we need the width (GET_STR_WIDTH), ask it for longest
			// string -- either its pixel width (in GUIAPP->LongestWidth), or a pointer to
			// the string (in GUIAPP->Buffer) or copy (in GUIAPP->String[]) so that we can
			// measure its width ourselves).
			//
			// If we need a string count (GET_STR_COUNT), ask to return that in GUIAPP->NumOfLabels
			// or Range.High.
			//
			// On subsequent loops, we ask only for another string (GET_STR)
			app->Shared.BufferSize = 80;
			app->Shared.Buffer = &app->Shared.String[sizeof(uint32_t)];
			app->Shared.String[sizeof(uint32_t)] = 0;
			app->Shared.SelectedCtl = ctl;
			// NOTE: App should not return any LABELBOX label for GET_STR
			if ((err = (ctl->CmdFunc)(app->Shared.Window->AppData, app))) break;
		}

		// Process the response, and check if we got all the info we need
	} while (!(err = upd_ctl_info(app, ctl)) && app->Shared.Command);

	// Finalize the width and count
	if (!err)
	{
		if (GuiCtlHasNumOfLabelsF(ctlflags))
		{
			if (!((GUICTL_CHECK *)ctl)->NumOfLabels)
			{
				((GUICTL_CHECK *)ctl)->NumOfLabels = (unsigned char)app->Postpone.RunningCount;
				#ifdef DEBUG_CTLSCALE
				goto dmsg;
				#endif
			}
		}
		else if (GuiCtlTypeF(ctlflags) == GUI_ARROWS_TYPE && !((GUICTL_ARROWS *)ctl)->Range.High)
		{
			if (app->Postpone.RunningCount > 1) app->Postpone.RunningCount--;
			((GUICTL_ARROWS *)ctl)->Range.High = app->Postpone.RunningCount;
			#ifdef DEBUG_CTLSCALE
dmsg:
			sprintf(ctl_error(app, ctl), "%s successfully set to %u\r\n", GuiCtlHasNumOfLabelsF(ctlflags) ? "NumOfLabels" : "Range.High",
						app->Postpone.RunningCount);
			printf(app->Shared.String);
			#endif
		}

		if (cmdCopy & (GUICMD_GET_STR_WIDTH|GUICMD_GET_STR))
		{
			if (!ctl->Width) ctl->Width = app->Shared.LongestWidth;
final:
#ifdef DEBUG_CTLSCALE
			sprintf(ctl_error(app, ctl), "successfully set width to %u\r\n", ctl->Width);
			printf(app->Shared.String);
#endif
			final_ctl_width(app, ctl);
		}
	}

	if (GuiCtlIsGroupF(ctlflags) && err == GUIERR_IGNORE) err = 0;

out:
	return err;
}

static uint16_t arrows_size(register GUIAPPHANDLE app, register uint32_t ctlflags)
{
	return (GuiCtlTypeF(ctlflags) >= GUI_LIST_TYPE && (GuiCtlTypeF(ctlflags) < GUI_AREA_TYPE || (ctlflags & GUICFLAG_HAS_ARROWS)) ?
		getMetric(app, GUIMETRIC_ARROWSMALL) : 0);
}

/******************* ctlCalcWidth() ********************
 * Calculates width of the GUICTL.
 *
 * GUIAPP->Window
 * GUIAPP->SelectedCtl
 *
 * RETURN: 0 if success, or GUIERR_xxx.
 *
 * Uses GUIAPP buffer.
 */

static int32_t ctlCalcWidth(GUIAPPHANDLE app)
{
	register GUICTL *       ctl;
	register uint32_t       ctlflags;

	ctl = app->Shared.SelectedCtl;
	ctlflags = ctl->Flags;

	// Check if the app has pre-declared a particular width
	// for drawing this ctl (when the app was compiled), or wants
	// to calculate it right now on-the-fly.

	// Did the app pre-declare a width for the ctl? If positive, this
	// represents an absolute number of pixels, negative = # of chars
	if (ctl->XSpan)	// Width
	{
		app->Shared.Command = 0;

		if (ctl->XSpan < 0) ctl->Width = (uint16_t)(-ctl->XSpan) * app->GuiFont.CharWidth;
	}

	// If ctl's width not specified (0), we need to calc it, or get it from ctl's CmdFunc.
	else
	{
		if (GuiCtlTypeF(ctlflags) >= GUI_LIST_TYPE)
		{
			// If a resizeable ctl, ask it for its MIN width. A ctl is inherently sizeable if
			// its initial width = 0, except for GROUPBOX which must have its X_EXPAND flag
			// explicitly set
			if ((ctlflags & GUICFLAG_X_EXPAND) || GuiCtlTypeF(ctlflags) != GUI_GROUPBOX_TYPE)
			{
				app->Shared.Command = GUICMD_GET_MIN_WIDTH;
				if (!sendToCmdFunc(app))
				{
					register uint16_t	width;

					// Allow for width of 2 small arrows
					width = arrows_size(app, ctlflags);
					if (ctl->Width < width) ctl->Width = width;

					ctl->Flags |= GUICFLAG_X_EXPAND;

					// Indicate win has resizeable ctls so we process size events
					app->Shared.Window->InternalFlags |= GUIWFLAG_HAS_SIZEABLE;
				}
			}
		}

		app->Shared.Command = GUICMD_GET_STR_WIDTH;
	}

	if (GuiCtlTypeF(ctlflags) < GUI_LIST_TYPE)
	{
		// For ARROWS/PUSH/CHECK/RADIO, check if the app has pre-declared how
		// many sub-ctl labels, or value choices, the ctl offers.
		// Most ctls have only one str/label/value/whatever. Assume that
		app->Postpone.Action = 1;
		if (GuiCtlTypeF(ctlflags) <= GUI_ARROWS_TYPE)
		{
			// ARROWS has multiple valuestrings (range). But did the app not specify how many? (a 0 range)
			if (GuiCtlTypeIsF(ctlflags, GUI_ARROWS_TYPE))
				app->Postpone.Action = ((GUICTL_ARROWS *)ctl)->Range.High;

			// PUSH/RADIO/CHECK have multiple subctls (labels)
			else
			{
				app->Postpone.Action = ((GUICTL_RADIO *)ctl)->NumOfLabels;

				// If RADIO/CHECK arranged in one row, then we must go through all sub labels to add
				// their unique widths. So don't bother asking for GUICMD_GET_STR_WIDTH because it
				// can't apply to all strings. Instead, ask for each string individually
				if (GuiCtlTypeF(ctlflags) && !(ctlflags & GUICFLAG_VERTICAL)) app->Shared.Command = GUICMD_GET_STR;
			}

			// Do we need to count the items? Try a GET_STR_COUNT first
			if (!app->Postpone.Action) app->Shared.Command |= GUICMD_GET_STR_COUNT;
		}

		// If no pre-declarations, the GUIAPPHANDLE is setup to find
		// the needed missing info (typically by calling the ctl's CmdFunc
		// function, which we do later).

		// Did the app provide all the info?
		if (app->Shared.Command)
		{
			int32_t		err;

			// No. Fetch the info
			if ((err = get_ctl_info(app, ctl))) return err;
		}
	}

	return 0;
}

static const char CtlNames[] = {4,'P','U','S','H',
5,'C','H','E','C','K',
5,'R','A','D','I','O',
6,'A','R','R','O','W','S',
4,'E','D','I','T',
4,'L','I','S','T',
3,'D','O','C',
4,'A','R','E','A',
5,'G','R','O','U','P',
6,'N','U','M','P','A','D',
0};

static const char LabelCtlName[] = {5,'L','A','B','E','L'};

static const char * getGuiCtlType(register GUICTL * ctl)
{
	register char *   		str;
	register unsigned char	id;

	if (!(id = GuiCtlType(ctl)) && (ctl->Flags & GUICFLAG_NO_FOCUS))
		return &LabelCtlName[0];

	str = (char *)&CtlNames[0];
	while (id-- && str[0])
	{
		str += (*str + 1);
	}

	return ++str;
}

static char * ctl_error(register GUIAPPHANDLE app, register GUICTL * ctl)
{
	register const char *   from;
	register char *   to;

	to = &app->Shared.String[0];
	from = getGuiCtlType(ctl);
	memcpy(to, from, from[-1]);
	if ((ctl->Flags & (GUICFLAG_CMD_FUNC|GUICTL_ENUM_MASK)) == GUI_GROUPBOX_TYPE)
	{
		return to + sprintf(to + from[-1], " \"%s\" ID %u ", ctl->Label, ctl->IdNumber) + from[-1];
	}
	return to + sprintf(to + from[-1], " ID %u ", ctl->IdNumber) + from[-1];
}






static void initCtlVals(GUIAPPHANDLE app, register GUICTL * ctl)
{
	switch (GuiCtlType(ctl))
	{
		case GUI_ARROWS_TYPE:
			// Init the arrows state based upon initial value and lower/upper limits
			ctlArrowsInit((GUICTL_ARROWS *)ctl, ((GUICTL_ARROWS *)ctl)->Value);
			break;

		case GUI_LIST_TYPE:
			//	Set line height depending upon SMALLTEXT flag
			if (app->GuiFont.CharWidth)
				((GUICTL_LIST *)ctl)->List.LineHeight = (ctl->Flags & GUICFLAG_SMALLTEXT) ? app->GuiFont.SmallHeight : app->GuiFont.Height;
			else
				((GUICTL_LIST *)ctl)->List.LineHeight = app->Shared.FontSize;
			// No item selected
			((GUICTL_LIST *)ctl)->List.TempItemNum = ((GUICTL_LIST *)ctl)->List.CurrItemNum = -1;
			break;

		case GUI_EDIT_TYPE:
		{
			const char *	ptr;

			// Update the hash, and clear its changed state
			if (!(ptr = ((GUICTL_EDIT *)ctl)->Buffer)) ptr = (char *)GUI_NULPTR;
			((GUICTL_EDIT *)ctl)->Hash = GuiTextHash(ptr);
			((GUICTL_EDIT *)ctl)->StartCursorPos = ((GUICTL_EDIT *)ctl)->CursorPos = 0;
			ctl->Flags &= ~GUICFLAG_HAS_CHANGED;
		}
	}
}

/****************** scale_abs_ctls() *****************
 * Converts all ctls from absolute XY to relative.
 *
 * ctl = TopMost ctl in list.
 */

static void scale_abs_ctls(register GUIAPPHANDLE app)
{
	register GUICTL *				ctl;

	ctl = app->Grab.Ctl;
	app->GroupStackIndex = 0;
	app->GroupStack[0].ParentCurrRight = app->GroupStack[0].ParentCurrBottom = 0;
next:
	while (ctl)
	{
		ctl->Flags &= ~(GUICFLAG_RESERVED|GUICFLAG_RESERVED2|GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE);

		// If a GROUPBOX, make sure all its children are resolved
		if (GuiCtlIsGroup(ctl))
		{
			app->GroupStack[++app->GroupStackIndex].GroupCtl = (GUICTL_GROUPBOX *)ctl;
			app->GroupStack[app->GroupStackIndex].ParentCurrRight = ctl->X;
			app->GroupStack[app->GroupStackIndex].ParentCurrBottom = ctl->Y;
			ctl = ((GUICTL_GROUPBOX *)ctl)->Child;
			goto next;
		}

		// Don't count scroll arrows as part of ctl area
		ctl->Height -= arrows_size(app, ctl->Flags);

resume:
		ctl->X -= app->GroupStack[app->GroupStackIndex].ParentCurrRight;
		ctl->Y -= app->GroupStack[app->GroupStackIndex].ParentCurrBottom;
		ctl = ctl->Next;
	}

	if (app->GroupStackIndex)
	{
		ctl = (GUICTL *)app->GroupStack[app->GroupStackIndex--].GroupCtl;
		goto resume;
	}
}

static uint16_t test_lbox_width(register GUIAPPHANDLE app, register GUICTL * ctl)
{
	register uint16_t   width;

	width = ctl->Width;
	if (ctl->Flags & GUICFLAG_LABELBOX || GuiCtlIsGroup(ctl))
	{
		// Send the ctl's CmdFunc a GET_LABEL, or if no CmdFunc, look for the
		// last string in the ctl's buffer
		app->Shared.Command = GUICMD_GET_LABEL;
		app->Shared.SelectedCtl = ctl;
		if (!sendToCmdFunc(app))
		{
			register uint16_t       size;

			size = group_label_width(app, app->Shared.Window->CairoGraphics);
			app->Shared.Window->InternalFlags |= GUIWFLAG_SMALLTEXT;
			set_ctl_font(app, ctl->Flags);
			if (width < size) width = size;
		}
	}

	return width;
}

/********************* GuiCtlScale() ********************
 * Positions/sizes the ctls based on font size.
 *
 * GUIAPP->Window =			GUIWIN for window containing ctls.
 * GUIAPP->SelectedCtl =	Ptr to base of GUICTL linked list to be
 * 								scaled.
 * GUIAPP->CreateFlags =	GUISCALE_xxx flags bitmask.
 *
 * note: Uses GUIAPP'S String[] buffer. Any ctl's CmdFunc() must
 * not use it (directly).
 */

int32_t GuiCtlScale(GUIAPPHANDLE app)
{
	GUIWINHANDLE               win;
	register GUICTL *          ctl;
	unsigned char					createFlags;

	if (!(win = app->Shared.Window) || !win->CairoGraphics)
	{
		strcpy(app->Shared.String, "Window must be opened.");
		return GUIERR_WINDOW;
	}

	if (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
	{
		strcpy(app->Shared.String, "Can't scale controls during draw.");
		return GUIERR_NOT_ON_DRAW;
	}

	// Ignore previous min setting?
	createFlags = app->Shared.CreateFlags;
	if (app->Shared.CreateFlags & GUICREATE_CALC_SIZE) win->Minimum.Width = win->Minimum.Height = 0;

	// Use Grab.Ctl to temporarily hold the ctl list, so we always have
	// access to the full list
	ctl = app->Grab.Ctl = app->Shared.SelectedCtl;

	{
	register uint32_t		ctlflags;
	GUIBOX					level;

	win->ResolveCnt = 0;

	// Each group has its own linked list of GUICTLs that appear inside
	// it. So the GUICTLs from each group are separated from the GUICTLs
	// of other groups (even though the entire linked list of groups all
	// display seamlessly on the computer screen as one entity).
	//
	// The initial (top) level is implicitly a group (which encompasses
	// everything). But there's no GUICTL_GROUPBOX for it
	app->GroupParseFlags = GROUPFLAG_ABS;
	init_groupstack(app, &level);

nextGroup:
	while (ctl)
	{
		register unsigned char     type;

		app->Shared.SelectedCtl = ctl;
		ctl->Flags &= ~(GUICFLAG_RESERVED|GUICFLAG_RESERVED2|GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE);
		ctlflags = ctl->Flags;
		type = GuiCtlTypeF(ctlflags);

		// If drawing colors aren't set yet (ie, Color=0),
		// then set this ctl to use default colors based
		// upon its ctl type (GUI_xxx)
		if (!ctl->Color) ctl->Color = DefColors[type];

		if (ctlflags & GUICFLAG_CENTER_ON) win->InternalFlags |= GUIWFLAG_HAS_CENTERED;

		// A preset NUMPAD? If so, it has a predetermined width/height.
		// The GUICTLs we'll later insert into it have already been scaled/initialized
		if (type == GUI_NUMPAD_TYPE)
			ctl->Width = get_numpad_grpsize(app);
		else
		{
			// Set NO_FOCUS flag for GROUPBOX ctls
			if (type == GUI_GROUPBOX_TYPE) ctl->Flags |= GUICFLAG_NO_FOCUS;

			// Remove LABEL_BOX for all except for PUSH/CHECK/RADIO/ARROWS
			if (type > GUI_ARROWS_TYPE) ctl->Flags &= ~GUICFLAG_LABELBOX;

			// Align width and/or height to another ctl?
			if ((ctl->AlignIdWidth & 0xFF00) == GUICTL_ALIGN)
			{
				ctlflags |= GUICFLAG_RESERVED;

				// Keep a count of references we need to resolve
				win->ResolveCnt++;
			}
			if ((ctl->AlignIdHeight & 0xFF00) == GUICTL_ALIGN)
			{
				ctlflags |= GUICFLAG_SEL_CHANGE;
				win->ResolveCnt++;
			}

			// Flag if width/height must be resolved later for this ctl
			ctl->Flags |= ctlflags;

			{
			uint16_t		textHeight;

			textHeight = set_ctl_font(app, ctlflags);

			// ====================
			// Set width/height. For a group box, if the app doesn't specify
			// a particular width and/or height, we'll calculate it after we
			// scale all the ctls (and subgroups) inside it
			// ====================

			// EDIT needs its label's width gotten first. Although this isn't considered a clickable area
			// of the ctl, we need to consider it when arranging the position/spacing
			if (type == GUI_EDIT_TYPE)
			{
				register int16_t	labelWidth;

				if (!(labelWidth = ((GUICTL_EDIT *)ctl)->LabelWidth))
				{
					app->Shared.Command = GUICMD_GET_LABEL;
					if (!sendToCmdFunc(app))
						labelWidth = draw_btn_text(app, 0, ctlflags | GUICFLAG_SMALLTEXT) + getMetric(app, GUIMETRIC_XBORDER);
				}
				else if (labelWidth < 0)
					labelWidth = -labelWidth * app->GuiFont.CharWidth;

				((GUICTL_EDIT *)ctl)->LabelWidth = labelWidth;
			}

			// ================ WIDTH ====================
			if (!(ctlflags & GUICFLAG_RESERVED) && (app->Shared.SystemErrno = ctlCalcWidth(app)))
			{
				sprintf(ctl_error(app, ctl), " caused GUIERR # %d.", app->Shared.SystemErrno);
				goto retErr;
			}

			// ================ HEIGHT ====================
			if (!(ctlflags & GUICFLAG_SEL_CHANGE))
			{
				if (type >= GUI_LIST_TYPE)
				{
					// Get default height from YSpan. (Will be 0 for resizeable ctl)
					// If positive, this represents an absolute number of pixels, negative = # of lines
					if (ctl->YSpan > 0)
					{
						// DOC/LIST need the height rounded to a number of lines
						if (type < GUI_AREA_TYPE) ctl->Height = (ctl->Height / textHeight) * textHeight;	// ctl->Height same as YSpan
					}
					else if (ctl->YSpan < 0)
						ctl->Height = (-ctl->YSpan - 1) * textHeight;
					if ((ctlflags & GUICFLAG_Y_EXPAND) || GuiCtlTypeF(ctlflags) != GUI_GROUPBOX_TYPE)
					{
						app->Shared.Command = GUICMD_GET_MIN_HEIGHT;
						if (!sendToCmdFunc(app))
						{
							ctl->Flags |= GUICFLAG_Y_EXPAND;
							app->Shared.Window->InternalFlags |= GUIWFLAG_HAS_SIZEABLE;
						}
					}

					ctl->Height += arrows_size(app, ctlflags);
				}
				else
					ctl->Height = guiCtlGetFullHeight(app, win, ctl);
			}
			}

			// If a subgroup, dive into it right now to set width/height of all its ctls (except
			// ones that reference another ctl)
			if (type == GUI_GROUPBOX_TYPE)
			{
				if (app->GroupStackIndex + 1 >= GROUPSTACKSIZE)
				{
					strcpy(&app->Shared.String[0], "Too many GROUPBOXs.");
					app->Shared.SystemErrno = GUIERR_TOOMANY_GRPS;
					goto retErr;
				}
				app->GroupStack[++app->GroupStackIndex].GroupCtl = (GUICTL_GROUPBOX *)ctl;
				ctl = ((GUICTL_GROUPBOX *)ctl)->Child;
				goto nextGroup;
			}
		}

		// Init ctl's value
		initCtlVals(app, ctl);

resumeParent:
		ctl = ctl->Next;
	}

	// We finished this group. Now do we need to resume some parent group?
	if (app->GroupStackIndex)
	{
		ctl = (GUICTL *)app->GroupStack[app->GroupStackIndex--].GroupCtl;

		// Resume processing parent group
		goto resumeParent;
	}
	}

	// ============== Resolve width/height ============
	// If any ctls need width/height resolved, do it now
	if (win->ResolveCnt)
	{
		register unsigned char	w_id, h_id;
		GUICTL_GROUPBOX **		stackPtr;

		w_id = h_id = 0;
		stackPtr = (GUICTL_GROUPBOX **)(&app->Shared.BinaryData[PATH_MAX]);
		ctl = app->Grab.Ctl;
		do
		{
			if (ctl->Flags & GUICFLAG_RESERVED) w_id = (unsigned char)ctl->AlignIdWidth;
			if (ctl->Flags & GUICFLAG_SEL_CHANGE) h_id = (unsigned char)ctl->AlignIdHeight;
			if (w_id | h_id)
			{
				register GUICTL *					match;
				register GUICTL_GROUPBOX **	list;

				list = (GUICTL_GROUPBOX **)(&app->Shared.BinaryData[0]);
				match = app->Grab.Ctl;
				do
				{
againRes:		if (w_id && w_id == match->IdNumber)
					{
						ctl->Flags &= ~GUICFLAG_RESERVED;
						ctl->Width = match->Width;
						w_id = 0;
						if (--win->ResolveCnt == 0) goto doneRes;
					}

					if (h_id && h_id == match->IdNumber)
					{
						if (GuiCtlTypeF(match->Flags) >= GUI_LIST_TYPE && GuiCtlTypeF(ctl->Flags) < GUI_LIST_TYPE)
						{
							app->Shared.SystemErrno = GUIERR_BADCTLTYPE;
							goto retErr;
						}

						ctl->Height = match->Height;
//						ctl->Flags &= ~GUICFLAG_SEL_CHANGE;
						h_id = 0;
						if (--win->ResolveCnt == 0) goto doneRes;
					}

					if (!(w_id | h_id)) goto nextres;

					if (GuiCtlIsGroup(match) && ((GUICTL_GROUPBOX *)match)->Child)
					{
						*list++ = (GUICTL_GROUPBOX *)match;
						match = ((GUICTL_GROUPBOX *)match)->Child;
						goto againRes;
					}
groupResWH:		;
				} while ((match = match->Next));

				// Still not resolved, see if there are more ctls in parent group
				// to be searched
				if (list > (GUICTL_GROUPBOX **)(&app->Shared.BinaryData[0]))
				{
					match = (GUICTL *)(*(--list));
					goto groupResWH;
				}

				sprintf(ctl_error(app, ctl), "has an unresolved %s reference to GUICTL %u", w_id ? "width" : "height", w_id ? w_id : h_id);
				app->Shared.SystemErrno = GUIERR_NOCTL;
retErr:		clearCtlFlags(app->Grab.Ctl, GUICFLAG_RESERVED|GUICFLAG_RESERVED2|GUICFLAG_SEL_CHANGE|GUICFLAG_VALUE_CHANGE);
				app->Shared.CreateFlags = createFlags;
				return app->Shared.SystemErrno;
			}
nextres:
			// If a GROUPBOX, make sure all its children are resolved
			if (GuiCtlIsGroup(ctl))
			{
				*(--stackPtr) = (GUICTL_GROUPBOX *)ctl;
				ctl = ((GUICTL_GROUPBOX *)ctl)->Child;
			}
			else
resume:		ctl = ctl->Next;
		} while (ctl);

		if (stackPtr < (GUICTL_GROUPBOX **)(&app->Shared.BinaryData[PATH_MAX]))
		{
			ctl = (GUICTL *)(*stackPtr++);
			goto resume;
		}
	}
doneRes:

	// ==========================================
	// Set X/Y positions for ctls, and size group boxes
	{
	register uint32_t          ctlflags;
	GUIBOX							level;
	GUIPOINT							allocatedArea;
	uint16_t							largestHeight;
	GUICTL *  						anchorCtl;
	GUICTL *  						previousCtl;
	uint16_t 						anchorX, anchorY, anchorHeight, extraWidth;

	ctl = app->Grab.Ctl;

	// Topmost level has an inherent margin of XBORDER and YBORDER
	app->GroupParseFlags = GROUPFLAG_ABS;
	init_groupstack(app, &level);
	allocatedArea.X = allocatedArea.Y = 0;

newGroup:
	// Initially a groupbox has no "previous" or "anchor" reference points
	previousCtl = anchorCtl = 0;
	anchorHeight = largestHeight = 0;

	// Anchor point now starts at the groupbox upper left margin. Group width/height
	// includes only the left and upper margins so far
	anchorX = level.X = level.Right;
	anchorY = level.Y = level.Bottom;

	// Adjust allocated area to cut off any free space above, and to the left, of
	// the groupbox's upper left margin
	if (allocatedArea.X < level.X) allocatedArea.X = level.X;
	if (allocatedArea.Y < level.Y) allocatedArea.Y = level.Y;

	while (ctl)
	{
		app->Shared.SelectedCtl = ctl;

		//ctl->Flags &= ~(GUICFLAG_RESERVED|GUICFLAG_RESERVED2);
		ctlflags = ctl->Flags;

		// Accomodate any LABELBOX width and height
		extraWidth = 0;
		if (ctlflags & GUICFLAG_LABELBOX)
		{
			ctl->Width += getMetric(app, GUIMETRIC_2XBORDER);
			ctl->Height += getMetric(app, GUIMETRIC_GRPTEXT|GUIMETRIC_YBORDER);
			extraWidth = test_lbox_width(app, ctl) - ctl->Width;
		}

		// X aligned to a preceding ctl?
		if ((ctl->AlignIdX & 0xFF00) == GUICTL_ALIGN)
		{
			register GUICTL * temp;

			// Search the list for that ctl, and get its X
			app->CtlIdNum = ctl->AlignIdX & 0xFF;
			if (!(temp = findReferenceCtl(app, app->Grab.Ctl)) || temp == ctl)
			{
cerr:			ctl_error(app, ctl);
				app->Shared.SystemErrno = GUIERR_NOCTL;
				goto retErr;
			}

			ctlflags |= GUICFLAG_RESERVED;
			ctl->X = temp->X;
		}

		// Repeat with Y
		if ((ctl->AlignIdY & 0xFF00) == GUICTL_ALIGN)
		{
			register GUICTL * temp;

			app->CtlIdNum = ctl->AlignIdY & 0xFF;
			if (!(temp = findReferenceCtl(app, app->Grab.Ctl)) || temp == ctl) goto cerr;
			ctlflags |= GUICFLAG_RESERVED2;
			ctl->Y = temp->Y;
		}

		// Note: We use lots of C unions, so be aware that
		// writing GUICTL->Y also overwrites GUICTL->LineNum

		// If there's no preceding ctl, then do one of the following:
		//
		// 1) If X and Y are both zero, then position the ctl at the upper
		//		left margin of the container groupbox (or window if topmost level).
		//
		// 2) If X is negative, then this is how many space characters of
		//		padding he wants in front of the ctl.
		//
		// 3) If Y is negative, then this an how much blank space to insert
		//		above the ctl.
		//
		// 4) If X and Y are both positive non-zero, then this is an absolute
		//		pixel offset from the upper left margin of the window
		//
		// NOTE: X and Y can both be negative.

		// If PREVIOUS ctl = 0, then we're handling the first ctl in a GROUPBOX (or the window)
		if (!previousCtl)
		{
			// If both X and Y are 0, then set it flush against the upper left margin
			// of its container
			ctl->X = level.X;
			ctl->Y = level.Y;

			// If app specified a negative X (XOffset) value, then this is how many
			// space characters of padding he wants in front of the ctl. If a positive
			// value, then this is an absolute pixel offset from the upper left corner
			// of window
			if (ctl->XOffset < 0)
				ctl->X += (-ctl->XOffset * getMetric(app, GUIMETRIC_CHARWIDTH));

			// If app specified a negative Y (LineNum) value, then this is how many
			// lines of padding he wants above the ctl
			if (ctl->LineNum < 0)
				ctl->Y += (-ctl->LineNum * getMetric(app, GUIMETRIC_YSPACE));

			// Otherwise, if X and Y both positive non-zero, then this is an absolute
			// pixel offset from the upper left margin of window

			// This now becomes the new anchor
		}

		// If X=-1 and Y=0, then the ctl is placed at the top of its container, and to the right of all other ctls in the
		// container
		else if (ctl->XOffset == -1 && !ctl->Y)
		{
			ctl->Y = level.Y;
			ctl->X = level.Right + getMetric(app, GUIMETRIC_XSPACE);
//			if (level.Right < allocatedArea.X && level.Bottom < allocatedArea.Y) ctl->X = allocatedArea.X;
		}

//		else if ((ctl->Flags & (GUICFLAG_OVERLAY|GUICTL_ENUM_MASK)) == (GUICFLAG_OVERLAY|GUI_GROUPBOX_TYPE))
//		{
//			ctl->X = level.X;
//			ctl->Y = level.Y;
//		}

		// If Y=-1 and X=0, then the ctl is placed at the lowest free area of its container, at the Left margin of its container
		else if (ctl->LineNum == -1 && !ctl->X)
		{
			ctl->X = level.X;
			ctl->Y = level.Bottom;
//			if (level.Right < allocatedArea.X && level.Bottom < allocatedArea.Y) ctl->Y = allocatedArea.Y;
yAdj:		ctl->Y += getMetric(app, GUIMETRIC_YSPACE);
		}

		// If X=-1 and Y=-1, then position this new ctl directly beneath PrevCtl
		else if (ctl->LineNum == -1 && ctl->XOffset == -1)
		{
			ctl->Y = previousCtl->Y + previousCtl->Height;
			ctl->X = previousCtl->X;
			previousCtl->Flags |= GUICFLAG_SEL_CHANGE;
			ctl->Flags |= GUICFLAG_SEL_CHANGE;
			goto yAdj;
		}

		// LineNum=0 means the same Y position as PREVIOUS ctl
		else if (!ctl->LineNum)
		{
			register uint16_t		padding;

			ctl->Y = previousCtl->Y;

			// X=0 means to the right of the previous ctl, with padding (ie, upon the same row as PREVIOUS)
			if (!ctl->X)
			{
				// Insert X padding between previous ctl. (XSPACE if NOPADDING flag, otherwise XBETWEEN)
				padding = getMetric(app, ((ctlflags & GUICFLAG_NOPADDING) ? GUIMETRIC_XSPACE : GUIMETRIC_XBETWEEN));
			}
			else
			{
				// If X is positive, it's a relative offset to the right of PREVIOUS ctl
				padding = ctl->X * getMetric(app, GUIMETRIC_YSPACE);
			}

			ctl->X = previousCtl->X + test_lbox_width(app, previousCtl) + padding;
			goto no_anchor;
		}

		// If Y isn't 0, but X is...
		else if (!ctl->X)
		{
			// If Y is negative, locate YSPACE * Y below the current anchor,
			// and at the same X coord. Think of it as moving down with a line feed only (no
			// carraige return) and backspace to a tabstop
			if (ctl->LineNum < 0)
			{
				register uint16_t    lineNum;

				// Move this many YSPACEs down from AnchorCtl
				lineNum = -ctl->LineNum * getMetric(app, GUIMETRIC_YSPACE);
				ctl->X = anchorX;
				ctl->Y = anchorY + anchorHeight + lineNum;

				// Make sure we're beneath any existing ctls below anchor
				if (allocatedArea.Y > ctl->Y) ctl->Y = allocatedArea.Y + lineNum;
			}
			else
			{
				// If Y is positive, locate YSPACE * Y below the allocated area of the container,
				// and at the left margin. Think of it as moving down with a full carraige return
				ctl->Y = level.Bottom + (ctl->LineNum * getMetric(app, GUIMETRIC_YSPACE|GUIMETRIC_YBORDER));
				ctl->X = level.X;
			}
		}

		// If X and Y are both not 0, and not negative then this is an absolute pixel position from the window upper left

		// Make this new ctl the anchor
		ctlflags |= GUICFLAG_VALUE_CHANGE;

no_anchor:
		// Make sure final coords are within containing GROUPBOX
		if (ctl->X < level.X) ctl->X = level.X;
		if (ctl->Y < level.Y) ctl->Y = level.Y;

		// If a GROUPBOX, this implies a new anchor
		if (GuiCtlIsGroupF(ctlflags)) ctlflags |= GUICFLAG_VALUE_CHANGE;

		// Is the ctl marked for Y-centering relative to another ctl?
		if ((ctlflags & GUICFLAG_SEL_CHANGE) && GuiCtlTypeF(ctlflags) < GUI_LIST_TYPE)
		{
			register uint16_t height, adjust;

			// Do any height alignment. We use anything over the ctl's standard height to vertically center
			height = ctl->Height;
			ctl->Height = adjust = guiCtlGetFullHeight(app, win, ctl);
			if (ctlflags & GUICFLAG_LABELBOX) adjust += getMetric(app, GUIMETRIC_GRPTEXT|GUIMETRIC_YBORDER);
			if (height > adjust) ctl->Y += ((height - adjust) / 2);
		}

		// Edit ctl needs its X shifted right by LabelWidth
		if (GuiCtlTypeF(ctlflags) == GUI_EDIT_TYPE) ctl->X += ((GUICTL_EDIT *)ctl)->LabelWidth;

		// Is this a new anchor? If so, see if we have any preceding row of ctls
		// that need to be Y-centered
		if (ctlflags & GUICFLAG_VALUE_CHANGE)
		{
			register GUICTL *	temp;

			if (largestHeight)
			{
				temp = anchorCtl;
				while (temp && temp != ctl)
				{
					// Don't center ctls whose dimensions can change, or whose height was gotten from another
					// ctl, or are taller than the tallest ctl we apply centering to
					if (GuiCtlType(temp) < GUI_LIST_TYPE && !(temp->Flags & GUICFLAG_SEL_CHANGE) && largestHeight > temp->Height)
						temp->Y += ((largestHeight - temp->Height) / 2);
					if (level.Bottom < temp->Y + temp->Height) level.Bottom = temp->Y + temp->Height;
					temp = temp->Next;
				}
			}

			// Does this ctl start a new group? If so, we're going to temporarily postpone processing the
			// current group/level until after we set the width/height of this new (sub)group. This includes
			// all ctls inside the subgroup, as well as any more groups inside it. Effectively, we process
			// all subgroups (one at a time) within the current group, starting with the innermost group, before
			// finishing a group/level. Of course, we need to save the state of the current group so we can
			// restore its processing after each subgroup. We push the current state upon our " group stack".
			if (GuiCtlIsGroupF(ctlflags))
			{
				// Push the current group state on the stack, and switch to the new group as reference for XY
				ctl = push_groupbox(app, (GUICTL_GROUPBOX *)ctl, &level);
				goto newGroup;
			}

			// Reset calc of tallest ctl upon the current row
resume_xy:
			anchorHeight = largestHeight = 0;
			anchorX = ctl->X;
			anchorY = ctl->Y;
			anchorCtl = ctl;
		}

		// Add this ctl's area to our allocated space
		{
		uint16_t		x, y;

		x = ctl->X + ctl->Width + extraWidth;
		y = ctl->Y + ctl->Height;
		if (allocatedArea.X < x) allocatedArea.X = x;
		if (allocatedArea.Y < y) allocatedArea.Y = y;

		// Check if this ctl requires the containing groupbox to grow in order to encompass it
		if (GuiCtlTypeF(ctlflags) != GUI_GROUPBOX_TYPE)
		{
			if (level.Right < x) level.Right = x;
			if (level.Bottom < y) level.Bottom = y;

			if (GuiCtlType(ctl) < GUI_LIST_TYPE && largestHeight < ctl->Height) largestHeight = ctl->Height;
		}
		}

		// This ctl now becomes the previous upon the next iteration
		previousCtl = ctl;

		ctl = ctl->Next;
	} // while (ctl)

	// The first time we get here, we should be at the innermost group. In other words,
	// there are no subgroups in this group. We can now set the group's width/height and
	// allocate its area in the parent

	// Finish any final set of ctls that need Y centering
	if (largestHeight)
	{
		ctl = anchorCtl;
		while (ctl)
		{
			if (GuiCtlType(ctl) < GUI_LIST_TYPE && !(ctl->Flags & GUICFLAG_SEL_CHANGE) && largestHeight > ctl->Height)
				ctl->Y += ((largestHeight - ctl->Height) / 2);
			if (level.Bottom < ctl->Y + ctl->Height) level.Bottom = ctl->Y + ctl->Height;
			ctl = ctl->Next;
		}
	}

	// We finished this group. Now do we need to resume some parent group?
	if (app->GroupStackIndex)
	{
		extraWidth = 0;
		ctl = (GUICTL *)app->GroupStack[app->GroupStackIndex].GroupCtl;
		app->GroupParseFlags = GROUPFLAG_ABS;
		if (!ctl->Width) app->GroupParseFlags |= GROUPFLAG_X_EXPAND;
		if (!ctl->Height) app->GroupParseFlags |= GROUPFLAG_Y_EXPAND;
		ctl = pop_groupbox(app, &level, 0);
		goto resume_xy;
	}

	//=================================================
	// Update window's min size to show above ctls

	if (allocatedArea.X < level.Right) allocatedArea.X = level.Right;
	if (allocatedArea.Y < level.Bottom) allocatedArea.Y = level.Bottom;
	add_margin(app, &allocatedArea);

	// Update window's minimum Width/Height so it displays all ctls
	{
	register GUISCREENINFO *	scrinfo;

	scrinfo = (GUISCREENINFO *)&app->Shared.BinaryData[0];
	get_screen_size(app, scrinfo);
	if (allocatedArea.X > scrinfo->Width) allocatedArea.X = scrinfo->Width;
	if (allocatedArea.Y > scrinfo->Height) allocatedArea.Y = scrinfo->Height;
	if (win->Minimum.Width < allocatedArea.X) win->Minimum.Width = allocatedArea.X;
	if (win->Minimum.Height < allocatedArea.Y) win->Minimum.Height = allocatedArea.Y;
	}
	}

#ifdef DEBUG_CTLSCALE
	printf("\r\n=========================================\r\n");
	app->Shared.SelectedSubCtl = 0;
	print_groups(app, app->Grab.Ctl);
#endif

	// Now we need to do through all ctls and change absolute XY to relative
	scale_abs_ctls(app);

	app->Grab.Ctl = 0;
	win->SiphonKey = 0;
	app->Shared.CreateFlags = createFlags;

	// Success
	return 0;
}


#ifdef DEBUG_CTLSCALE
static void print_groups(register GUIAPPHANDLE app, register GUICTL * ctlList)
{
	while (ctlList)
	{
		register unsigned char	indent;

		indent = app->Shared.SelectedSubCtl;
		while (indent--) printf("\t");

		sprintf(ctl_error(app, ctlList), "X=%u Y=%u Width=%u Height=%u\r\n", ctlList->X, ctlList->Y, ctlList->Width, ctlList->Height);
		printf(app->Shared.String);

		if (GuiCtlIsGroup(ctlList))
		{
			app->Shared.SelectedSubCtl++;
			print_groups(app, ((GUICTL_GROUPBOX *)ctlList)->Child);
			app->Shared.SelectedSubCtl--;
		}

		ctlList = ctlList->Next;
	}
}
#endif



/*
static void clrDoneFlag(register GUICTL * ctlList)
{
	while (ctlList)
	{
		ctlList->Flags &= ~GUICFLAG_RESERVED;
		if (GuiCtlIsGroup(ctlList)) clrDoneFlag(((GUICTL_GROUPBOX *)ctlList)->Child);
		ctlList = ctlList->Next;
	}
}
*/




static uint16_t guiCtlGetFullHeight(GUIAPPHANDLE app, GUIWINHANDLE win, GUICTL * ctl)
{
	register uint32_t    ctlflags;
	register uint16_t    height;

	height = app->GuiFont.Height;
	ctlflags = ctl->Flags;

	switch (GuiCtlTypeF(ctlflags))
	{
		case GUI_PUSH_TYPE:
			// If SHORT, then only 1 line high, instead of 2
			if (!(ctlflags & GUICFLAG_SMALLTEXT)) height <<= 1;
			goto calc;

		case GUI_CHECK_TYPE:
		case GUI_RADIO_TYPE:
			height = getMetric(app, GUIMETRIC_CHECKBOX);
calc:    if (ctlflags & GUICFLAG_VERTICAL)
				height += ((height + getMetric(app, GUIMETRIC_YBORDER)) * (((GUICTL_RADIO *)ctl)->NumOfLabels - 1));
			break;

		case GUI_ARROWS_TYPE:
			if (!((GUICTL_ARROWS *)ctl)->Heading) ctlflags |= GUICFLAG_SMALLTEXT;
			height = getMetric(app, (ctlflags & GUICFLAG_SMALLTEXT) ? GUIMETRIC_ARROWSMALL : GUIMETRIC_ARROW);
			break;

		case GUI_EDIT_TYPE:
			height += 2;
		default:
			height += 4;
	}

	return height;
}





static GUICTL * findReferenceCtl(register GUIAPPHANDLE app, register GUICTL * ctlList)
{
	register unsigned char 	id;

	id = app->CtlIdNum;
	while (ctlList)
	{
		// If we've reached the ctl we're trying to resolve, then the reference ID
		// number must be either a non-existing ctl, or a ctl which comes after the
		// current ctl (and therefore hasn't had its X/Y position determined). Either
		// case is an error
		if (app->Shared.SelectedCtl == ctlList || ctlList->IdNumber == id) break;

		if (GuiCtlIsGroup(ctlList))
		{
			register GUICTL *			temp;

			if ((temp = findReferenceCtl(app, ((GUICTL_GROUPBOX *)ctlList)->Child)))
			{
				ctlList = temp;
				break;
			}
		}

		ctlList = ctlList->Next;
	}

	return ctlList;
}







static unsigned char guiCtlIsPreset(register GUIWINHANDLE win, register GUICTL * ctl)
{
	return (ctl == &win->LowerBtnsCtl.Ctl || ctl == &win->UpperBtnsCtl.Ctl) ? 1 : 0;
}





/******************* findCtlInList() ******************
 * Searches the list for a GUICTL with a particular
 * non-zero IdNumber. Caller must set GUIAPP->CtlIdNum
 * to the desired IdNumber to find, and set
 * GUIAPP->SelectedCtl to 0.
 *
 * Alternately, findCtlInList() tests if a particular
 * GUICTL is linked into a list. Caller must set
 * GUIAPP->SelectedCtl to the GUICTL to test.
 *
 * If caller passes ctlList=0, then the current window's
 * list of GUICTLs is used.
 *
 * In either case, if the GUICTL is found, then
 * findCtlInList() returns a pointer to that GUICTL, and
 * sets the specified GUIBOX's X and Y to the absolute
 * position of the upper left corner of the GUICTL (relative
 * to the window's upper left corner -- ie, not any parent
 * GUICTL_GROUPBOX).
 *
 * If the GUICTL is not found, findCtlInList() returns 0.
 */

static GUICTL * findCtlInList(GUIAPPHANDLE app, register GUICTL * ctlList, GUIPOINT * pt)
{
	GUIWINHANDLE 				win;
	register unsigned char  id;
	register GUICTL *			ctl;

	id = app->CtlIdNum;
	if ((ctl = app->Shared.SelectedCtl)) id = 0;
	win = app->Shared.Window;

	// Factor in any panelbar, upper preset buttons, and Banner string at the
	// top of the window. We'll then add in any parent GROUPBOX's XY as we
	// search for the desired ctl. When we find it, we'll finally know the
	// ctl's XY position relative to the window's upper left corner
	app->GroupStackIndex = 0;

	if (!ctlList && win) ctlList = win->Ctls;
group:
	while (ctlList)
	{
		if (ctl == ctlList || (id && ctlList->IdNumber == id))
		{
			app->GroupParseFlags = GROUPFLAG_INC_UPPER;
			add_group_offsets(app, pt);
			pt->X += ctlList->X;
			pt->Y += ctlList->Y + GuiGetMetric(app, GUIMETRIC_Y_UPPER);
			goto out;
		}

		if (GuiCtlIsGroup(ctlList))
		{
			app->GroupStack[++app->GroupStackIndex].GroupCtl = (GUICTL_GROUPBOX *)ctlList;
			ctlList = ((GUICTL_GROUPBOX *)ctlList)->Child;
			goto group;
		}
next:
		ctlList = ctlList->Next;
	}

	if (app->GroupStackIndex)
	{
		ctlList = (GUICTL *)app->GroupStack[app->GroupStackIndex--].GroupCtl;
		goto next;
	}

out:
	return ctlList;
}





/*********************** ctlSetSelect() ********************
 * Sets the specified GUICTL as currently selected, and marks it
 * as needing to be redrawn.
 *
 * Caller must set these GUIAPP fields:
 *
 * Window
 * SelectedCtl =  GUICTL to select.
 * SelectedSubCtl =  If ctl is a preset btn, this is the preset
 *             btn id. (ie, GUIBTN_CANCEL, GUIBTN_OK, etc). Otherwise,
 * 				btn index.
 *
 * If "SelectedCtl" is 0, SelectedSubCtl is the (non-zero) IdNumber of the ctl
 * to select.
 *
 * If both "SelectedCtl" and "SelectedSubCtl" are 0, then no ctl gets selected.
 */

static void ctlSetSelect(GUIAPPHANDLE app)
{
	register GUIWINHANDLE   win;
	register GUICTL *       ctl;
	unsigned char           subCtlId;

	win = app->Shared.Window;

	subCtlId = app->Shared.SelectedSubCtl;
	if ((ctl = app->Shared.SelectedCtl))
	{
		if (guiCtlIsPreset(win, ctl))
		{
			// Does this btn exist? If so, use the GUIWIN's corresponding preset GUICTL_PUSH
			if (!(ctl->PresetMask & (0x00000001 << subCtlId))) goto clr;
			((GUICTL_PUSH *)ctl)->Select = subCtlId;
		}

		else if (GuiCtlIsNumpad(ctl))
		{
			if (subCtlId > GUINUM_CANCEL || (subCtlId > 9 && subCtlId < GUINUM_RESULT)) goto clr;
			ctl->NumpadBtn = subCtlId;
		}
	}

	// If ctl=0, and subCtlId is not 0, then subCtlId is the "IdNumber" of the
	// ctl which the app wishes to select
	else if (subCtlId)
	{
		GUIPOINT		pt;

		app->CtlIdNum = subCtlId;
		app->Shared.SelectedSubCtl = subCtlId = 0;
		app->Shared.SelectedCtl = ctl = findCtlInList(app, 0, &pt);
	}

	change_focus(app);
clr:
	return;
}




static void clear_current_ctl(register GUIWINHANDLE win)
{
	win->CurrentCtl = 0;
	win->CurrentSubCtl = 0;
}




/*********************** ctlGetSelect() **********************
 * Gets the currently selected GUICTL for the specified window.
 * GUIAPP->Window must be set to the GUIWIN containing the ctl.
 *
 * RETURNS: The currently selected GUICTL, or 0 if none. Also
 * sets GUIAPP->SelectedCtl and SelectedSubCtl.
 */

static void ctlGetSelect(GUIAPPHANDLE app)
{
	register GUIWINHANDLE win;
	register GUICTL *    ctl;

	win = app->Shared.Window;
	app->GroupStackIndex = app->Shared.SelectedSubCtl = 0;

	if ((ctl = win->CurrentCtl))
	{
		// If win->CurrentCtl == a preset or a numpad, check if its sub id is valid
		if (guiCtlIsPreset(win, ctl))
		{
			if (ctl->PresetMask & (0x00000001 << win->CurrentSubCtl)) goto fillin;
		}
		else if (GuiCtlIsNumpad(ctl))
		{
			// We always refer to the numpad GUICTL_NUMPAD when one of its buttons has the selection
			if (ctl->NumpadBtn == win->CurrentSubCtl) goto lookup;
		}

		// Make sure the selected ctl is still in the list, by searching it out in the list. We
		// also get its absolute position, which we save in the GUIMOUSE. And finally, we create
		// the group stack up to the current ctl, which GuiCtlNext() wants
		else if (win->Ctls)
		{
			GUIPOINT	pt;

lookup:	app->Shared.SelectedCtl = ctl;
			if (findCtlInList(app, 0, &pt))
			{
fillin:     app->Shared.SelectedSubCtl = win->CurrentSubCtl;
				goto out;
			}
		}
	}

	ctl = 0;
out:
	app->Shared.SelectedCtl = ctl;
}





static GUIWINHANDLE getGuiWin(register GUIAPPHANDLE app, register GUIWINHANDLE winPtr)
{
	register GUIWINHANDLE         win;

	if (!(win = (GUIWINHANDLE)winPtr)) win = app->Shared.Window;
	if (!check_valid_win(app, win)) win = &app->MainWin;
	return win;
}





/************************** guiCtlUpdate() ************************
 * Marks a ctl as needing to be redrawn.
 */

#if defined(DEBUG_WINDOW_DRAW)
static void guiCtlUpdate(GUIAPPHANDLE app, register GUIWINHANDLE win, register GUICTL * ctl, uint32_t flag, const char *funcname)
#else
static void guiCtlUpdate(GUIAPPHANDLE app, register GUIWINHANDLE win, register GUICTL * ctl, uint32_t flag)
#endif
{
	register uint32_t       winFlags;
	register unsigned char  subCtlId;

	// For multi-button controls, we may have 2 buttons needing to be redrawn as a
	// result of one operation. For example, assume the user presses the Tab key
	// to advance over the multi-buttons of a PUSH (to choose a new selection). Because
	// the already selected (soon to be unselected) button is in this same group, we have
	// 1 button to redraw as unselected, and another button to redraw as newly selected.
	// In other words, 2 of that PUSH's buttons need redrawing. To alert draw_ctls() of
	// this situation, we'll keep a bitmask of what btns need redrawing since the
	// previous call to draw_ctls(). (draw_ctls will clear the bitmask after redrawing).
	// For example if the first (0) and last (7) btns need redrawing, the bits of the
	// 8-bit mask will be
	//
	//  1000 0001

	if (GuiCtlHasNumOfLabels(ctl))
	{
		// Assume caller specified an index
		subCtlId = (unsigned char)(flag >> 24);
		if (guiCtlIsPreset(win, ctl))
		{
			// index=GUIUPDATE_NO_CTLS or GUIUPDATE_ALL_CTLS
			if (subCtlId >= 32)
				ctl->PresetUpdateMask = (subCtlId == 0xFE ? 0x00000000 : 0xffffffff);
			else
				ctl->PresetUpdateMask |= (1 << subCtlId);
			winFlags = (ctl == &win->UpperBtnsCtl.Ctl) ? GUIWFLAG_DRAW_UPPER : GUIWFLAG_DRAW_LOWER;
			goto preset;
		}

		// If caller set the index field to >= 8, then he wants to either clear all subctls for
		// redraw (GUIUPDATE_NO_SUBCTLS) or mark all for redraw (GUIUPDATE_ALL_SUBCTLS)
		if (subCtlId >= 8)
		{
			((GUICTL_RADIO *)ctl)->UpdateMask = (subCtlId == 0xFE ? 0 : 0xff);
		}
		// Assume caller used the GUIUPDATE_SUB_ID macro to specify the bit # (of UpdateMask) to set.
		// If he instead used GUIUPDATE_SUB_MASK, that will take precedence below
		else
			subCtlId = 1 << subCtlId;

		// Caller used the GUIUPDATE_SUB_MASK macro to specify an 8-bit mask to OR (with UpdateMask)?
		if (flag & 0x00FF0000)
		{
			// Note: If caller specified GUIUPDATE_NO_SUBCTLS as well as SUB_MASK, then only the
			// requested ctls are marked for update
			subCtlId = (unsigned char)((flag >> 16) & 0xff);
		}
		((GUICTL_RADIO *)ctl)->UpdateMask |= subCtlId;
	}

	winFlags = GUIWFLAG_DRAW_CTLS;
	ctl->Flags |= (flag & (GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE));
preset:
	SUBMIT_UPDATE(app, win, winFlags, funcname);
}

/********************* GuiCtlUpdate() ********************
 * Invalidates area of specified ctl, thereby causing an
 * Expose message to be sent to window. Invalidates only
 * the area that displays the ctl's current "value", and
 * input selection. Also can hide/show a ctl.
 *
 * winPtr = GUIWIN for window containing ctl. If 0, then
 *          currently selected window.
 * ctl =    GUICTL to update. If 0, the currently
 *          selected ctl.
 * flags =  Any combination of GUIUPDATE_HIDE, GUIUPDATE_SHOW,
 *          GUIUPDATE_SELECTION, and GUIUPDATE_VALUE OR'ed.
 *
 * GUIUPDATE_SUB_ID(index) can be used to specify only a particular
 * PUSH, CHECK, or RADIO (by 0-based index) in a group. Or
 * GUIUPDATE_SUB_MASK(bits) can be used to specify several sub-ctls to update.
 *
 *
 * For PUSH/CHECK/RADIO, you must specify either GUIUPDATE_SUB_ID()
 * or GUIUPDATE_SUB_MASK() if there is more than 1 sub control.
 *
 * NOTE: Doesn't change the value/state of the ctl. Simply
 * triggers a redraw (of certain parts) of the ctl.
 */

int32_t GuiCtlUpdate(GUIAPPHANDLE app, GUIWINHANDLE winPtr, GUICTL * ctl, uint32_t flags)
{
	register GUIWINHANDLE         win;

	win = getGuiWin(app, winPtr);
	if (!ctl)
	{
		// If app passed ctl=0, use current ctl
		if (!(ctl = win->CurrentCtl)) return GUIERR_BADPTR;
		flags |= GUIUPDATE_SUB_ID(win->CurrentSubCtl);
	}

	if (ctl)
	{
		if ((ctl->Flags & GUICFLAG_HIDE) != (flags & GUICFLAG_HIDE))
		{
			ctl->Flags ^= GUICFLAG_HIDE;
			flags = GUICFLAG_VALUE_CHANGE;
		}
		flags &= (0xffff0000|GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE);

		if (flags)
			GUICTLUPDATE(app, win, ctl, flags, "App (GuiCtlUpdate)");
	}

	return 0;
}




/***************** GuiCtlGetPlacement() ***************
 * Returns the position (X and Y pixel offsets) of the upper
 * left corner of a GUICTL, relative to the window's upper left
 * corner (ie, not any parent GUICTL_GROUPBOX).
 *
 * Caller must pass the following args;
 *
 * GUIAPP->SelectedCtl = Pointer to the GUCTL whose coords are
 * 							desired. If 0, then the currently
 * 							selected GUICTL is used.
 * GUIAPP->Window - The GUIWINHANDLE of the window whose list of
 * 						GUICTLs includes this GUICTL. If 0, then
 * 						the main window.
 * box =  Where to return info.
 *
 * RETURNS: 0 if success. GUIBOX filled in with ctl's absolute X, Y,
 * Width and Height. Otherwise a GUIERR_xxx number.
 */

int32_t GuiCtlGetPlacement(GUIAPPHANDLE app, GUIBOX * box)
{
	GUICTL_GROUPBOX *		stack[GROUPSTACKSIZE];
	unsigned char			stackSize, result;

	// Temporarily save stack, so we can restore upon exit
	{
	register unsigned int	i;

	i = stackSize = app->GroupStackIndex;
	while (i--) stack[i] = app->GroupStack[i].GroupCtl;
	}

	{
	register GUICTL *		ctl;
	GUIWINHANDLE			win;

	result = GUIERR_NOCTL;

	app->Shared.Window = win = getGuiWin(app, app->Shared.Window);
	ctl = app->Shared.SelectedCtl;

	// If no ctl specified, use the currently selected ctl
	if (ctl || (ctl = win->CurrentCtl))
	{
		GUIPOINT		pt;

		pt.X = ctl->X;
		pt.Y = ctl->Y;

		// If not a preset btn, then XY may need to be adjusted if the ctl is within a groupbox
		if (!guiCtlIsPreset(win, ctl))
		{
			app->Shared.SelectedCtl = ctl;
			if (!findCtlInList(app, 0, &pt)) goto out;
		}

		if (GuiCtlIsNumpad(ctl))
		{
			register uint16_t    xfactor, yfactor, padding;

			if ((yfactor = ctl->NumpadBtn))
			{
				if (yfactor > 9) yfactor -= (GUINUM_RESULT - 10);
				xfactor = yfactor % 3;
				yfactor /= 3;
			}
			else
				xfactor = 1;

			app->Shared.SelectedCtl = ctl;
			padding = get_numpad_btnsize(app, (GUIPOINT *)box);

			pt.X +=  (xfactor * (box->X + padding)) + padding;
			pt.Y += ctl->Height - (yfactor * (box->Y + padding));
		}

		box->Left = pt.X;
		box->Top = pt.Y;
		box->Right = pt.X + ctl->Width;
		box->Bottom = pt.Y + ctl->Height;
	}
	}

	result = 0;

	{
	register unsigned int	i;

	i = stackSize;
	while (i--) app->GroupStack[i].GroupCtl = stack[i];
	}

out:
	return result;
}





/*********************** GuiCtlNext() ********************
 * Sets the next GUICTL as currently selected, and marks it
 * as needing to be redrawn.
 *
 * Caller must set GUIAPP fields as so:
 *
 * GUIAPP->Window
 *
 */

int32_t GuiCtlNext(GUIAPPHANDLE app)
{
	GUIWINHANDLE            win;
	register GUICTL *       ctl;
	register unsigned char  cycled, subCtlNum;
	register uint32_t       ctlflags;
	GUICTL *                oldFocus;

	// Set GUIAPP->Command = FOCUS
	if (!(win = check_valid_win(app, app->Shared.Window))) return GUIERR_WINDOW;

	oldFocus = app->Shared.SelectedCtl;

	// Get currently selected ctl and form the group stack up to it
	ctlGetSelect(app);
	ctl = app->Shared.SelectedCtl;
	subCtlNum = app->Shared.SelectedSubCtl;

	cycled = 0;

	// If none currently selected, select first ctl
	if (!ctl)
	{
cycle:
		if (cycled) goto no_more;
		cycled = 1;
		// GuiNumpad has no preset btns
		if (win->InternalFlags & GUIWFLAG_NUMPAD_DLG) goto appctls;
		// GuiMsgBox has no upper presets
		if (win->InternalFlags & (GUIWFLAG_NUMPAD_DLG|GUIWFLAG_FILE_DLG|GUIWFLAG_MSG_DLG|GUIWFLAG_HELP_DLG)) goto lower;

		// First ctl is any upper preset
		if (win->UpperBtnsCtl.NumOfLabels) ctl = &win->UpperBtnsCtl.Ctl;

		// Next are lower presets
		else
		{
lower:   if (win->LowerBtnsCtl.NumOfLabels)
				ctl = &win->LowerBtnsCtl.Ctl;

			// Finally any app ctls
			else
appctls:		ctl = win->Ctls;
		}

		// No more ctls?
		if (!ctl) goto cycle;

		ctlflags = ctl->Flags;

		// If there wasn't an initial selection, then select this first ctl
		if (!oldFocus)
		{
			if (guiCtlIsPreset(win, ctl))
			{
				subCtlNum = 0;
				goto pre;
			}
			if (GuiCtlIsNumpadF(ctlflags)) goto numpad;
			goto sel;
		}

		goto loop;
	}

	ctlflags = ctl->Flags;

	// ========================================
	// Increment to next component of current ctl, or next ctl's first component

	if (GuiCtlIsNumpadF(ctlflags))
	{
		if (++subCtlNum <= ((ctlflags & GUICFLAG_NUMPAD_CANCEL) ? 12 : 11))
		{
numpad:  ctl->NumpadBtn = subCtlNum;
			goto sel2;
		}
	}

	else if (guiCtlIsPreset(win, ctl))
	{
		while (++subCtlNum < 32)
		{
pre:     if (ctl->PresetMask & (0x00000001 << subCtlNum)) goto sel;
		}
	}

	else if (GuiCtlTypeF(ctlflags) <= GUI_ARROWS_TYPE)
	{
		if (GuiCtlTypeF(ctlflags) == GUI_ARROWS_TYPE)
		{
			// If the arrow is disabled, skip to the next
			while (++subCtlNum < 2)
			{
arrow:	   if (!(ctl->Flags & (GUICFLAG_UP_ARROW >> subCtlNum))) goto sel2;
			}
		}

		// Radio, check, push, etc ctls have multiple components to tab through
		else
		{
			if (++subCtlNum < ((GUICTL_CHECK *)ctl)->NumOfLabels) goto sel;
		}
	}

	goto next;

	do
	{
group:
		ctlflags = ctl->Flags;

		// If we cycled around to where we initially started, there's no "Next" ctl
		if (cycled && oldFocus == ctl && app->Shared.SelectedSubCtl == subCtlNum)
no_more:	return GUIERR_NOCTL;

		// Skip hidden ctls
loop: if (!(ctlflags & GUICFLAG_HIDE))
		{
			// If a groupbox, dive into its ctls
			if (GuiCtlIsGroupF(ctlflags))
			{
				app->GroupStack[++app->GroupStackIndex].GroupCtl = (GUICTL_GROUPBOX *)ctl;
				ctl = ((GUICTL_GROUPBOX *)ctl)->Child;
				goto group;
			}

			if (GuiCtlIsNumpadF(ctlflags))
			{
				// For a numpad, select the first btn
				subCtlNum = ctl->NumpadBtn = 0;
				goto sel2;
			}

			if (guiCtlIsPreset(win, ctl))
			{
				subCtlNum = 0;
				goto pre;
			}

			if (GuiCtlTypeIsF(ctlflags, GUI_ARROWS_TYPE))
			{
				subCtlNum = 0;
				goto arrow;
			}

			// Skip ctls that don't interact with user
sel:     if (!(ctlflags & (GUICFLAG_NO_FOCUS|GUICFLAG_HIDE)))
			{
sel2:
#if defined(DEBUG_CTL)
				printf("Changed the currently selected control because of GUIWIN_OPT_TAB_NEXT_CTL.\r\n");
#endif
				// Select it as current. Mark it for redraw
				app->Shared.SelectedSubCtl = subCtlNum;
				app->Shared.SelectedCtl = ctl;
				if (!change_focus(app)) app->Shared.Command |= GUIMSG_ACTION_FOCUS_CTL;
				return 0;
			}
		}

next:	subCtlNum = 0;
		if (ctl == &win->UpperBtnsCtl.Ctl) goto lower;
		if (ctl == &win->LowerBtnsCtl.Ctl) goto appctls;
	} while ((ctl = ctl->Next));

	// Descend out of a GROUPBOX?
	if (app->GroupStackIndex)
	{
		ctl = (GUICTL *)app->GroupStack[app->GroupStackIndex--].GroupCtl;
		goto next;
	}

	// wrap around?
	goto cycle;
}





/***************** GuiGetMetric() *******************
 * Gets the window's upper or lower Y boundary, taking any
 * panel, and Lower/Upper preset buttons into consideration.
 * Also returns window padding amounts.
 */

static uint16_t getMetric(register GUIAPPHANDLE app, register uint32_t which)
{
	register uint32_t    val, temp;
	register uint16_t    standardH;

	val = 0;
	standardH = app->GuiFont.Height;

	temp = which & (GUIMETRIC_LINEHEIGHT|GUIMETRIC_ARROW|GUIMETRIC_ARROWSMALL|GUIMETRIC_BUTTON|GUIMETRIC_BUTTONSMALL|GUIMETRIC_CHECKBOX|GUIMETRIC_PANELHEIGHT|GUIMETRIC_XBETWEEN);
	while (temp)
	{
		if (temp & 1) val += standardH;
		temp >>= 1;
	}
	temp = which & (GUIMETRIC_ARROW|GUIMETRIC_BUTTON|GUIMETRIC_XBETWEEN);
	while (temp)
	{
		if (temp & 1) val += standardH;
		temp >>= 1;
	}
	temp = which & (GUIMETRIC_ARROW|GUIMETRIC_BUTTON|GUIMETRIC_BUTTONSMALL|GUIMETRIC_CHECKBOX|GUIMETRIC_PANELHEIGHT);
	while (temp)
	{
		if (temp & 1) val += 4;
		temp >>= 1;
	}
	if (which & GUIMETRIC_SMLINEHEIGHT) val += app->GuiFont.SmallHeight;
	if (which & GUIMETRIC_CHARWIDTH) val += app->GuiFont.CharWidth;
	if (which & GUIMETRIC_GRPTEXT) val += (standardH / 2) + (app->GuiFont.SmallHeightOffset / 2);
	if (which & GUIMETRIC_YSPACE) val += (standardH / 4);
	if (which & GUIMETRIC_XSPACE) val += app->GuiFont.QuarterWidth;
	if (which & GUIMETRIC_WINDOWCLOSE) val += (app->GuiFont.QuarterWidth * 8);
	if (which & GUIMETRIC_CHECKBETWEEN) val += (app->GuiFont.QuarterWidth << 1) + app->GuiFont.QuarterWidth;
	if (which & (GUIMETRIC_XBORDER|GUIMETRIC_YBORDER|GUIMETRIC_2XBORDER|GUIMETRIC_2YBORDER)) val += 5;
	if (which & (GUIMETRIC_2XBORDER|GUIMETRIC_2YBORDER)) val += 5;
	return val;
}

uint16_t GuiGetMetric(GUIAPPHANDLE app, uint32_t which)
{
	register uint16_t    val;
	register uint16_t    height;
	GUIWINHANDLE         win;

	val = 0;

	if ((win = check_valid_win(app, app->Shared.Window)))
	{
		if (which & (GUIMETRIC_IS_PANEL|GUIMETRIC_Y_UPPER)) val = (win->Panel ? getMetric(app, GUIMETRIC_PANELHEIGHT) : GUI_TITLEBAR_SPACE);
		if ((which & (GUIMETRIC_IS_HEADSTR|GUIMETRIC_Y_UPPER)) && win->Banner.Text) val = win->BannerArea.Bottom;

		if (which & (GUIMETRIC_Y_LOWER|GUIMETRIC_Y_UPPER))
		{
			if (which & GUIMETRIC_Y_LOWER)
			{
				height = (win->LowerBtnsCtl.NumOfLabels) ? getMetric(app, (win->LowerBtnsCtl.Ctl.Flags & GUICFLAG_SMALLTEXT) ?
					GUIMETRIC_BUTTONSMALL|GUIMETRIC_2YBORDER : GUIMETRIC_PRESET_YSPACE) : 0;
			}

			if (which & GUIMETRIC_Y_UPPER)
			{
				if (win->UpperBtnsCtl.NumOfLabels)
				{
					val += getMetric(app, (win->UpperBtnsCtl.Ctl.Flags & GUICFLAG_SMALLTEXT) ?
									GUIMETRIC_BUTTONSMALL|GUIMETRIC_2YBORDER : GUIMETRIC_PRESET_YSPACE);
				}
				if (which & GUIMETRIC_Y_LOWER)
				{
					val += height;
					if (val >= win->WinPos.Height)
zero:             val = 0;
					else val = win->WinPos.Height - val;
				}
			}
			else
			{
				if (height >= win->WinPos.Height) goto zero;
				val = win->WinPos.Height - height;
			}
		}
	}

	return val + getMetric(app, which);
}







// ============================
// Preset PUSH buttons.
// ============================

/********************** init_preset_btns() *********************
 * Initializes the passed GUICTL_PUSH ctl with either the
 * GUIWIN's upper or lower preset buttons.
 *
 * GUIAPP->Window
 */

static void init_preset_btns(GUIAPPHANDLE app, register GUICTL_PUSH * ctl)
{
	GUIWINHANDLE            win;
	register uint32_t       labelmask;
	register uint16_t       widest;
	unsigned char           id;
	{
	register const char *   label;

	win = app->Shared.Window;
	set_ctl_font(app, ctl->Ctl.Flags);

	widest = id = 0;
	ctl->Ctl.Height = getMetric(app, GUIMETRIC_BUTTON);
	ctl->Select = 0;
	ctl->Ctl.IdNumber = 0xff;

	label = PresetStrs;
	labelmask = ctl->Ctl.PresetMask;    // also ctl->Ctl.Ptr

	// Count the # of btns, and determine the widest btn
	ctl->NumOfLabels = 0;
	do
	{
		if (1 & labelmask)
		{
			register char  chr;

			++ctl->NumOfLabels;

			do
			{
				char     buffer[80];
				char *   to;

				to = buffer;
				while (*label && *label <= ' ') label++;
				while ((chr = *label++) && chr != '\n')
				{
					if (to + 1 < &buffer[79]) *to++ = chr;
				}
				*to = 0;
				if (*buffer)
				{
					register uint16_t width;

					width = GuiTextWidth(app, win, buffer);
					if (widest < width) widest = width;
				}
			} while (chr);

			if (ctl->Ctl.IdNumber > 31) ctl->Ctl.IdNumber = id;
		}
		else
		{
			while (*label++);
		}

		labelmask >>= 1;
		if (++id == GUIBTN_APP1)
		{
			if (!(label = ctl->Ctl.PresetStrs)) break;
		}

		if (!label[0]) break;
	} while (labelmask);
	}

	// Set the total width, including blank space between btns
	ctl->Ctl.Width = get_pushbtn_width(app, &ctl->Ctl, widest ? widest :  cancel_btn_size(app));
//	set_preset_xy(app, ctl);

	ctl->Ctl.PresetUpdateMask = 0xffffffff;
}

static void set_preset_xy(register GUIAPPHANDLE app, register GUICTL_PUSH * ctl)
{
	register GUIWINHANDLE win;

	win = app->Shared.Window;

	// Set the Y position
	{
	register uint16_t    y, height;

	ctl->Ctl.Height = height = getMetric(app, GUIMETRIC_BUTTON);

	if (ctl == &win->UpperBtnsCtl)
		// At window top
		y = GuiGetMetric(app, GUIMETRIC_IS_PANEL|GUIMETRIC_IS_HEADSTR|GUIMETRIC_YBORDER);
	else
	{
		// Calc Y positions with buttons at bottom of window
		y = 0;
		height += getMetric(app, GUIMETRIC_YBORDER);
		if (win->WinPos.Height >= height)
		{
			// If the msgbox preset dialog, position the btns immediately below the msg
			y = (win->InternalFlags & GUIWFLAG_MSGBOX_BTN) ? win->BannerArea.Bottom + app->GuiFont.Height : win->WinPos.Height - height;
		}
	}

	ctl->Ctl.Y = y;
	}

	// Set the X position centered in the window
	{
	register uint16_t    x;

	x = ctl->Ctl.Width;
	if (win->WinPos.Width <= x)
		x = 0;
	else
		x = (win->WinPos.Width - x) / 2;
	ctl->Ctl.X = x;
	}
}

/************** draw_btn_text() **************
 * Draws a PUSH ctl (including PRESET PUSH).
 * Also an EDIT ctl's label.
 *
 * If box = 0, then calculates the width without
 * drawing.
 *
 * Uses GUIBOX->Width and Height.
 */

static uint16_t draw_btn_text(GUIAPPHANDLE app, register GUIBOX * box, register uint32_t flags)
{
	GUIWINHANDLE            win;
	register GUICTL *       ctl;
	const char *            label;
	uint16_t						lineHeight;

	win = app->Shared.Window;

	ctl = app->Shared.SelectedCtl;
	lineHeight = set_ctl_font(app, flags);

	// For PUSH, get any custom label color. For PRESET, custom background color
	{
	register unsigned char  color, bkcolor;

	label = app->Shared.Buffer;
	bkcolor = label[0];
	if (bkcolor < ' ') ++label;   // If a color byte, use it
	else bkcolor = 0;

	// Does caller want only the width calculated? (no draw)
	if (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
	{
		if (guiCtlIsPreset(win, ctl))
		{
			if (!bkcolor) bkcolor = (win->InternalFlags & GUIWFLAG_FILE_DLG) ? GUICOLOR_LIGHTBLUE : GUICOLOR_GRAY;
			color = GUICOLOR_BLUE;
		}
		else if (!(flags & GUICFLAG_NO_FOCUS) && GuiCtlTypeIsNotF(flags, GUI_EDIT_TYPE))
		{
			if (!bkcolor) bkcolor = ctl->Color & 0x0f;
			color = ctl->Color >> 4;
		}
		else
		{
			if (!(color = bkcolor)) color = ctl->Color >> 4;
			bkcolor = 0;
		}

		if (!(flags & GUICFLAG_NO_FOCUS))
		{
			// If btn is currently being depressed, show it in reverse colors. Otherwise, if it
			// has the focus but isn't depressed, draw the label in red
			if (app->Grab.Ctl == ctl && app->Grab.SubCtl == app->Shared.SelectedSubCtl)
			{
				unsigned char  temp;

				temp = color;
				color = bkcolor;
				bkcolor = temp;
			}
			else if (!(flags & (GUICFLAG_NO_HIGHLIGHT|GUICFLAG_NO_FOCUS)) && ctl == win->CurrentCtl && win->CurrentSubCtl == app->Shared.SelectedSubCtl)
				color = GUICOLOR_RED;
			if (GuiCtlTypeF(flags) < GUI_EDIT_TYPE) GuiWinRect(app, box, (uint32_t)bkcolor | (uint32_t)(GUICOLOR_BLACK << 4));
		}

		setColor(win, color);
	}
	}

	{
	register char     chr;
	register uint16_t yOffset;
	uint16_t				widest;

	// If neither LEFT nor RIGHT, then CENTERED
	if (!(flags & (GUICFLAG_LEFTTEXT|GUICFLAG_RIGHTTEXT))) flags |= (GUICFLAG_RESERVED|GUICFLAG_RIGHTTEXT);

	widest = 0;
	yOffset = 2;
	for (;;)
	{
		// We may need to temporarily alter a const label, so copy it to app->Shared.String[]
		{
		register char *   to;

		// There can be one or two lines of text (1 if SMALL). Break off the next line
		to = &app->Shared.String[0];
		while ((chr = *label++) && chr != '\n')
		{
			if (to + 1 < &app->Shared.String[79]) *to++ = chr;
		}
		*to = 0;
		}

		{
		register uint16_t size;

		if (yOffset == 2 && !chr && !(flags & GUICFLAG_SMALLTEXT)) yOffset += (app->GuiFont.Height / 2);

		// Get width so we can position this line left/right/center
		size = GuiTextWidth(app, win, &app->Shared.String[0]);
		if (size > widest) widest = size;

		if (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
		{
			if (size >= box->Width || (flags & GUICFLAG_LEFTTEXT))
				size = 0;
			else
			{
				if (flags & GUICFLAG_RIGHTTEXT) size = box->Width - size;
				if (flags & GUICFLAG_RESERVED) size >>= 1;
			}

			if (!(flags & GUICFLAG_HIDE)) guiDrawText(app, win->CairoGraphics, box->X + size, box->Y + yOffset, &app->Shared.String[0]);
		}

		if (yOffset > 2 || !chr) break;
		yOffset += lineHeight;
	}
	}
	return widest;
	}
}

static void draw_presets(GUIAPPHANDLE app, register GUICTL_PUSH * ctl)
{
	register GUIWINHANDLE   win;
	GUIBOX                  box;

	win = app->Shared.Window;

	{
/*
		if (!ctl->NumOfLabels)
		{
			// If there's no ctls, but caller has specifically asked the preset btns to be
			// drawn, then he wants the area blanked
			if (ctl->Ctl.PresetUpdateMask)
			{
				set_preset_xy(app, ctl);
				ctl->Ctl.Width = win->WinPos.Width - ctl->Ctl.X;
				ctl->Ctl.Height = getMetric(app, GUIMETRIC_BUTTON);
				blankCtl(win, (GUIBOX *)&ctl->Ctl);
			}
		}
		else
*/
		if (ctl->NumOfLabels)
		{
			register uint32_t       labelmask;

			if (win->DrawFlags & GUIWFLAG_DRAW_BACKGROUND)
				ctl->Ctl.PresetUpdateMask = 0xffffffff;
			labelmask = ctl->Ctl.PresetUpdateMask & ctl->Ctl.PresetMask;

			if (labelmask)
			{
				register const char *   label;
				unsigned char           cnt;

#if defined(DEBUG_WINDOW_DRAW)
				printf("Drawing %s preset buttons...\r\n", (ctl == &app->Shared.Window->UpperBtnsCtl) ? "upper" : "lower");
#endif
				set_ctl_font(app, ctl->Ctl.Flags);
				set_preset_xy(app, ctl);

				label = PresetStrs;
				memcpy(&box, &ctl->Ctl.X, sizeof(GUIBOX));
				box.Width = get_one_ctl_width(app, (GUICTL *)ctl);
				cnt = 0;
				app->Shared.SelectedCtl = &ctl->Ctl;

				while (labelmask)
				{
					if (labelmask & 1)
					{
						app->Shared.Buffer = label;
						app->Shared.SelectedSubCtl = cnt;
						draw_btn_text(app, &box, ctl->Ctl.Flags);
					}
					if (ctl->Ctl.PresetMask & (0x00000001 << cnt))
						box.X += box.Width + getMetric(app, GUIMETRIC_XSPACE);

					if (++cnt == GUIBTN_APP1)
					{
						if (!(label = ctl->Ctl.PresetStrs)) break;
					}
					else while (*label++);

					labelmask >>= 1;
				}
			}
		}
	}

	// Mark it uptodate
	ctl->Ctl.PresetUpdateMask = 0;
}





/*********************** GuiCtlSelectXY() ********************
 * Searches through a list of GUICTLs for the one that
 * intersects the specified mouse XY position.
 *
 * Caller must fill in GUIAPP with the following fields:
 *
 * GUIAPP->Window
 * GUIAPP->Mouse.AbsX
 * GUIAPP->Mouse.AbsY
 *
 * Mouse X and Y are offsets from the window's upper left corner.
 *
 * RETURNS: Pointer to a GUICTL if there's a control matching
 * the given XY position, or 0 if no such control. If a control
 * is found, it is returned in GUIAPP->SelectedCtl and
 * GUIAPP->SelectedSubCtl. Its absolute position (from upper left
 * corner of its window) is GUIAPP->Mouse.AbsX
 * and Mouse.AbsY) and Mouse.X/Y are changed to offsets from the ctl's
 * upper-left corner.
 */

GUICTL * GuiCtlSelectXY(GUIAPPHANDLE app)
{
	GUIWINHANDLE         win;
	register GUICTL *    ctl;
	GUIBOX               box;
	uint16_t             yUpper;
	register uint16_t    xPos, yPos;
	GUIMOUSE					mouse;

	memcpy(&mouse, &app->Shared.Mouse, sizeof(GUIMOUSE));

	if (!(win = check_valid_win(app, app->Shared.Window))) goto nothing;

	GuiTextSetLarge(app, win);

	// Get mouse coords we need to search on
	xPos = mouse.AbsX;
	yPos = mouse.AbsY;

	app->Shared.SelectedSubCtl = 0;
	yUpper = GuiGetMetric(app, GUIMETRIC_Y_UPPER);

	// Upper preset buttons?
	if (win->UpperBtnsCtl.NumOfLabels && yPos < yUpper)
	{
		ctl = &win->UpperBtnsCtl.Ctl;
		goto preset;
	}
lower:
	// Lower preset buttons?
	if (win->LowerBtnsCtl.NumOfLabels)
	{
		ctl = &win->LowerBtnsCtl.Ctl;
		goto preset;
	}

again:
	ctl = win->Ctls;

	// For app ctls, subtract area taken by panelbar, Banner text, and/or upper preset buttons,
	// because ctl's Y position doesn't factor that in
	yPos -= yUpper;

group:
	if (ctl)
	{
preset:
		do
		{
			register uint32_t    ctlflags;

			ctlflags = ctl->Flags;

			// Ctls that are hidden are considered not onscreen
			if (ctlflags & GUICFLAG_HIDE) goto notC;

			app->Shared.SelectedCtl = ctl;
			box.Left = ctl->X;
			box.Top = ctl->Y;
			box.Right = box.Left + ctl->Width;
			box.Bottom = box.Top + ctl->Height;

			// Click within this ctl?
			if (xPos >= box.Left && yPos >= box.Top && xPos < box.Right && yPos < box.Bottom)
			{
				// If user clicked on a group, the ctl we seek must be within this group. It can't be outside the
				// group, or in another group, because there's no overlap of ctls allowed (except
				// for preset btns overlapping all user ctls)
				if (GuiCtlIsGroupF(ctlflags))
				{
					xPos -= box.Left;
					yPos -= box.Top;
					ctl = ((GUICTL_GROUPBOX *)ctl)->Child;
					goto group;
				}

				// Ctls that don't interact with user are considered part of the background
				if (ctlflags & GUICFLAG_NO_FOCUS) goto nothing;

				if (ctlflags & GUICFLAG_LABELBOX)
				{
					remove_labelbox(app, &box);
					if (xPos < box.Left || yPos < box.Top || xPos >= box.Right || yPos >= box.Bottom) goto nothing2;
				}

				// Reference mouse click from upper left corner
				xPos -= box.Left;
				yPos -= box.Top;

				// Set Mouse click position (reported to app in GUIMOUSE->X and Y) referenced from upper-left
				// corner of ctl. AbsX and AbsY referenced from upper-left corner of container window
				mouse.X = xPos;
				if (!guiCtlIsPreset(win, ctl))
					app->Shared.Command &= ~GUIMSG_TYPE_PRESET;
				else
					app->Shared.Command |= GUIMSG_TYPE_PRESET;
				mouse.Y = yPos;
				mouse.AbsX -= xPos;
				mouse.AbsY -= yPos;

				// =======================================
				switch (ctlflags & GUICTL_ENUM_MASK)
				{
					// =======================================
					case GUI_LIST_TYPE:
					{
						register uint16_t    item;

						// This is a click on the list area. A click on the up or down arrows is handled
						// separately below (because the arrows are treated as virtual ctls outside/below
						// the list ctl itself).

						// Map the mouse ptr coords to an item #
						item = xyToListnum(app, (GUICTL_LIST *)ctl, xPos, yPos);

						// Report selected item # in GUIAPP->ListValue where 0 is the first item
						app->Shared.ListValue = item;

						if (item == (uint16_t)-1) goto nothing2;

						goto out;
					}

					// =======================================
					case GUI_NUMPAD_TYPE:
					{
						GUIPOINT					pt;
						register uint16_t    padding;

						// The numpad GUICTLs don't actually exist. The buttons are simply drawn onscreen as needed. So
						// we need to calculate which "virtual" button would have been clicked on as if it was an actual
						// GUICTL struct. The GUICTL we _do_ return to the app is the GUICTL_NUMPAD itself. We
						// set the GUIAPP->SelectedSubCtl to the virtual button's ID. For example, if the user clicks on
						// the Cancel button, SelectedSubCtl == GUINUM_CANCEL. The result button == GUINUM_RESULT. We
						// don't inform the app about number buttons. We consume them internally
						padding = get_numpad_btnsize(app, &pt);
						yPos = yPos / (pt.Y + padding);
						xPos = xPos / (pt.X + padding);

						// Click on "0"?
						if (yPos >= 4)
						{
							if (!xPos || xPos > 1) goto nothing2;
							xPos = 0;
						}
						else
						{
							// The first row is the value btn, clear, and perhaps Cancel
							if (!yPos)
							{
								if (!(ctlflags & GUICFLAG_NUMPAD_CANCEL) && xPos > 1) goto nothing2;
								xPos += 10;
							}
							else
								xPos += (((3 - yPos) * 3) + 1);
						}

						app->Shared.SelectedSubCtl = (unsigned char)xPos;
						goto out;
					}

					// =========================================
					case GUI_ARROWS_TYPE:
					{
						// Set SelectedSubCtl to 1 if usr clicked up arrow, or 0 for down. Note:
						// This doesn't change the "Value" -- it simply identifies what component has been
						// activated
						app->Shared.SelectedSubCtl = (xPos >= ((box.Right - box.Left)/2)) ? 1 : 0;

						goto out;
					}

					// =========================================
					case GUI_EDIT_TYPE:
					case GUI_DOC_TYPE: // Canvas area. Not up/down arrows
					case GUI_AREA_TYPE:
					{
out:					memcpy(&app->Shared.Mouse, &mouse, sizeof(GUIMOUSE));

out2:					return ctl;
					}

					// ==================== PUSH, RADIO, CHECK
					default:
					{
						register uint16_t    val;

						set_ctl_font(app, ctlflags);

						// Compact horiz layout
						if (!(ctlflags & GUICFLAG_VERTICAL))
						{
							if (GuiCtlTypeIsF(ctlflags, GUI_PUSH_TYPE))
								val = xPos / ((box.Right - box.Left) / ((GUICTL_PUSH *)ctl)->NumOfLabels);
							else
							{
								register uint16_t       padding;

								yPos = val = 0;
								padding = getMetric(app, GUIMETRIC_CHECKBOX|GUIMETRIC_XBORDER);
								do
								{
									{
									register uint32_t		save;

									save = app->Shared.Command;   // temp save because we alter it below
									app->Shared.Command = GUICMD_GET_STR;
									app->Shared.StrCount = val;
									app->Shared.SelectedCtl = ctl;
									if (sendToCmdFunc(app))
									{
										app->Shared.Command = save;
										goto notC;
									}
									app->Shared.Command = save;
									}

									{
									register const char *   label;

									label = app->Shared.Buffer;
									if (*label != ' ' || label[1])
									{
										while (*label && *label <= ' ') label++;
										yPos += GuiTextWidth(app, win, label) + padding;
										if (xPos < yPos) goto store;
									}
									}

									yPos += getMetric(app, GUIMETRIC_CHECKBETWEEN);
									if (xPos < yPos) goto nothing;
								} while (++val <= ((GUICTL_CHECK *)ctl)->NumOfLabels);
							}
						}
						// Vertical layout
						else
						{
							val = GUIMETRIC_CHECKBOX|GUIMETRIC_YBORDER;
							if (GuiCtlTypeIsF(ctlflags, GUI_PUSH_TYPE)) val = (ctlflags & GUICFLAG_SMALLTEXT) ?
									GUIMETRIC_BUTTONSMALL|GUIMETRIC_YBORDER : GUIMETRIC_BUTTON|GUIMETRIC_YBORDER;
							val = yPos / getMetric(app, val);
						}

						if (guiCtlIsPreset(win, ctl))
						{
							// For presets, we store the btn id (a GUIBTN_xxx constant),
							// in GUICTL->Select. But check that the btn exists in PresetMask
							if ((val = index_to_presetId(ctl, val)) < 32)
							{
								check_for_preset(app, mouse.ButtonNum);
								goto store;
							}
						}

						else if (val < ((GUICTL_RADIO *)ctl)->NumOfLabels)
						{
							// Set SelectedSubCtl to button selected, where 0 is first, 1 = second, etc.
store:					app->Shared.SelectedSubCtl = (unsigned char)val;
							goto out;
						}
					}
				}

				goto nothing2;
			}	// Click within the ctl's area
			else
			{
				register uint16_t    arrowHeight, key;

				// For an EDIT GUICTL, see if the click was on its label
				if (GuiCtlTypeIsF(ctlflags, GUI_EDIT_TYPE))
				{
					if (yPos >= box.Top && yPos < box.Bottom && xPos < box.Left && xPos > box.Left - ((GUICTL_EDIT *)ctl)->LabelWidth) goto nothing2;
				}

				// If a LIST/DOC/AREA, check for a click on the UP or DOWN arrows (below the ctl's area)
				else if ((arrowHeight = arrows_size(app, ctlflags)))
				{
					if (yPos <= box.Bottom + arrowHeight)
					{
						if (xPos >= box.Right - arrowHeight)
						{
							// Do this translation only for LEFT mouse button
							if (mouse.ButtonNum != 1 || !(ctlflags & GUICFLAG_DOWN_ARROW)) goto nothing2;
							arrowHeight = XK_Page_Down;
							key = GUIMSG_ACTION_PAGE_DOWN;
							goto respond;
						}
						if (xPos < box.X + arrowHeight)
						{
							if (mouse.ButtonNum != 1 || !(ctlflags & GUICFLAG_UP_ARROW)) goto nothing2;
							arrowHeight = XK_Page_Up;
							key = GUIMSG_ACTION_PAGE_UP;
respond:					app->Shared.Key.RawKey = arrowHeight;
							app->Shared.Command = GUIMSG_TYPE_KEY_ON|key;
							app->Shared.Key.Key = key;
							app->Shared.Key.Keycap = app->DClickFlag = 0;
							goto out2;
						}
					}
				}
			}

notC:		if (ctl == &win->LowerBtnsCtl.Ctl) goto again;
			if (ctl == &win->UpperBtnsCtl.Ctl) goto lower;

			// Next ctl
		} while ((ctl = ctl->Next));
	} // if (ctl)

	// GuiCtlSelectXY sometimes sets "app->Shared.SelectedCtl" but not "ctl". For example if user
	// clicks on a list box but not an actual item in it, SelectedCtl is set to the
	// GUICTL_LIST *, but GuiCtlSelectXY returns 0. This lets the caller know if the
	// user clicked on a ctl (SelectedCtl != 0), but not an active area (ctl = 0)
nothing:
	app->Shared.SelectedCtl = 0;
	app->Shared.SelectedSubCtl = 0;
nothing2:
	ctl = 0;
	goto out;
}


/******************* index_to_presetId() ************
 * For a preset btn, translates a button index to a GUIBTN_xxx constant.
 */

static unsigned char index_to_presetId(register GUICTL * ctl, register unsigned char index)
{
	register uint32_t    mask;
	register unsigned char  id;

	id = 0;
	mask = ctl->PresetMask;
	while (mask)
	{
		if ((mask & 1) && index-- == 0) break;
		mask >>= 1;
		id++;
	}

	return id;
}
















// ========================
// Drawing routines.
// ========================

#pragma pack(1)

typedef struct {
	GUIBOX		Level;
	union {
	GUIAREA		Area;
	GUICHECKBOX	Check;
	};
	GUIPOINT		Win;
} CTLDRAWPARAMS;

typedef struct {
	GUIBOX		Level;
	GUIAREA		Area;
	uint16_t		OrigRight, OrigTop, OrigBottom;
	GUIPOINT		Win;
	int16_t		CompensationX, CompensationY;
} RESIZEPARAMS;

#pragma pack()

static GUICTL * get_next_resizing(GUIAPPHANDLE app, register RESIZEPARAMS * params)
{
	register GUICTL * ctl;
	GUIWINHANDLE		win;
	GUICTL *				nextCtl;

	win = app->Shared.Window;

	// Find the next resizeable ctl lower than (> Y) the previously drawn AREA
	// and/or to the left (> X). Also "move" any ctls that are affected by the
	// growth/shrinkage of any resizeable we previously finished resizing (below).
	// NOTE: This algorithm depends upon the condition that no ctls are allowed
	// to overlap

//	ctl = app->GroupStackIndex ? app->GroupStack[app->GroupStackIndex].GroupCtl->Child : win->Ctls;
	ctl = win->Ctls;
	nextCtl = 0;
	do
	{
		register uint32_t    flags;

		flags = ctl->Flags;

		// Not already processed?
		if (!(flags & GUICFLAG_RESERVED))
		{
			// Adjust XY relative to any prev AREA/LIST
			if (ctl->Y < params->OrigTop)
proc:			ctl->Flags |= GUICFLAG_RESERVED;
			else
			{
				if (ctl->Y < params->OrigBottom)
				{
					if (ctl->X < params->OrigRight) goto proc;
					ctl->X += params->CompensationX;
				}
				else /* if (ctl->X < params->OrigRight) */
					ctl->Y += params->CompensationY;

				ctl->Flags |= GUICFLAG_VALUE_CHANGE;

				// A resizeable area? Next to be drawn?
				if (GuiCtlTypeF(flags) >= GUI_LIST_TYPE && GuiCtlTypeF(flags) <= GUI_GROUPBOX_TYPE &&
					(!nextCtl || ctl->Y < nextCtl->Y || (ctl->Y == nextCtl->Y && ctl->X < nextCtl->X)) &&
					// If not resizeable, ignore it
					(flags & (GUICFLAG_X_EXPAND|GUICFLAG_Y_EXPAND)))
				{
					nextCtl = ctl;
				}
			}
		}
	} while ((ctl = ctl->Next));

	return nextCtl;
}

/****************** resize_ctls() *******************
 * Calls each resizeable ctl's CmdFunc() to query its
 * needed size, and moves other ctls as necessary to
 * avoid overlapping ctls.
 *
 * NOTE: Does not draw the ctls. Only sets size/position.
 */

static void resize_ctls(GUIAPPHANDLE app, GUICTL * justOne)
{
	GUIWINHANDLE				win;
	register GUICTL *       ctl;
	RESIZEPARAMS				params;

	win = app->Shared.Window;

	// Adjust ctls' sizes (but don't draw)
//	if (win->InternalFlags & GUIWFLAG_HAS_SIZEABLE)
	{
		memset(&params, 0, sizeof(RESIZEPARAMS));
		app->GroupParseFlags = GROUPFLAG_INC_UPPER;
		init_groupstack(app, &params.Level);
		app->GroupStack[0].ParentCurrRight = app->GroupStack[0].ParentCurrBottom = 0;
		get_win_rb(app, &params.Win);

		#if defined(DEBUG_CTL_RESIZE)
		printf("resize_ctls()\r\n\tUpper=%u WinWidth=%u XBorder=%u WinHeight=%u YBorder=%u\r\n", params.Level.Y, win->WinPos.Width, params.Win.X, win->WinPos.Height, params.Win.Y);
		#endif

		if ((app->Shared.SelectedCtl = justOne))
		{
			if (!findCtlInList(app, win->Ctls, (GUIPOINT *)&params.Level)) return;
			goto got_it;
		}

		// Find the next AREA/LIST/DOC ctl lower (> Y) than the previously drawn AREA
		// and/or to the left (> X). Also "move" any ctls that are affected by the
		// growth/shrinkage of any list/doc/area we just finished resizing (below)
		while ((ctl = get_next_resizing(app, &params)) && !justOne)
		{
			register uint32_t    flags;

			app->Shared.SelectedCtl = ctl;

got_it:	flags = ctl->Flags;

			ctl->Flags |= GUICFLAG_RESERVED;

			// Temp save the ctl's width/height pre-resizing
			params.OrigRight = ctl->Width;
			params.OrigBottom = ctl->Height;

			// Assume width or height not resizeable. So default is ctl's current dimensions
			params.Area.Box.Left = params.Level.X + ctl->X;
			params.Area.Box.Top = params.Level.Y + ctl->Y;
			params.Area.Box.Right = params.OrigRight;
			params.Area.Box.Bottom = params.OrigBottom;

			list_get_cnt(app, &params.Area);

			#if defined(DEBUG_CTL_RESIZE)
			printf("\tInitial size {L=%u R=%u T=%u B=%u} W=%u H=%u\r\n", params.Area.Box.Left, params.Area.Box.Left + params.OrigRight,
				params.Area.Box.Top, params.Area.Box.Top + params.OrigBottom, params.OrigRight, params.OrigBottom);
			#endif

			// If it's hidden, collapse it to use 0 space, and allow other ctls to
			// move into that area
			if ((flags & GUICFLAG_HIDE) || (params.Win.X <= params.Area.Box.Left) || (params.Win.Y <= params.Area.Box.Top))
			{
 shrink:		if (flags & GUICFLAG_X_EXPAND) ctl->Width = 0;
				if (flags & GUICFLAG_Y_EXPAND) ctl->Height = 0;
			}
			else
			{
				uint16_t    lineHeight;

				// Pass the ctl's CmdFunc the remaining available area of the window as so:
				//
				// GUICTL->X =  		Left X absolute position
				// GUICTL_>Y =   		Top Y absolute position + GUIMETRIC_Y_UPPER
				// GUICTL->Width =	(window's width - GUIMETRIC_XBORDER) - GUICTL->X
				// GUICTL->Height =  (window's height - GUIMETRIC_PRESET_YSPACE) - GUICTL->Y
				//
				// NOTE: If width not resizeable, then width is limited to the ctl's
				// current width. Ditto height
				if (flags & GUICFLAG_X_EXPAND) ctl->Width = params.Win.X - params.Area.Box.Left;
				if (flags & GUICFLAG_Y_EXPAND) ctl->Height = params.Win.Y - params.Area.Box.Top;

				// Make sure we have room for the 2 arrows below the ctl
				lineHeight = arrows_size(app, ctl->Flags);
				if (ctl->Height < lineHeight)
				{
					#if defined(DEBUG_CTL_RESIZE)
					printf("\tNot enough room for arrows. Arrowsize=%u Freespace=%u\r\n", lineHeight, ctl->Height);
					#endif
					goto shrink;
				}
				ctl->Height -= lineHeight;

				// Offer app the max amount of space
				params.Area.Box.Right = params.Area.Box.Left + ctl->Width;
				params.Area.Box.Bottom = ctl->Height;

				lineHeight = set_ctl_font(app, flags);

				// LIST/DOC prefer the height to be evenly divisible by font height. The app must not draw a
				// line partially obscured by the bottom of the ctl. Otherwise, GuiCtlSelectXY algorithm
				// (mouse selection) and scrolling doesn't work right
				if (GuiCtlTypeF(flags) < GUI_AREA_TYPE)
				{
					register uint16_t    itemHeight;

					((GUICTL_LIST *)ctl)->List.LineHeight = lineHeight;

					// Round height down to even # of lines
					ctl->Height = params.Area.Box.Bottom = (params.Area.Box.Bottom / lineHeight) * lineHeight;

					// Calc how many items fit in the avail space. Skip if list can't expand, since we're using
					// this info only to optimize any resizing. Note: Can't do this if GUILIST->NumOfItems
					// = 0. In that case, assume a single column list
					if (GuiCtlTypeIsF(flags, GUI_LIST_TYPE) && ((GUICTL_LIST *)ctl)->List.NumOfItems && (flags & (GUICFLAG_Y_EXPAND|GUICFLAG_X_EXPAND)))
					{
						itemHeight = getMaxItems(app, &(((GUICTL_LIST *)ctl)->List), (GUIPOINT *)&ctl->Width);

						// If not enough LIST items to fill the available space, subtract area
						// from the bottom (so we don't waste space). But leave GUICTL Width/Height
						// set to max possible, with blank area)
						if (((GUICTL_LIST *)ctl)->List.NumOfItems < itemHeight)
						{
							itemHeight = ((GUICTL_LIST *)ctl)->List.NumOfItems / app->Postpone.TempColumns;
							if (((GUICTL_LIST *)ctl)->List.NumOfItems % app->Postpone.TempColumns) itemHeight++;
							params.Area.Box.Bottom = itemHeight * lineHeight;
						}
					}
				}

				params.Area.Box.Bottom += params.Area.Box.Top;

				#if defined(DEBUG_CTL_RESIZE)
				printf("\tcmdfunc passed {L=%u R=%u T=%u B=%u} Width=%u Height=%u\r\n", params.Area.Box.Left, params.Area.Box.Right,
				params.Area.Box.Top, params.Area.Box.Bottom, ctl->Width, ctl->Height);
				#endif

				// Send GUICMD_RESIZE cmd to tell app we need it to report how much of the
				// remaining window area it plans to consume. App reports space used by setting
				// GUICTL->Width and Height
//				app->Shared.Window = win;
				app->Shared.Command = GUICMD_RESIZE;
				app->Shared.Area = &params.Area;
				if (GuiCtlTypeIsF(flags, GUI_LIST_TYPE))
					listCtlDraw(app);
				else
				{
					if (flags & GUICFLAG_CMD_FUNC)
						(ctl->CmdFunc)(win->AppData, app);
					if (GuiCtlTypeIsF(flags, GUI_DOC_TYPE))
					{
						// If a Help window, use the entire available free space
						docDraw(app);
					}
				}

				#if defined(DEBUG_CTL_RESIZE)
				printf("\tcmdfunc returned {L=%u R=%u T=%u B=%u} Width=%u Height=%u\r\n", params.Area.Box.Left, params.Area.Box.Right,
				params.Area.Box.Top, params.Area.Box.Bottom, ctl->Width, ctl->Height);
				#endif

				// Get width consumed by app. Error-check it
				params.Area.Box.Right = params.Win.X - params.Area.Box.Left;
				if (ctl->Width > params.Area.Box.Right) ctl->Width = params.Area.Box.Right;

				// Get height consumed
				params.Area.Box.Bottom = params.Win.Y - params.Area.Box.Top;
				if (ctl->Height > params.Area.Box.Bottom) ctl->Height = params.Area.Box.Bottom;
				ctl->Height -= arrows_size(app, ctl->Flags);
			}

			// Get the difference between the old and new size. We need this info to
			// "move" other ctls to accomodate the growth/shrinkage
			params.CompensationX = params.CompensationY = 0;
			if (flags & GUICFLAG_Y_EXPAND) params.CompensationY = (int16_t)ctl->Height - (int16_t)params.OrigBottom;
			if (flags & GUICFLAG_X_EXPAND) params.CompensationX = (int16_t)ctl->Width - (int16_t)params.OrigRight;

			#if defined(DEBUG_CTL_RESIZE)
			printf("\txcomp=%d (%u - %u), ycomp=%d (%u - %u)\r\n",
					params.CompensationX, ctl->Width, params.OrigRight,
					params.CompensationY, ctl->Height, params.OrigBottom);
			#endif

			// Where we start looking for the next resizeable ctl
			params.OrigRight += ctl->X;
			params.OrigTop = ctl->Y;
			params.OrigBottom += params.OrigTop;

			// Mark this ctl processed, so we don't resize it again in this loop. Then
			// find the next ctl to resize, and also move all other affected ctls
			ctl->Flags |= (GUICFLAG_RESERVED|GUICFLAG_VALUE_CHANGE);
		}

		// Clear GUICFLAG_RESERVED
		clearCtlFlags(win->Ctls, GUICFLAG_RESERVED);
	}
}


/******************* GuiWinRect() ******************
 * Draws a rectangle in current window.
 *
 * GUIAPP->Window must be set.
 *
 * If color = COLOR_BACKGROUND, then GuiWinRect simply
 * blanks out the area specified by "rect". If "rect"
 * is 0, blanks out the entire window.
 *
 * Uses GUIBOX->Width and Height. If GUIRECT_USE_RIGHT_BOTTOM,
 * uses GUIBOX->Right and Bottom instead.
 */

void GuiWinRect(GUIAPPHANDLE app, GUIBOX * rect, uint32_t color)
{
	register GUIWINHANDLE   win;
	register cairo_t *      currentCairo;
	register uint32_t			width, height;

	if ((win = check_valid_win(app, app->Shared.Window)) && (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS))
	{
		currentCairo = win->CairoGraphics;

		if (!rect)
		{
			setColor(win, color);
			cairo_paint(currentCairo);
		}
		else
		{
			width = rect->Width;
			height = rect->Height;
			if (color & GUIRECT_USE_RIGHT_BOTTOM)
			{
				color &= ~GUIRECT_USE_RIGHT_BOTTOM;
				width -= rect->Left;
				height -= rect->Top;
			}

			setColor(win, color >> 4);
			cairo_rectangle(currentCairo, rect->X, rect->Y, width, height);
			if (!color) goto fill;
			cairo_stroke(currentCairo);

			if (color & (GUIRECT_COLOR_BLANK|0x0000000f))
			{
				setColor(win, color);
				cairo_rectangle(currentCairo, rect->X + 1, rect->Y + 1, width - 2, height - 2);
fill:			cairo_fill(currentCairo);
			}
		}
	}
}




/******************* GuiWinUpdate() ******************
 * Invalidates the entire area of window, thereby causing an
 * Expose message to be sent to it.
 *
 * GUIAPP->Window =     GUIWIN for window containing ctls.
 * drawFlags = A bitmask of the desired GUIWFLAG_DRAW_xxx values OR'ed together.
 *             If 0, then redraws everything except custom drawing.
 *
 * RETURNS: Bitmask of GUIWFLAG_DRAW_xxx flags that are scheduled
 * for this window.
 */

uint32_t GuiWinUpdate(GUIAPPHANDLE app, GUIWINHANDLE winPtr, uint32_t drawFlags)
{
	register GUIWINHANDLE         win;

	win = getGuiWin(app, winPtr);
	if (!drawFlags) drawFlags = GUIWFLAG_DRAW_ALL;
	#if defined(DEBUG_WINDOW_DRAW)
	if (drawFlags & ~GUIWFLAG_DRAW_ALL_CUSTOM)
	{
		printf("ERROR: Illegal flags passed to GuiWinUpdate - ");
		prt_flags(drawFlags & ~GUIWFLAG_DRAW_ALL_CUSTOM, WinIFlagsStrs);
		printf(".\r\n");
	}
	#endif
	SUBMIT_UPDATE(app, win, filter_flags(win, drawFlags), "GuiWinUpdate");
	return win->InternalFlags & GUIWFLAG_DRAW_ALL_CUSTOM;
}


#if defined(DEBUG_WINDOW_DRAW)
static void submit_update(register GUIAPPHANDLE app, register GUIWINHANDLE win, uint32_t flags, const char * funcname)
#else
static void submit_update(register GUIAPPHANDLE app, register GUIWINHANDLE win, uint32_t flags)
#endif
{
	if (flags)
	{
		// Don't send any expose msg if GUIWFLAG_RECYCLED flag is set, since submit_update will get called
		// when app finally calls GuiAppGetMsg -- to redraw the entire window contents.
		// Let GuiAppGetMsg know that this window needs redrawing. We do this by sending a xexpose message to
		// our own window, but only if there isn't one already posted for this window. There's no pending
		// msg if no draw flag bits are set
		if (!(win->InternalFlags & (GUIWFLAG_DRAW_ALL_CUSTOM|GUIWFLAG_DRAW_RESIZE|GUIWFLAG_RECYCLED)))
		{
			XExposeEvent   ev;

			ev.type = Expose;
			ev.display = app->XDisplay;
			ev.window = win->BaseWindow;
			ev.x = ev.y = ev.count = 0;
			ev.width = ev.height = 1;
			XSendEvent(app->XDisplay, win->BaseWindow, 0, ExposureMask, (XEvent *)&ev);

			#if defined(DEBUG_WINDOW_DRAW)
			printf("\t%s() sent an XExpose msg for ", funcname);
			prt_flags(flags, RedrawFlagNames);
			printf(".\r\n");
			#endif
		}
		#if defined(DEBUG_WINDOW_DRAW)
		else
		{
 			printf("\t%s() set ", funcname);
			prt_flags(flags, RedrawFlagNames);
			printf(". No XExpose msg sent due to %s.\r\n", (win->InternalFlags & GUIWFLAG_RECYCLED) ? "GUIWFLAG_RECYCLED" : "already queued msg");
		}
		#endif

//		win->InternalFlags |= (flags & (GUIWFLAG_DRAW_ALL_CUSTOM|GUIWFLAG_PANEL_FORMAT|GUIWFLAG_BANNER_ERASE|GUIWFLAG_DRAW_CLIP|GUIWFLAG_DRAW_RESIZE|GUIWFLAG_RECYCLED));
		win->InternalFlags |= flags;
	}

	#if defined(DEBUG_WINDOW_DRAW)
	else
		printf("\t%s() passed 0 flags to submit_update().\r\n", funcname);
	#endif
}




/******************* GuiWinAreaUpdate() ******************
 * Invalidates the specified area of window.
 *
 * GUIAPP->Window must be set.
  *
 * Uses GUIBOX->Width and Height.
 */

void GuiWinAreaUpdate(GUIAPPHANDLE app, GUIBOX * box)
{
	register GUIWINHANDLE   win;

	win = app->Shared.Window;

	// Invalidate everything (ctls/Banner/panel/presetbtns) within this area of
	// the window, but not the blank areas (ie, don't set GUIWFLAG_DRAW_BACKGROUND,
	// nor invalidate the entire window)
	SUBMIT_UPDATE(app, win, markCtlsInsideArea(app, box ? box : &win->WinPos), "GuiWinAreaUpdate");
}




static unsigned char chkPreset(GUIWINHANDLE win, register GUICTL_PUSH * btn, register GUIBOX * match)
{
	if (!btn->NumOfLabels || btn->Ctl.X >= match->Right || match->Left >= btn->Ctl.X + btn->Ctl.Width || btn->Ctl.Y >= match->Bottom || match->Top >= btn->Ctl.Y + btn->Ctl.Height)
		return 0;
	btn->Ctl.PresetUpdateMask = 0xffffffff;
	return (btn == &win->UpperBtnsCtl) ? GUIWFLAG_DRAW_UPPER : GUIWFLAG_DRAW_LOWER;
}



/****************** markCtlsInsideArea() *****************
 * Marks for drawing all the window components that are
 * located (intersect) the area specified by "match".
 *
 * GUIAPP->Window
 *
 * Uses GUIBOX->Right and Bottom.
 */

static uint32_t markCtlsInsideArea(register GUIAPPHANDLE app, register GUIBOX * match)
{
	GUIWINHANDLE			win;
	GUIBOX               box;
	GUIBOX					level;
	register uint32_t    update;
	register GUICTL *    ctl;

	win = app->Shared.Window;

	update = 0;

	app->GroupParseFlags = GROUPFLAG_INC_UPPER;
	init_groupstack(app, &level);

	if (match->Top < app->GroupStack[0].MainLevel.Y)
	{
		if (win->Panel && match->Top <= getMetric(app, GUIMETRIC_PANELHEIGHT))
		{
			level.X = panel_right_edge(app, win);
			if (match->Left < level.X) update = GUIWFLAG_DRAW_PANEL;

			// See if the panel reserve area and/or closebox needs redrawing
			if (win->PanelReserve && match->Right >= level.X)
				update |= GUIWFLAG_DRAW_PANEL_CUSTOM|GUIWFLAG_DRAW_CLOSEBOX;
		}

		// Upper presets?
		update |= chkPreset(win, &win->UpperBtnsCtl, match);

		// Banner?
		if (win->Banner.Text && match->Bottom >= win->BannerArea.Top) update |= GUIWFLAG_DRAW_BANNER;
	}

	if (match->Bottom >= app->GroupStack[0].MainLevel.Y)
	{
		// Lower presets?
		update |= chkPreset(win, &win->LowerBtnsCtl, match);

		ctl = win->Ctls;

group:
		while (ctl)
		{
			register uint32_t    flags;

			flags = ctl->Flags;
			if (!(flags & GUICFLAG_HIDE))
			{
				box.Left = ctl->X + level.X;
				box.Top = ctl->Y + level.Y;
				box.Right = box.Left + ctl->Width;
				box.Bottom = box.Top + ctl->Height;

				if (box.Left > match->Right || match->Left > box.Right || box.Y > match->Bottom || match->Y > box.Bottom) goto next;

				update |= GUIWFLAG_DRAW_CTLS;
				if (GuiCtlIsGroupF(flags))
				{
					ctl->Flags |= GUICFLAG_SEL_CHANGE;			// Draw GROUPBOX, but don't redraw children unless they're marked VALUE_CHANGE
					app->GroupStack[++app->GroupStackIndex].GroupCtl = (GUICTL_GROUPBOX *)ctl;
					add_group_offsets(app, (GUIPOINT *)&level);
					ctl = ((GUICTL_GROUPBOX *)ctl)->Child;
					goto group;
				}

				ctl->Flags |= GUICFLAG_VALUE_CHANGE;
			}

next:		ctl = ctl->Next;
		}

		if (app->GroupStackIndex)
		{
			ctl = (GUICTL *)app->GroupStack[app->GroupStackIndex--].GroupCtl;
			add_group_offsets(app, (GUIPOINT *)&level);
			goto next;
		}
	}

	return update;
}

/********************** draw_close() *******************
 * Draws the custom "Window close box" for windows
 * without a titlebar.
 */

static void draw_close(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	// Draw close box if no titlebar
	if (win->InternalFlags & GUIWFLAG_NOTITLEBAR)
	{
		#if defined(DEBUG_WINDOW_DRAW)
		printf("draw_close()\r\n\tDrawing window close box.\r\n");
		#endif
		setColor(win, GUICOLOR_BLACK);
		GuiTextSetSmall(app, win);
		GuiTextDraw(app, win->WinPos.Width - getMetric(app, GUIMETRIC_WINDOWCLOSE), 4, &TestStr[2]);
	}
}

#if 0
static void guiCtlDrawStart(GUIAPPHANDLE app)
{
}

static void guiCtlDrawEnd(GUIAPPHANDLE app)
{
}
#endif
/*
static void expand_labelbox(register GUIAPPHANDLE app, register GUICTL * ctl, GUIBOX * box)
{
	register uint16_t    val;

	val = getMetric(app, GUIMETRIC_GRPTEXT);
	box->Y -= val;
	box->Height += getMetric(app, GUIMETRIC_YBORDER) + val;
	val = getMetric(app, GUIMETRIC_XBORDER);
	box->Width += (val << 1);
	box->X -= val;
}
*/

static void remove_labelbox(register GUIAPPHANDLE app, register GUIBOX * box)
{
	register uint16_t		adjust;

	box->Top += getMetric(app, GUIMETRIC_GRPTEXT);
	box->Bottom -= getMetric(app, GUIMETRIC_YBORDER);
	adjust = getMetric(app, GUIMETRIC_XBORDER);
	box->Right -= adjust;
	box->Left += adjust;
}

/************** get_one_ctl_width() **************
 * For PUSH, CHECK, or RADIO LABEL that have a
 * group of buttons, arranged horizontally, this
 * returns the width of one btn (from the width of
 * the entire group).
 */

static uint16_t get_one_ctl_width(GUIAPPHANDLE app, register GUICTL * ctl)
{
	register uint16_t widestLabel, numOfLabels;

	widestLabel = ctl->Width;
	if (ctl->Flags & GUICFLAG_LABELBOX) widestLabel -= (getMetric(app, GUIMETRIC_XBORDER) << 1);
	if (!(ctl->Flags & GUICFLAG_VERTICAL) && (numOfLabels = ((GUICTL_PUSH *)ctl)->NumOfLabels) > 1)
		widestLabel = (widestLabel - ((numOfLabels - 1) * getMetric(app, GUIMETRIC_XSPACE))) / numOfLabels;

	return widestLabel;
}

static void add_margin(register GUIAPPHANDLE app, register GUIPOINT * pt)
{
	pt->X += getMetric(app, GUIMETRIC_XBORDER);
	pt->Y += getMetric(app, GUIMETRIC_YBORDER);
}


// ============= GROUPBOX Stack ===========

static GUICTL * push_groupbox(register GUIAPPHANDLE app, register GUICTL_GROUPBOX * groupCtl, register GUIBOX * level)
{
	// We can push the groupbox only if it has some linked child
	// GUICTLs. If it's an empty group, we just pretend
	// it doesn't exist, and instead return the "Next" ctl
	if (groupCtl->Child)
	{
		// Save the current level's Right and Bottom absolute offsets so far,
		// so we can restore/update when we descend out of this new group
		app->GroupStack[app->GroupStackIndex].ParentCurrRight = level->Right;
		app->GroupStack[app->GroupStackIndex].ParentCurrBottom = level->Bottom;

		// Inc our stack index (alloc another GROUPLEVEL), and push the groupbox on
		// the stack. This is also where we later resume processing the parent (GROUPBOX->Next)
		app->GroupStack[++app->GroupStackIndex].GroupCtl = groupCtl;

		// Add the XY offsets of the current chain of groupboxes (including the one we just encountered)
		// to get the absolute XY of the new groupbox
		add_group_offsets(app, (GUIPOINT *)level);

		// Every group has a small margin on its 4 edges (ie, a border). Except for INVISIBLE GROUPBOX.
		// So initially let's start with a left margin, since our scaling algorithm works from left to
		// right. And a top margin since we work from top to bottom
		level->Right = level->X;
		level->Bottom = level->Y;
		if (!(groupCtl->Ctl.Flags & GUICFLAG_INVISIBLE))
		{
			level->Right += getMetric(app, GUIMETRIC_XBORDER);
			level->Bottom += getMetric(app, GUIMETRIC_GRPTEXT);
		}

		// Return the new group's first child
		return groupCtl->Child;
	}

	return groupCtl->Ctl.Next;
}

static void add_group_offsets(register GUIAPPHANDLE app, register GUIPOINT * pt)
{
	register GUICTL_GROUPBOX *	groupCtl;
	register GROUPLEVEL *		stackPtr;

	pt->X = pt->Y = 0;

	// Main level's upper margin is in first GroupStack[]'s MainLevel.X and Y
	if (app->GroupParseFlags & GROUPFLAG_INC_UPPER) pt->Y = app->GroupStack[0].MainLevel.Y;

	if (app->GroupStackIndex)
	{
		if (app->GroupParseFlags & GROUPFLAG_ABS)
			stackPtr = &app->GroupStack[app->GroupStackIndex];
		else
			stackPtr = &app->GroupStack[1];
		do
		{
			groupCtl = stackPtr->GroupCtl;
			pt->X += groupCtl->Ctl.X;
			pt->Y += groupCtl->Ctl.Y;
		} while (++stackPtr <= &app->GroupStack[app->GroupStackIndex]);
	}
}

static GUICTL * pop_groupbox(register GUIAPPHANDLE app, register GUIBOX * level, int16_t * compensation)
{
	register GUICTL_GROUPBOX *		groupCtl;

	if (app->GroupStackIndex)
	{
		// Retrieve the GUICTL_GROUPBOX we just finished processing
		groupCtl = app->GroupStack[app->GroupStackIndex].GroupCtl;

		// Reset GUIBOX->X and Y to group's upper left corner
		add_group_offsets(app, (GUIPOINT *)level);

		// Dispose of this GROUPLEVEL
		app->GroupStackIndex--;

		// Add in the Right/Bottom GROUPBOX border padding if not invisible
		if (!(groupCtl->Ctl.Flags & GUICFLAG_INVISIBLE)) add_margin(app, (GUIPOINT *)&level->Right);

		// Modify the GROUP Width/Height, and return the change in size
		if (app->GroupParseFlags & (GROUPFLAG_X_EXPAND|GROUPFLAG_Y_EXPAND))
		{
			register int16_t	width, height;

			if (app->GroupParseFlags & GROUPFLAG_X_EXPAND)
			{
				width = (int16_t)groupCtl->Ctl.Width;
				groupCtl->Ctl.Width = level->Right - level->X;
				groupCtl->Ctl.Width = test_lbox_width(app, (GUICTL *)groupCtl);
			}

			if (app->GroupParseFlags & GROUPFLAG_Y_EXPAND)
			{
				height = (int16_t)groupCtl->Ctl.Height;
				groupCtl->Ctl.Height = level->Bottom - level->Y;
			}

			// Get the amount we need to move all ctls to the left and/or below
			// the groupbox to account for any change in its size
			if (compensation)
			{
				compensation[0] = (int16_t)groupCtl->Ctl.Width - width;
				compensation[1] = (int16_t)groupCtl->Ctl.Height - height;
			}

			// Set GUIBOX->X and Y to parent group's upper left corner
			add_group_offsets(app, (GUIPOINT *)level);
			goto grow;
		}
	}
	else
	{
		// Main level
		groupCtl = 0;
		level->X = level->Y = 0;
		if (app->GroupParseFlags & GROUPFLAG_INC_UPPER) level->Y = app->GroupStack[0].MainLevel.Y;

		// Grow parent if necessary
		{
		register uint16_t	width, height;

grow:	width = app->GroupStack[app->GroupStackIndex].ParentCurrRight;
		height = app->GroupStack[app->GroupStackIndex].ParentCurrBottom;
		if (level->Right < width) level->Right = width;
		if (level->Bottom < height) level->Bottom = height;
		app->GroupStack[app->GroupStackIndex].ParentCurrRight = level->Right;
		app->GroupStack[app->GroupStackIndex].ParentCurrBottom = level->Bottom;
		}
	}

	return (GUICTL *)groupCtl;
}

static void init_groupstack(register GUIAPPHANDLE app, register GUIBOX * level)
{
	app->GroupStackIndex = 0;
	app->GroupStack[0].ParentCurrRight = app->GroupStack[0].MainLevel.X = getMetric(app, GUIMETRIC_XBORDER);
	app->GroupStack[0].ParentCurrBottom = app->GroupStack[0].MainLevel.Y = GuiGetMetric(app,
				(app->GroupParseFlags & GROUPFLAG_INC_UPPER) ? GUIMETRIC_Y_UPPER : GUIMETRIC_YBORDER);

	if (level)
	{
		level->Right = app->GroupStack[0].MainLevel.X;
		level->Bottom = app->GroupStack[0].MainLevel.Y;
		level->X = level->Y = 0;
		if (app->GroupParseFlags & GROUPFLAG_INC_UPPER) level->Y = app->GroupStack[0].MainLevel.Y;

//		if (app->GroupParseFlags & GROUPFLAG_ABS) level->X = level->Right;
//		if (app->GroupParseFlags & GROUPFLAG_INC_UPPER) level->Y = level->Bottom;
	}
}


/************** get_win_rb() **************
 * Gets the Y position of the window's bottom
 * border (ie, above any lower preset buttons),
 * and the X position of the right border.
 *
 * NOTE: Since the window's upper left corner is
 * {0,0} these coords can be interpreted as both
 * absolute and relative to upper left corner.
 */

static void get_win_rb(register GUIAPPHANDLE app, register GUIPOINT * pt)
{
	register GUIWINHANDLE win;

	win = app->Shared.Window;
	pt->X = win->WinPos.Width - getMetric(app, GUIMETRIC_XBORDER);
	pt->Y = win->WinPos.Height - (win->LowerBtnsCtl.NumOfLabels ? getMetric(app, GUIMETRIC_PRESET_YSPACE) : 0);
}

/*
 *
 * Uses GUIBOX->Right and Bottom.
 */
void GuiCtlDrawArrow(GUIAPPHANDLE app, GUIBOX * box, uint32_t flag)
{
	GUIWINHANDLE			win;
	register short       mid;
	register cairo_t *   currentCairo;

	if ((win = check_valid_win(app, app->Shared.Window)) && (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS))
	{
		currentCairo = win->CairoGraphics;
		mid = box->Left + ((box->Right - box->Left) >> 1);

		if (flag)
		{
			cairo_move_to(currentCairo, box->Left, box->Bottom);
			cairo_line_to(currentCairo, box->Right, box->Bottom);
			cairo_line_to(currentCairo, mid, box->Top);
			cairo_line_to(currentCairo, box->Left, box->Bottom);
		}
		else
		{
			cairo_move_to(currentCairo, box->Left, box->Top);
			cairo_line_to(currentCairo, box->Right, box->Top);
			cairo_line_to(currentCairo, mid, box->Bottom);
			cairo_line_to(currentCairo, box->Left, box->Top);
		}

		cairo_fill(currentCairo);
	}
}

static uint16_t group_label_width(register GUIAPPHANDLE app, register cairo_t * currentCairo)
{
	cairo_text_extents_t textExtents;

	cairo_set_font_size(currentCairo, app->SmallFontSize);
	cairo_text_extents(currentCairo, app->Shared.Buffer, &textExtents);
	return textExtents.width + ((app->GuiFont.CharWidth + app->GuiFont.QuarterWidth) * 2);
}

/*
 *
 * Uses GUIBOX->Right and Bottom.
 */
static void draw_groupbox(GUIAPPHANDLE app, register GUIAREA * area)
{
	GUIWINHANDLE			win;
	GUICTL *					ctl;
	register cairo_t *	currentCairo;
	register uint16_t    size, right;

	if (app->Shared.Buffer)
	{
		win = app->Shared.Window;
		ctl = app->Shared.SelectedCtl;
		currentCairo = win->CairoGraphics;
		right = area->Box.Right;

		size = group_label_width(app, currentCairo);

		// Draw the box with a blank area where the label will go
		if (right < size) right = size;
		setColor(win, ctl->Color);
		cairo_move_to(currentCairo, area->Box.Left + app->GuiFont.CharWidth, area->Box.Top + 6);
		cairo_line_to(currentCairo, area->Box.Left, area->Box.Top + 6);
		cairo_line_to(currentCairo, area->Box.Left, area->Box.Bottom);
		cairo_line_to(currentCairo, right, area->Box.Bottom);
		cairo_line_to(currentCairo, right, area->Box.Top + 6);
		cairo_line_to(currentCairo, area->Box.Left + size - app->GuiFont.CharWidth, area->Box.Top + 6);
		cairo_stroke(currentCairo);

		// Draw the label
		setColor(win, ctl->Color >> 4);
		cairo_move_to(currentCairo, area->Box.Left + app->GuiFont.CharWidth + app->GuiFont.QuarterWidth, area->Box.Top + (app->GuiFont.Height/2));
		cairo_show_text(currentCairo, app->Shared.Buffer);

		win->InternalFlags &= ~GUIWFLAG_SMALLTEXT;
		cairo_set_font_size(currentCairo, app->Shared.FontSize);
	}
}

/*
 *
 * Uses GUIBOX->Width and Height.
 */
static void blankArea(register GUIAPPHANDLE app, register GUIWINHANDLE win, register GUIBOX * box)
{
	setColor(win, GUICOLOR_BACKGROUND);
	cairo_rectangle(win->CairoGraphics, box->X - 1, box->Y - 1, box->Width + 2, box->Height + 2);
	cairo_fill(win->CairoGraphics);
}

static void guiDrawText(GUIAPPHANDLE app, register cairo_t * currentCairo, register uint16_t x, register uint16_t y, register const char * str)
{
	cairo_move_to(currentCairo, x, y + ((app->Shared.Window->InternalFlags & GUIWFLAG_SMALLTEXT) ? app->GuiFont.SmallHeightOffset : app->GuiFont.HeightOffset));
	cairo_show_text(currentCairo, str);
}

/*********************** draw_ctls() *********************
 * Draws a window's ctls.
 */

static void draw_ctls(GUIAPPHANDLE app)
{
	register GUICTL *       ctl;
	register cairo_t *   	currentCairo;
	CTLDRAWPARAMS				params;
	GUIWINHANDLE 				win;
	GUICTL_GROUPBOX *			groupBox;
	uint16_t						x, y;

	win = app->Shared.Window;

	// We use a stack of GROUPLEVELs to descend/ascend in/out of each
	// GROUP we encounter. This allows us to eschew making draw_ctls()
	// recursive, which is slower and blows up the stack.
	// Also, we need some bounds limits, to adjust each
	// ctl relative XY to absolute window XY, and do clipping
	memset(&params, 0, sizeof(CTLDRAWPARAMS));
	app->GroupParseFlags = GROUPFLAG_INC_UPPER;
	init_groupstack(app, &params.Level);
	get_win_rb(app, &params.Win);

	// Default font/size = Normal
	GuiTextSetLarge(app, win);
	setColor(win, GUICOLOR_BLACK);

	currentCairo = win->CairoGraphics;

#if defined(DEBUG_WINDOW_DRAW) || defined(DEBUG_CTL_DRAW)
	printf("draw_ctls()\r\n");
#endif
	ctl = win->Ctls;
	groupBox = 0;
	do
	{
		register uint32_t    flags;
		const char *         label;
		cairo_text_extents_t textExtents;

		// ==================
		// DRAW THE NEXT CTL
		// ==================
group:
		flags = ctl->Flags;

		// Convert ctl's relative XY coords (from upper-left corner of its groupbox)
		// to absolute (from the window's top-left corner, after allowing space consumed by
		// panelbar, Banner, and upper preset btns)
		params.Area.Box.Left = ctl->X + params.Level.X;
		params.Area.Box.Top = ctl->Y + params.Level.Y;

		// If it's offscreen, don't draw it
		if (params.Area.Box.Top >= params.Win.X || params.Area.Box.Left >= params.Win.X) goto next;

		params.Area.Box.Right = ctl->Width;
		params.Area.Box.Bottom = ctl->Height;

		// If the ctl is hidden, don't draw it. But if the ctl's GUICFLAG_VALUE_CHANGE set,
		// the app wants us to visually remove it from the screen without blanking
		// the entire window. So blank only its own area
		if (flags & GUICFLAG_HIDE)
		{
			if (flags & GUICFLAG_VALUE_CHANGE) blankArea(app, win, &params.Area.Box);
			goto next;
		}

		// Store in GUIAPP for other funcs we may call
		app->Shared.SelectedCtl = ctl;
		app->Shared.SelectedSubCtl = 0;

		// Let's sort out the SEL and VALUE CHANGE flags.
		//
		// If the ctl needs only a change to its color, then we can simply redraw right over its old contents. And
		// only the content actually changing color. We don't need to erase/fill any existing content not changing
		// color. There's no issue of the old content "bleeding through". To indicate this, we set only SEL_CHANGE.
		//
		// If the content changes beyond merely color change (ie a new value for the ctl), then there's an issue
		// of bleed from old content. We must redraw everything affected by the ctl's "value" change.
		// Content not affected by a value change does not need redraw (ie, any border around the ctl).  To
		// indicate this, we set only VALUE_CHANGE.
		//
		// If the entire ctl needs redrawing (ie, maybe due to a window resizing), then we clear both SEL and
		// VALUE flags to indicate a full redraw. (ie, the partial redraws aren't applicable). The window's entire
		// background will already be cleared, so we don't worry about old content. We simply redraw the ctl fully.
		//
		// NOTE: If this ctl is a groupbox marked for VALUE redraw, we need to force
		// all children to do a full redraw too (minus any background fill).

		// If the window's entire contents have already been erased, force the ctl to be fully redrawn
		if (win->DrawFlags & GUIWFLAG_DRAW_BACKGROUND) goto full;

		// Is this ctl a child of a group which was marked VALUE CHANGE? If so, force this ctl likewise
		if (groupBox && (groupBox->Ctl.Flags & GUICFLAG_VALUE_CHANGE))
		{
			if (GuiCtlIsGroupF(flags))
			{
				flags |= GUICFLAG_VALUE_CHANGE;
				goto box;
			}

full:    flags &= ~(GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE);
			if (GuiCtlHasNumOfLabels(ctl)) ((GUICTL_RADIO *)ctl)->UpdateMask = 0xff;
			goto setflg;
		}

		// If this ctl's value needs to be redrawn, but the entire window background wasn't erased,
		// then we may need to erase this ctl's old content
		if (flags & GUICFLAG_VALUE_CHANGE)
box:		flags &= ~GUICFLAG_SEL_CHANGE;

		// If this ctl isn't specifically marked for redraw, and this isn't a full window redraw, then skip
		// redrawing it. But if it's a GROUPBOX, we need to check all its children (unless the group is
		// hidden, which was tested above)
		if (!(flags & (GUICFLAG_SEL_CHANGE|GUICFLAG_VALUE_CHANGE)))
		{
			if ((flags & GUICTL_ENUM_MASK) != GUI_GROUPBOX_TYPE) goto next;

			// Set GUICFLAG_SEL_CHANGE to indicate not to redraw groupbox
			flags |= GUICFLAG_SEL_CHANGE;
		}

setflg:
		ctl->Flags = flags;

		// Change width/height to right/bottom
		params.Area.Box.Right += params.Area.Box.Left;
		params.Area.Box.Bottom += params.Area.Box.Top;

		// GROUPBOX
		if (GuiCtlIsGroupF(flags))
		{
			// Clear old content?
			if ((flags & (GUICFLAG_NO_AUTO_ERASE|GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE)) == GUICFLAG_VALUE_CHANGE) blankBox(app, win, &params.Area.Box);

			groupBox = (GUICTL_GROUPBOX *)ctl;

			// An invisible groupbox is useful for quickly hiding/showing a group of controls (by hiding/showing the groupbox itself),
			// without any visual rendering of the groupbox
			if (!(flags & (GUICFLAG_INVISIBLE|GUICFLAG_SEL_CHANGE)))
			{
				app->Shared.Command = GUICMD_GET_LABEL|GUICMD_GET_COLOR|GUICMD_DRAW;
				if (!sendToCmdFunc(app)) draw_groupbox(app, &params.Area);
			}

			// Push return point on stack
			app->GroupStack[++app->GroupStackIndex].GroupCtl = groupBox;

			// Set XY upper left corner to this GROUPBOX
			add_group_offsets(app, (GUIPOINT *)&params.Level);

			// Temporarily suspend drawing the current group's ctls. Instead, dive into this new (child)
			// groupbox, and draw its ctls. Later, we'll resume drawing its parent
			ctl = groupBox->Child;
			goto group;
		}

		// Draw any LABELBOX if a full window or full ctl redraw
		if (flags & GUICFLAG_LABELBOX)
		{
			if (!(flags & GUICFLAG_SEL_CHANGE))
			{
				register unsigned char tempcolor;

				tempcolor = ctl->Color; // temp save
				ctl->Color = ((GUICOLOR_DARKGREEN << 4) | GUICOLOR_DARKGRAY);
				app->Shared.Command = GUICMD_GET_LABEL|GUICMD_GET_COLOR|GUICMD_DRAW;
//				app->Shared.SelectedCtl = ctl;
				if (!sendToCmdFunc(app))
					draw_groupbox(app, &params.Area);
				else
				{
					cairo_rectangle(currentCairo, params.Area.Box.Left, params.Area.Box.Top, params.Area.Box.Right, params.Area.Box.Bottom);
					cairo_stroke(currentCairo);
				}
				ctl->Color = tempcolor; // restore
			}

			remove_labelbox(app, &params.Area.Box);
		}

		x = params.Area.Box.Left;
		y = params.Area.Box.Top;
		params.Area.XPos = params.Area.Box.Right - params.Area.Box.Left;
		params.Area.YPos = params.Area.Box.Bottom - params.Area.Box.Top;

		set_ctl_font(app, ctl->Flags);

		switch (flags & GUICTL_ENUM_MASK)
		{
			// =============================================
			case GUI_PUSH_TYPE:
			{
				register uint32_t       mask;
				register unsigned char  cnt;

				// Get width of 1 ctl (from the total width, with spacing)
				params.Area.Box.Right = get_one_ctl_width(app, ctl);
				params.Area.Box.Bottom = getMetric(app, (flags & GUICFLAG_SMALLTEXT) ? GUIMETRIC_BUTTONSMALL : GUIMETRIC_BUTTON) - 2;
				params.Area.Box.Top--;

				// Get which of the btns need updating
				mask = ((GUICTL_PUSH *)ctl)->UpdateMask;

				cnt = 0;
				do
				{
					// Does this btn need to be drawn?
					if (mask & 1)
					{
						// If NOSTRINGS, then display the btn's numeric IdNumber (plus 0-based ctl index) value as its label
//						if ((flags & (GUICFLAG_NOSTRINGS|GUICFLAG_CMD_FUNC)) == GUICFLAG_NOSTRINGS)
						if (flags & GUICFLAG_NOSTRINGS)
						{
							app->Shared.Buffer = label = &app->Shared.String[0];
							sprintf((char *)label, "%u", ctl->IdNumber + cnt);
						}
						else
						{
//							app->Shared.SelectedCtl = ctl;
							app->Shared.StrCount = cnt;
							app->Shared.Command = GUICMD_GET_STR|GUICMD_GET_COLOR|GUICMD_DRAW;
							if (sendToCmdFunc(app)) break;
							label = app->Shared.Buffer;
						}

						// Draw the btn, unless label is a single blank space. The app uses the
						// latter to omit a btn (and leave some space in a group)
						if (label[0] != ' ' || label[1])
							draw_btn_text(app, &params.Area.Box, flags);
						else if (flags & GUICFLAG_VALUE_CHANGE)
							blankArea(app, win, &params.Area.Box);
					}

					// For a group of btns, move to position of next
					if (!(flags & GUICFLAG_VERTICAL))
					{
						params.Area.Box.Left += params.Area.Box.Right + getMetric(app, GUIMETRIC_XSPACE);
						params.Area.Box.Top = y;
					}
					else
					{
						params.Area.Box.Left = x;
						params.Area.Box.Top += params.Area.Box.Bottom + getMetric(app, GUIMETRIC_YBORDER);
					}

				} while ((mask >>= 1) && (++cnt < ((GUICTL_PUSH *)ctl)->NumOfLabels));

resetupd:   // Reset update state to unchanged
				((GUICTL_RADIO *)ctl)->UpdateMask = 0;

				break;
			}

			// =============================================
			case GUI_CHECK_TYPE:
			{
				register unsigned char     mask, val;

				params.Check.HollowShadow = params.Check.HollowBox = params.Check.BoxColor = GUICOLOR_BLACK;
				params.Check.ShadowColor = GUICOLOR_DARKGRAY;
				params.Check.Width = params.Check.Height = getMetric(app, GUIMETRIC_CHECKBOX);
				mask = 0;

				do
				{
					app->Shared.StrCount = mask;
					app->Shared.Command = GUICMD_GET_STR|GUICMD_GET_COLOR|GUICMD_DRAW;
//					app->Shared.SelectedCtl = ctl;
					if (sendToCmdFunc(app)) break;
					label = app->Shared.Buffer;
					if (label[0] == ' ' && !label[1])
					{
						if (ctl->Flags & GUICFLAG_VALUE_CHANGE)
							blankArea(app, win, &params.Area.Box);
						goto schk;
					}

					// Does this btn need to be drawn?
					if (((GUICTL_CHECK *)ctl)->UpdateMask & (0x01 << mask))
					{
						val = ((GUICTL_CHECK *)ctl)->SelectMask;
						if (ctl->Flags & GUICFLAG_OFF_AS_ON) val ^= 0xff;
						params.Check.XColor = (val & (0x01 << mask)) ? GUICOLOR_BLUE : 0xff;
						GuiCtlDrawCheck(app, &params.Check);

						// Draw the label
						label = set_label_color(win, ctl, label, mask);
						params.Check.X += params.Check.Width + getMetric(app, GUIMETRIC_XBORDER);
						cairo_move_to(currentCairo, params.Check.X, params.Check.Y + 2 + app->GuiFont.HeightOffset);
						cairo_show_text(currentCairo, label);
					}
					else
schk:             params.Check.X += params.Check.Width + getMetric(app, GUIMETRIC_XBORDER);

					if (!(flags & GUICFLAG_VERTICAL))
						params.Check.X += GuiTextWidth(app, win, label) + getMetric(app, GUIMETRIC_CHECKBETWEEN);
					else
					{
						params.Check.X = x;
						params.Check.Y += params.Check.Height + getMetric(app, GUIMETRIC_YBORDER);
					}

				} while (++mask < ((GUICTL_CHECK *)ctl)->NumOfLabels);

				goto resetupd;
			}

			// =============================================
			case GUI_RADIO_TYPE:
			{
				register uint16_t       size;
				register unsigned char  btnNum;
				uint16_t                checkboxsize;

				checkboxsize = getMetric(app, GUIMETRIC_CHECKBOX);
				size = checkboxsize >> 1;
				btnNum = 0;

				do
				{
					app->Shared.Command = GUICMD_GET_STR|GUICMD_GET_COLOR|GUICMD_DRAW;
					app->Shared.StrCount = btnNum;
//					app->Shared.SelectedCtl = ctl;
					if (sendToCmdFunc(app)) break;
					label = app->Shared.Buffer;
					if (label[0] != ' ' || label[1])
					{
						if (((GUICTL_RADIO *)ctl)->UpdateMask & (1 << btnNum))
						{
							if (((GUICTL_RADIO *)ctl)->Select == btnNum)
							{
								setColor(win, GUICOLOR_BLUE);
								cairo_move_to(currentCairo, params.Area.Box.Left + size, params.Area.Box.Top + size);
								cairo_arc(currentCairo, params.Area.Box.Left + size, params.Area.Box.Top + size, size >> 1, 0, 2 * M_PI);
								cairo_fill(currentCairo);
							}

							// If not selected, erase the bullet if background wasn't erased
							else
							{
								if (flags & (GUICFLAG_SEL_CHANGE|GUICFLAG_VALUE_CHANGE))
								{
									setColor(win, GUICOLOR_BACKGROUND);
									cairo_rectangle(currentCairo, params.Area.Box.Left, params.Area.Box.Top, checkboxsize, checkboxsize);
									cairo_fill(currentCairo);
								}
								setColor(win, GUICOLOR_BLACK);
							}

							cairo_move_to(currentCairo, params.Area.Box.Left + checkboxsize, params.Area.Box.Top + size);
							cairo_arc(currentCairo, params.Area.Box.Left + size, params.Area.Box.Top + size, size, 0, 2 * M_PI);
							cairo_stroke(currentCairo);

							// Draw the label
							label = set_label_color(win, ctl, label, btnNum);
							cairo_move_to(currentCairo, params.Area.Box.Left + checkboxsize + getMetric(app, GUIMETRIC_XBORDER), params.Area.Box.Top + 2 + app->GuiFont.HeightOffset);
							cairo_show_text(currentCairo, label);
//                   cairo_stroke(currentCairo);
						}
					}
					else if (flags & GUICFLAG_VALUE_CHANGE)
						blankArea(app, win, &params.Area.Box);

					if (!(flags & GUICFLAG_VERTICAL))
						params.Area.Box.Left += GuiTextWidth(app, win, label) + getMetric(app, GUIMETRIC_CHECKBETWEEN|GUIMETRIC_XBORDER|GUIMETRIC_CHECKBOX);
					else
						params.Area.Box.Top += checkboxsize + getMetric(app, GUIMETRIC_YBORDER);

				} while (++btnNum < ((GUICTL_RADIO *)ctl)->NumOfLabels);

				goto resetupd;
			}

			// =============================================
			case GUI_ARROWS_TYPE:
			{
				register uint32_t       len;
				uint16_t                arrowsize, xspace;
				unsigned char           colorFlag;

				// Fill in the background area if the window was erased, or the value
				// changed. Exception: if app specified GUICFLAG_NO_AUTO_ERASE
				if (!(flags & (GUICFLAG_SEL_CHANGE|GUICFLAG_NO_AUTO_ERASE)))
				{
					setColor(win, ctl->Color);
					cairo_rectangle(currentCairo, params.Area.Box.Left, params.Area.Box.Top, params.Area.XPos, params.Area.YPos);
					cairo_fill(currentCairo);
				}

				colorFlag = (ctl == win->CurrentCtl && !(flags & GUICFLAG_NO_HIGHLIGHT)) ? GUICOLOR_RED : GUICOLOR_BLACK;
				xspace = getMetric(app, GUIMETRIC_XSPACE);
				arrowsize = getMetric(app, ((flags & GUICFLAG_SMALLTEXT) || !((GUICTL_ARROWS *)ctl)->Heading) ? GUIMETRIC_ARROWSMALL : GUIMETRIC_ARROW);
				params.Area.Box.Bottom = params.Area.Box.Top + arrowsize;

				// Draw the Up/Down arrows (if functional)
				if (flags & GUICFLAG_UP_ARROW)
				{
					setColor(win, !win->CurrentSubCtl ? colorFlag : GUICOLOR_BLACK);
					params.Area.Box.Right = params.Area.Box.Left + arrowsize;
					GuiCtlDrawArrow(app, &params.Area.Box, GUIDRAW_ARROWUP);
				}

				params.Area.Box.Right = params.Area.Box.Left + params.Area.XPos;
				if (flags & GUICFLAG_DOWN_ARROW)
				{
					setColor(win, (win->CurrentSubCtl & 1) ? colorFlag : GUICOLOR_BLACK);
					params.Area.Box.Left = params.Area.Box.Right - arrowsize;
					GuiCtlDrawArrow(app, &params.Area.Box, GUIDRAW_ARROWDOWN);
				}

				params.Area.Box.Left = xspace + params.Area.Box.Right - (params.Area.XPos - arrowsize);
				params.Area.Box.Right = params.Area.XPos - ((arrowsize + xspace) * 2);

				if (!(flags & GUICFLAG_SMALLTEXT) && (label = ((GUICTL_ARROWS *)ctl)->Heading))
				{
					// Draw the label (Heading)
					setColor(win, colorFlag);
					GuiTextSetSmall(app, win);
					cairo_text_extents(currentCairo, label, &textExtents);
					cairo_move_to(currentCairo, params.Area.Box.Left + ((params.Area.Box.Right - textExtents.width) / 2), params.Area.Box.Top + app->GuiFont.HeightOffset);
					cairo_show_text(currentCairo, label);
					GuiTextSetLarge(app, win);
				}

				if (!(flags & GUICFLAG_SEL_CHANGE))
				{
					// Draw the value
					len = ((GUICTL_ARROWS *)ctl)->Value;
					app->Shared.Buffer = label = &app->Shared.String[sizeof(uint32_t)];
					if (flags & GUICFLAG_NOSTRINGS)
					{
						sprintf((char *)label, "%d", (int32_t)len + (int32_t)((GUICTL_ARROWS *)ctl)->Range.Low);
//						if (flags & GUICFLAG_CMD_FUNC) goto clab;
						setColor(win, ctl->Color >> 4);
					}
					else
					{
//clab:
						app->Shared.StrCount = len;
						app->Shared.Command = GUICMD_GET_STR|GUICMD_GET_COLOR|GUICMD_DRAW;
//						app->Shared.SelectedCtl = ctl;
						if (sendToCmdFunc(app)) break;
						label = set_label_color(win, ctl, app->Shared.Buffer, len);
					}
					cairo_text_extents(currentCairo, label, &textExtents);
					cairo_move_to(currentCairo, params.Area.Box.Left + ((params.Area.Box.Right - textExtents.width) / 2), params.Area.Box.Bottom - (app->GuiFont.HeightOffset >> 1));
					cairo_show_text(currentCairo, label);
				}

				break;
			}

			// =============================================
			case GUI_EDIT_TYPE:
			{
				unsigned char				color;
				{
				register uint16_t			width;

				// Does app want the ctl extended to the right margin of its container?
				if (flags & GUICFLAG_X_EXPAND)
				{
					width = groupBox ? params.Level.X + groupBox->Ctl.Width - getMetric(app, GUIMETRIC_XBORDER) : params.Win.X;
					ctl->Width = width - params.Area.Box.Left;
					params.Area.Box.Right = width;
				}

				width = ((GUICTL_EDIT *)ctl)->LabelWidth;

				color = GUICOLOR_BLACK;
				if (!(flags & GUICFLAG_NO_HIGHLIGHT))
				{
					if (flags & GUICFLAG_HAS_CHANGED) color = GUICOLOR_ORANGE;
					if (ctl == win->CurrentCtl) color = GUICOLOR_RED;
				}

				// If this ctl's value needs to be redrawn, but the entire window background wasn't erased,
				// then we first need to blank the background under the ctl.
				// If the ctl is merely being selected, no background erasing need be done, because the
				// only thing selection changes is label (text) color
				if (flags & GUICFLAG_VALUE_CHANGE)
				{
					GUIBOX	tempBox;

					tempBox.X = params.Area.Box.Left + 2;
					tempBox.Width = params.Area.Box.Right - 4;
					tempBox.Y = params.Area.Box.Top + 2;
					tempBox.Height = params.Area.Box.Bottom - 4;
					blankBox(app, win, &tempBox);
				}

				// Draw the label and btn frame if a selection change or full redraw
				else
				{
					if (width)
					{
						app->Shared.Command = GUICMD_GET_LABEL|GUICMD_GET_COLOR|GUICMD_DRAW;
						if (!sendToCmdFunc(app))
						{
							params.Area.Box.Left -= width;
							params.Area.Box.Right = width;
							draw_btn_text(app, &params.Area.Box, flags | GUICFLAG_SMALLTEXT);
							GuiTextSetLarge(app, win);

							params.Area.Box.Left += width;
							params.Area.Box.Right = params.Area.Box.Left + ctl->Width;
						}
					}
					width = params.Area.Box.Right - params.Area.Box.Left;

					// Draw the button frame
					setColor(win, color);
					cairo_rectangle(currentCairo, params.Area.Box.Left, params.Area.Box.Top, width, app->GuiFont.Height + 4);
					cairo_rectangle(currentCairo, params.Area.Box.Left + 1, params.Area.Box.Top + 1, width - 2, app->GuiFont.Height + 2);
					cairo_stroke(currentCairo);
				}
				}

				// Clip drawing to the text box
				cairo_save(currentCairo);
				cairo_rectangle(currentCairo, params.Area.Box.Left + 2, params.Area.Box.Top + 2, params.Area.Box.Right - (params.Area.Box.Left + 4), app->GuiFont.Height + 4);
				cairo_clip(currentCairo);

				// Make sure cursor current/start positions are valid
				if (((GUICTL_EDIT *)ctl)->StartCursorPos >= ((GUICTL_EDIT *)ctl)->MaxChars)
					((GUICTL_EDIT *)ctl)->StartCursorPos = 0;
				if (((GUICTL_EDIT *)ctl)->CursorPos >= ((GUICTL_EDIT *)ctl)->MaxChars)
					((GUICTL_EDIT *)ctl)->CursorPos = 0;

				label = &((GUICTL_EDIT *)ctl)->Buffer[((GUICTL_EDIT *)ctl)->StartCursorPos];

				// Draw the cursor if this ctl has focus
				if (win->CurrentCtl == ctl)
				{
					register char *	to;

					to = &((GUICTL_EDIT *)ctl)->Buffer[((GUICTL_EDIT *)ctl)->CursorPos];

					// If cursor position is before the first displayed char, back up to the cursor
					while (to <= label)
					{
						if (!((GUICTL_EDIT *)ctl)->StartCursorPos)
						{
							textExtents.width = ((GUICTL_EDIT *)ctl)->CursorPos = 0;
							goto edit1;
						}

						((GUICTL_EDIT *)ctl)->StartCursorPos--;
						label--;
					}

					// Note: If our substring ends with trailing spaces, Cairo strips
					// them off before calc'ing the width. It shouldn't. To get around this bug, we
					// must make sure the string ends with a non-space char, or add an extra 'X' (and
					// subtract the X's width after calling text_extents)
					for (;;)
					{
						int16_t			charSpace;
						const char *	startStr;
						char				tempEndChar;

						charSpace = 0;
						startStr = label;
						while (startStr < to && *startStr == ' ')
						{
							charSpace += app->GuiFont.Spacing;
							startStr++;
						}
						while (to-- > startStr && *to == ' ')
							charSpace += app->GuiFont.Spacing;
						to++;
						tempEndChar = *to;
						*to = 0;
						cairo_text_extents(currentCairo, startStr, &textExtents);
						*to = tempEndChar;

						// If cursor position is after the last displayed char, scroll the string's start to the right
						textExtents.width += charSpace;
						if (textExtents.width < ctl->Width || ((GUICTL_EDIT *)ctl)->StartCursorPos + 1 >= ((GUICTL_EDIT *)ctl)->MaxChars) break;

						((GUICTL_EDIT *)ctl)->StartCursorPos++;
						label++;
					}

edit1:			setColor(win, ctl->Color & 0x0F);
					cairo_rectangle(currentCairo, params.Area.Box.Left + 3 + textExtents.width, params.Area.Box.Top + 2, app->GuiFont.QuarterWidth, app->GuiFont.Height);
					cairo_fill(currentCairo);
				}

				// Draw text content
				setColor(win, ctl->Color >> 4);
				cairo_move_to(currentCairo, params.Area.Box.Left + 3, params.Area.Box.Top + 3 + app->GuiFont.HeightOffset);
				cairo_show_text(currentCairo, label);

				cairo_restore(currentCairo);

				break;
			}

			// =============================================
			case GUI_NUMPAD_TYPE:
			{
				draw_numpad(app, &params.Area.Box);
				break;
			}

			// =============================================
			// DOC/LIST/AREA
			default:
			{
				if (params.Area.Box.Bottom > params.Area.Box.Top && params.Area.Box.Right > params.Area.Box.Left)
				{
					if (groupBox)
					{
						if (ctl->Flags & GUICFLAG_X_EXPAND)
						{
							params.Area.Box.Right = (params.Level.X + groupBox->Ctl.Width);
							ctl->Width = params.Area.Box.Right - params.Area.Box.Left;
						}
						if (ctl->Flags & GUICFLAG_Y_EXPAND)
						{
							params.Area.Box.Bottom = (params.Level.Y + groupBox->Ctl.Height) - getMetric(app, GUIMETRIC_YBORDER);
							ctl->Height = params.Area.Box.Bottom - params.Area.Box.Top;
						}
					}

					if (!ctl->Width || !ctl->Height) break;

					// Count the list items if app specified GUICFLAG_LIST_INIT
					win->InternalFlags &= ~GUIWFLAG_DRAW_IN_PROGRESS;
					list_get_cnt(app, &params.Area);
					win->InternalFlags |= GUIWFLAG_DRAW_IN_PROGRESS;

					#if defined(DEBUG_CTL_DRAW)
					printf("\tDrawing within {L=%u R=%u T=%u B=%u} W=%u H=%u\r\n", params.Area.Box.Left, params.Area.Box.Right,
						params.Area.Box.Top, params.Area.Box.Bottom, ctl->Width, ctl->Height);
					#endif

					// Clip drawing to the ctl's area
					cairo_save(currentCairo);
					cairo_rectangle(currentCairo, params.Area.Box.Left - 1, params.Area.Box.Top - 1, ctl->Width + 2, ctl->Height + 2);
					cairo_clip(currentCairo);

					#if defined(DEBUG_CTL_DRAW)
					printf("\tcmdFunc returned {L=%u R=%u T=%u B=%u} W=%u H=%u\r\n", params.Area.Box.Left, params.Area.Box.Top,
						params.Area.Box.Top, params.Area.Box.Bottom, ctl->Width, ctl->Height);
					#endif

					// If the lib fills in the background, it's with the window background color. But list boxes
					// instead use a white background, so lists must always be filled in. For GUICFLAG_SEL_CHANGE,
					// we'll let GuiListDrawItem do it
					if (GuiCtlTypeF(flags) != GUI_LIST_TYPE)
					{
						if ((flags & (GUICFLAG_VALUE_CHANGE|GUICFLAG_NO_AUTO_ERASE)) == GUICFLAG_VALUE_CHANGE)
						{
							setColor(win, GUICOLOR_BACKGROUND);
							goto do_bl;
						}
					}
					else if ((flags & (GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE)) != GUICFLAG_SEL_CHANGE)
					{
						cairo_set_source_rgb(currentCairo, 1.f, 1.f, 1.f);
						win->Color &= 0xF0;
do_bl:				cairo_rectangle(currentCairo, params.Area.Box.Left-1, params.Area.Box.Top-1, ctl->Width+2, ctl->Height+2);
						cairo_fill(currentCairo);
					}
					setColor(win, GUICOLOR_BLACK);

					app->Shared.Window = win;
					app->Shared.Command = GUICMD_DRAW;
					app->Shared.Area = &params.Area;
//					app->Shared.SelectedCtl = ctl;
					if (GuiCtlTypeIsF(flags, GUI_LIST_TYPE))
						listCtlDraw(app);
					else
					{
						if (!(flags & GUICFLAG_CMD_FUNC) || !(ctl->CmdFunc)(win->AppData, app))
						{
							if (GuiCtlTypeIsF(flags, GUI_DOC_TYPE)) docDraw(app);
						}
					}

					cairo_restore(currentCairo);

					GuiTextSetLarge(app, win);

					// Do we need to draw the up/down arrows below the AREA/LIST/DOC? We do if...
					// ... the app's draw routine says so...
					flags = ctl->Flags;
					if ((flags & GUICFLAG_ARROW_UPDATE) ||
						// ... or the whole window was erased, so arrows need to be drawn
						(!(flags & GUICFLAG_SEL_CHANGE) && (GuiCtlTypeIsNotF(flags, GUI_AREA_TYPE) || (flags & GUICFLAG_HAS_ARROWS))))
					{
						register uint16_t		arrowsize;

						ctl->Flags &= ~GUICFLAG_ARROW_UPDATE;
						arrowsize = getMetric(app, GUIMETRIC_ARROWSMALL);
						params.Area.Box.Top += ctl->Height;
						params.Area.Box.Bottom = params.Area.Box.Top + arrowsize;
						if (flags & (GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE))
							blankBox(app, win, &params.Area.Box);
						params.Area.Box.Right = params.Area.Box.Left + arrowsize;
						setColor(win, GUICOLOR_BLACK);
						if (ctl->Flags & GUICFLAG_UP_ARROW)
							GuiCtlDrawArrow(app, &params.Area.Box, GUIDRAW_ARROWUP);
						params.Area.Box.Right = params.Area.Box.Left + ctl->Width;
						params.Area.Box.Left = params.Area.Box.Right - arrowsize;
						if (ctl->Flags & GUICFLAG_DOWN_ARROW)
							GuiCtlDrawArrow(app, &params.Area.Box, GUIDRAW_ARROWDOWN);
					}
				}

//				break;
			}
		}

next:
		;
	// Next GUICTL
	} while ((ctl = ctl->Next));

	// Descend out of a GROUPBOX?
	if (app->GroupStackIndex)
	{
		#pragma GCC diagnostic push
		#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
		ctl = app->GroupStack[app->GroupStackIndex--].GroupCtl;
		#pragma GCC diagnostic pop
		groupBox = app->GroupStackIndex ? (GUICTL_GROUPBOX *)ctl : 0;
		add_group_offsets(app, (GUIPOINT *)&params.Level);
		goto next;
	}

	clearCtlFlags(win->Ctls, GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE|GUICFLAG_RESERVED|GUICFLAG_RESERVED2);
}

static void clearCtlFlags(register GUICTL * ctlList, register uint32_t flags)
{
	while (ctlList)
	{
		register unsigned char	type;

		type = GuiCtlType(ctlList);
		ctlList->Flags &= ~flags;
//		if ((win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS) && type >= GUI_LIST_TYPE && type <= GUI_AREA_TYPE) ctlList->Flags &= ~GUICFLAG_ARROW_UPDATE;
		if (type == GUI_GROUPBOX_TYPE) clearCtlFlags(((GUICTL_GROUPBOX *)ctlList)->Child, flags);
		ctlList = ctlList->Next;
	}
}

void GuiCtlDrawCheck(GUIAPPHANDLE app, GUICHECKBOX * box)
{
	GUIWINHANDLE				win;
	register cairo_t *      currentCairo;
	register uint16_t       width, height, y, x;

	win = app->Shared.Window;
	if (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
	{
		x = box->X;
		y = box->Y;
		width = box->Width;
		height = box->Height;
		currentCairo = win->CairoGraphics;

		if (box->XColor & 0xF0)
		{
			setColor(win, box->XColor == 0xff ? 0 : box->XColor >> 4);
			cairo_rectangle(currentCairo, x, y, width, height);
			cairo_fill(currentCairo);
		}

		// Draw box shadow. If HollowShadow = 0, then this is the (frame) border
		if (box->ShadowColor)
		{
			if (box->HollowShadow)
			{
				x++;
				y++;
				height--;
				width--;
			}
			setColor(win, box->ShadowColor);
			cairo_rectangle(currentCairo, x, y, width, height);
			if (box->HollowShadow)
			{
				cairo_stroke(currentCairo);
				x--;
				y--;
			}
			else
			{
				cairo_fill(currentCairo);
				x += 3;
				y += 3;
				height -= 6;
				width -= 6;
			}
		}

		// Draw frame or solid box
		setColor(win, box->BoxColor);
		cairo_rectangle(currentCairo, x, y, width, height);
		if (box->HollowBox)
			cairo_stroke(currentCairo);
		else
			cairo_fill(currentCairo);

		// Draw an X if selected
		if (box->XColor && box->XColor != 0xff)
		{
			register unsigned char  factor;

			factor = height >> 3;
			x += factor; width -= (factor << 1); y += factor; height -= (factor << 1);
			setColor(win, box->XColor);
			cairo_move_to(currentCairo, x,            y);
			cairo_line_to(currentCairo, x + width,    y + height);
			cairo_move_to(currentCairo, x + width,    y);
			cairo_line_to(currentCairo, x,            y + height);
			height--;
			width--;
			cairo_move_to(currentCairo, x,            y);
			cairo_line_to(currentCairo, x + width,    y + height);
			cairo_move_to(currentCairo, x + width,    y);
			cairo_line_to(currentCairo, x,            y + height);
			cairo_stroke(currentCairo);
		}
	}
}

/********************** GuiTextSetColor() ********************
 * Sets the text color.
 *
 * color = One of the GUICOLOR_xxx symbols. GUICOLOR_BACKGROUND
 *          selects whatever color the window's background is.
 *
 * NOTE: If the desired color is currently set, this does nothing.
 */

static void setColor(register GUIWINHANDLE win, register unsigned char color)
{
	if (!(color &= 0x0f)) color = win->Color >> 4;
	if ((win->Color & 0x0F) != color)
	{
		cairo_set_source_rgb(win->CairoGraphics, ColorVal[color].Red, ColorVal[color].Green, ColorVal[color].Blue);
		win->Color = (win->Color & 0xF0) | color;
	}
}

void GuiTextSetColor(GUIAPPHANDLE app, unsigned char color)
{
	if (app->Shared.Window->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS) setColor(app->Shared.Window, color);
}

/******************* GuiTextSetLarge() *******************
 * Sets the window to use the large text font.
 *
 * winPtr =    GUIWIN for window containing ctls. If 0, GUIAPP->Shared.Window
 *             is used.
 *
 * NOTE: If the large font is currently set, this does nothing.
 */

void GuiTextSetLarge(GUIAPPHANDLE app, GUIWINHANDLE winPtr)
{
	register GUIWINHANDLE   win;

	win = getGuiWin(app, winPtr);
	if (win->InternalFlags & GUIWFLAG_SMALLTEXT)
	{
		cairo_select_font_face(win->CairoGraphics, &FontName[0], CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size(win->CairoGraphics, app->Shared.FontSize);
		win->InternalFlags &= ~GUIWFLAG_SMALLTEXT;
	}
}

/******************* GuiTextSetSmall() *******************
 * Sets the window to use the small text font.
 *
 * winPtr =    GUIWIN for window containing ctls. If 0, GUIAPP->Shared.Window
 *             is used.
 *
 * NOTE: If the small font is currently set, this does nothing.
 */

void GuiTextSetSmall(GUIAPPHANDLE app, GUIWINHANDLE winPtr)
{
	register GUIWINHANDLE   win;

	win = getGuiWin(app, winPtr);
	if (!(win->InternalFlags & GUIWFLAG_SMALLTEXT))
	{
		cairo_select_font_face(win->CairoGraphics, &FontName[0], CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size(win->CairoGraphics, app->SmallFontSize);
		win->InternalFlags |= GUIWFLAG_SMALLTEXT;
	}
}

/******************* GuiTextDraw() *******************
 * Displays a nul-terminated string using the current text font and size.
 */

void GuiTextDraw(GUIAPPHANDLE app, uint16_t x, uint16_t y, const char * str)
{
	register GUIWINHANDLE   win;

	if ((win = check_valid_win(app, app->Shared.Window)) && (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS))
	{
		cairo_move_to(win->CairoGraphics, x, y + ((win->InternalFlags & GUIWFLAG_SMALLTEXT) ? app->GuiFont.SmallHeightOffset : app->GuiFont.HeightOffset));
		cairo_show_text(win->CairoGraphics, str);
	}
}

/***************** blankWindow() ******************
 * Fills the specified area with the window's
 * background color. If box=0, fills the entire
 * window.
 *
 * Uses GUIBOX->Width and Height.
 */

static void blankWindow(register GUIAPPHANDLE app, register GUIWINHANDLE win, register GUIBOX * box)
{
	// Fill window background
	cairo_set_source_rgb(win->CairoGraphics, ColorVal[0].Red, ColorVal[0].Green, ColorVal[0].Blue);
	win->Color &= 0xF0;
	if (box)
	{
		cairo_rectangle(win->CairoGraphics, box->X, box->Y, box->Width, box->Height);
		cairo_fill(win->CairoGraphics);
	}
	else
		cairo_paint(win->CairoGraphics);
}

/*
 * Uses GUIBOX->Right and Bottom.
 */
static void blankBox(register GUIAPPHANDLE app, register GUIWINHANDLE win, register GUIBOX * box)
{
	cairo_set_source_rgb(win->CairoGraphics, ColorVal[0].Red, ColorVal[0].Green, ColorVal[0].Blue);
	win->Color &= 0xF0;
	cairo_rectangle(win->CairoGraphics, box->Left, box->Top, box->Right - box->Left, box->Bottom - box->Top);
	cairo_fill(win->CairoGraphics);
}

/******************* GuiTextWidth() *******************
 * Gets the pixel width of a nul-terminated string.
 *
 * winPtr =    GUIWIN for window containing ctls. If 0, GUIAPP->Shared.Window
 *             is used.
 */

uint16_t GuiTextWidth(GUIAPPHANDLE app, GUIWINHANDLE winPtr, const char * str)
{
	register GUIWINHANDLE   win;
	cairo_text_extents_t    textExtents;

	win = getGuiWin(app, winPtr);
	cairo_text_extents(win->CairoGraphics, str, &textExtents);
	return textExtents.width;
}
#pragma pack(1)
typedef struct {
	unsigned char  Len;
	unsigned char  Blank;
	uint16_t       Width;
} WORDDESC;
#pragma pack()

static WORDDESC * break_into_words(GUIAPPHANDLE app, GUIWINHANDLE win, register const char * msg)
{
	register char           chr, delin;
	cairo_text_extents_t    textExtents;
	WORDDESC *              stack;
	char *                  ptr;
	char                    buffer[80];

	stack = (WORDDESC *)(&app->Shared.String[PATH_MAX - sizeof(WORDDESC)]);

	delin = (app->AppOptions & GUIAPP_OPT_PATH) ? '/' : 0;
	app->AppOptions &= ~GUIAPP_OPT_PATH;

	// Break the msg into words, and get the pixel width of
	// each word, as well as the number of chars in the word, and the
	// number of spaces/non-printable chars preceding the word
	chr = *msg;
	do
	{
		// Skip leading spaces (and '/' if parsing pathname)
		ptr = (char *)msg;
		while (chr <= ' ' || chr == delin)
		{
			if (!chr) goto done;
			chr = *(++msg);
		}

		stack->Blank = (unsigned char)(msg - ptr);

		// Skip to end of word
		ptr = buffer;
		while (chr && chr != delin && ptr - buffer < 79)
		{
			if (chr <= ' ' && !delin) break;
			*ptr++ = chr;
			chr = *(++msg);
		}

		stack->Len = (unsigned char)(ptr - buffer);

		// Nul-term the copy, and store its pixel width
		*ptr = 0;
		cairo_text_extents(win->CairoGraphics, buffer, &textExtents);
		stack->Width = (uint16_t)textExtents.width;

		// Do we have room for another WORDDESC?
	} while (--stack >= (WORDDESC *)(&app->Shared.String[0]) && chr);

done:
	return ++stack;
}

/******************** GuiTextDrawMsg() ******************
 * Displays a string as centered text within a rectangular
 * area.
 *
 * GUIAPP->Window
 *
 * NOTE: App must not use temp GUI buffer for the text. This
 * function overwrites that buffer.
 *
 * GUIBOX uses Right and Bottom.
 *
 * Returns a ptr to the area used, in GUIAPP->TextArea
 */

int32_t GuiTextDrawMsg(GUIAPPHANDLE app, const char * msg, GUIBOX * box, uint32_t flags)
{
	GUIBOX                  position;
	GUIWINHANDLE            win;
	uint16_t                fontHeight;

	// ===========================
	// Determine the max area (rect) where the text is displayed
	// ===========================

	if (!(win = check_valid_win(app, app->Shared.Window))) return GUIERR_WINDOW;

	// Get Free area of window (below PANEL and upper presets, and above lower presets. If this is
	// the banner being drawn, then it comes above the upper presets, so omit those)
	position.Left = getMetric(app, GUIMETRIC_XBORDER);
	position.Right = win->WinPos.Width - position.Left;
	position.Bottom = win->WinPos.Height - (win->LowerBtnsCtl.NumOfLabels ? getMetric(app, GUIMETRIC_PRESET_YSPACE) : 0);
	position.Top = GuiGetMetric(app, box == &win->BannerArea ? GUIMETRIC_IS_PANEL : GUIMETRIC_Y_UPPER);

	// Does caller want to restrict the text to a specific (rect) area? If not, use as much of
	// the whole window as needed to display the (hopefully) full text
	if (box && !(flags & GUIDRAW_FULL_WINDOW))
	{
		if (box->Top != (uint16_t)-1)
		{
			if (box->Top >= position.Bottom) goto empty;
			if (box->Top > position.Top) position.Top = box->Top;
		}
		if (box->Left != (uint16_t)-1)
		{
			if (box->Left >= position.Right) goto empty;
			if (box->Left > position.Left) position.Left = box->Left;
		}
		if (box->Bottom != (uint16_t)-1)
		{
			if (box->Bottom <= position.Top) goto empty;
			if (box->Bottom < position.Bottom) position.Bottom = box->Bottom;
		}
		if (box->Right != (uint16_t)-1)
		{
			if (box->Right <= position.Left) goto empty;
			if (box->Right < position.Right) position.Right = box->Right;
		}
	}

	// If app didn't pass a message, then it wants returned the free area (where ctls are drawn)
	if (!msg) goto ret;

	position.Right -= position.Left;
	position.Bottom -= position.Top;

	// ===========================
	// Break the text up into even-length lines
	// ===========================

	// Does caller want large or small text?
	fontHeight = set_ctl_font(app, flags);

	// Make width/height evenly divisible by 2. Avoids potential text
	// ghosting when centering text with integer math
	position.Height = (position.Height / fontHeight) * fontHeight;
	position.Width &= ~1;

	// Need room for at least 1 line
	if (position.Height < fontHeight)
	{
		// Empty rect
empty:
		position.Bottom = position.Top;
		position.Right = position.Left;
	}
	else
	{
		WORDDESC *				bound;
		uint16_t					totalWidth;
		unsigned char			totalLines;
		{
		register WORDDESC *  stack;
		register uint16_t    spacing;
		register uint16_t    lineWidth, temp;
		uint16_t					tryWidth, srcWidth, longLine;
		uint16_t					firstLine, difference;
		unsigned char			numLines, tryLines;

		// Break the text into words, and get the pixel width of each word
		bound = break_into_words(app, win, msg);

		// Add up the pixel width of the source str
		stack = (WORDDESC *)(&app->Shared.String[PATH_MAX]);
		spacing = srcWidth = 0;
		while (--stack >= bound)
		{
			srcWidth += stack->Width + spacing;
			spacing = app->GuiFont.Spacing;
		}
		if (srcWidth & 1) srcWidth++;

		// Try to determine how small a rect the text can be fit into.
		// Favor filling the width first, and then the height. Start
		// with a single line of height
		tryWidth = srcWidth;
		tryLines = 1;

		// Is it possible to fit the text within this width/height?
		while (tryWidth > position.Width)
		{
			// No. Increase height by 1 line, and break the text into another line.
			// Room for another line?
			if (++tryLines > position.Height / fontHeight)
			{
				// No. We're going to have to clip the text, so just use it all
full:			totalWidth = position.Width;
				totalLines = position.Height / fontHeight;
				goto done_flow;
			}

			tryWidth = (srcWidth / tryLines) & ~1;
		}

		totalWidth = tryWidth;
		if ((totalLines = tryLines) > 1)
		{
second:	stack = (WORDDESC *)(&app->Shared.String[PATH_MAX - sizeof(WORDDESC)]);
			firstLine = numLines = longLine = 0;
			goto nxt;
			while (stack >= bound)
			{
				// Get next line's width within a max limit of "tryWidth"
				lineWidth = temp;
				temp += stack->Width + spacing;
				if (temp > tryWidth)
				{
					// Check whether we we can get closer to our ideal width
					// by allowing the last word to overshoot the right edge
					if (!lineWidth || (temp <= position.Width && temp - tryWidth <= tryWidth - lineWidth))
					{
						lineWidth = temp;
						--stack;
					}

					if (!firstLine) firstLine = lineWidth;

					if (longLine < lineWidth) longLine = lineWidth;

					// If we're still parsing, and we've already filled the available lines,
					// then we're done. Use the previous loop's values as final
					if (++numLines > tryLines)
					{
						if (tryLines != totalLines) goto done_flow;
						if (++tryLines >= position.Height / fontHeight) goto full;
						goto second;
					}

					// Next line
nxt:				spacing = temp = 0;
				}
				else
				{
					spacing = app->GuiFont.Spacing;
					stack--;
				}
			}

			temp = (lineWidth && firstLine < lineWidth) ? lineWidth - firstLine : firstLine - lineWidth;

			// Is this the first test run?
			if (tryLines == totalLines)
			{
				difference = temp;
				totalWidth = (longLine ? longLine : tryWidth);

				// Repeat the loop with a smaller width, and see if the result is workable (the entire
				// text can be shown, with a more even centering)
				tryWidth = (srcWidth / ++tryLines) & ~1;
		//		if (srcWidth % tryLines) tryLines;
				goto second;
			}

			if (temp < difference)
			{
				// Use these values
				totalWidth = longLine;
				totalLines = tryLines;
			}
		}

		// ===========================
		// Display the text
		// ===========================

done_flow:
		{
		register uint16_t    height, temp;

		// Center vertically
		temp = position.Height;
		position.Height = totalLines * fontHeight;
		if (position.Width >= totalWidth + app->GuiFont.CharWidth) totalWidth += app->GuiFont.CharWidth;
		if (position.Width >= totalWidth + app->GuiFont.CharWidth) totalWidth += app->GuiFont.CharWidth;
		position.Left += (position.Width - totalWidth) >> 1;
		position.Right = position.Left + totalWidth;

		// Center horizontally?
		if (flags & GUIDRAW_Y_CENTER)
		{
			height = position.Height + ((flags & GUIDRAW_HAS_BTNS) ? fontHeight + getMetric(app, GUIMETRIC_BUTTON) : 0);
			if (height < temp) position.Top += ((temp - height) >> 1);
			else height = temp;
			position.Height = height;
		}

		// Convert back to absolute position
		position.Bottom += position.Top;
		}
		}

		// ======================
		// Form lines from individual words
		if (!(flags & GUIDRAW_NO_DRAW) && (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS))
		{
			register WORDDESC *	stack;
			register uint16_t		lineWidth, spacing;
			register char *		str;
			uint16_t					y, tempWidth;
			char						buffer[200];

			setColor(win, flags);

			stack = (WORDDESC *)(&app->Shared.String[PATH_MAX]);
			y = position.Top;
			str = &buffer[0];
			lineWidth = spacing = tempWidth = 0;

			for (;;)
			{
				// Another word?
				if (--stack < bound)
				{
					// Any partial final line?
					if (!lineWidth) break;

					// End loop after 1 final GuiTextDraw below
					fontHeight = (position.Bottom - y);

					goto last;
				}

				// Does the next word fit on this line?
				if (lineWidth + spacing + stack->Width > totalWidth)
				{
					// No. Flush the completed line
last:		  		if (lineWidth)
					{
						*str = 0;
						GuiTextDraw(app, position.Left + ((totalWidth - lineWidth) >> 1), y, &buffer[0]);
					}

					// Start a new line
					str = &buffer[0];

					// buffer overflow?
					if (tempWidth)
					{
						lineWidth = tempWidth;
						tempWidth = 0;
						goto resume;
					}

					// Next line Y pos. Can we fit another line?
					y += fontHeight;
					if (y + fontHeight > position.Bottom) break;

					// If only 1 word and it doesn't fit, skip it
					if (!lineWidth)
					{
						spacing = 0;
						goto skip;
					}

					lineWidth = spacing = 0;
				}

				// Is our output buffer full?
				if (str + stack->Len + 2 >= &buffer[200])
				{
					// buffer overflow
					*str++ = ' ';
					spacing = 0;
					tempWidth = lineWidth;
					lineWidth = totalWidth;
					goto last;
				}

				// All words after the first word require a leading space
				if (spacing) *str++ = ' ';
resume:		lineWidth += spacing + stack->Width;
				spacing = app->GuiFont.Spacing;

				// Copy the word to output buffer and move to next word
				memcpy(str, msg + stack->Blank, stack->Len);
				str += stack->Len;
skip:			msg += (stack->Len + stack->Blank);
			}
		}
	}

ret:
	// Fill in GUIAPP->Postpone.Mouse.Box with the area occupied by the formatted
	// text. We won't be using struct POSTPONE during this call, so we can temp
	// reuse it. Then give the app a ptr to it via GUIAPP->TextBox
	if (!(flags & GUIDRAW_UPDATE_BOX))
		app->Shared.TextBox = box = (GUIBOX *)&app->Postpone.Mouse;
	memcpy(box, &position, sizeof(GUIBOX));

	return position.Right == position.Left ? GUIERR_IGNORE : 0;
}

/***************** set_guidraw_params() *************
 * Fills in the GUIAPP->GUIDRAW_PARAMS for the
 * app to process a GUIMSG_TYPE_WINDOW event performing a
 * GUIMSG_ACTION_WINDOW_DRAW action.
 */

static void set_guidraw_params(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	// Give app info upon what preset dlgs are showing in this win, as well as all the draw flags
	app->Shared.DrawFlags = win->DrawFlags | (win->InternalFlags & (GUIWFLAG_FILE_DLG|GUIWFLAG_MSG_DLG|GUIWFLAG_NUMPAD_DLG|GUIWFLAG_HELP_DLG));

	// Get the drawable area. This excludes panel bar, banner string, and preset btns
	GuiTextDrawMsg(app, 0, &app->Shared.DrawParams.FreeArea, GUIDRAW_UPDATE_BOX|GUIDRAW_FULL_WINDOW|GUIDRAW_NO_DRAW);

	// Get the size of the reserve area if app set it
	getPanelReserveArea(app, win, &app->Shared.DrawParams.CustomPanelArea);
}

/****************** filter_flags() ****************
 * Removes all flags that aren't applicable to this
 * window. For example, if the window has no PANEL,
 * then GUIWFLAG_DRAW_PANEL_CUSTOM and GUIWFLAG_DRAW_PANEL
 * aren't needed. The only flag that can definitely
 * make it through is GUIWFLAG_DRAW_BACKGROUND.
 */

static uint32_t filter_flags(register GUIWINHANDLE win, register uint32_t flags)
{
	if (win->InternalFlags & (GUIWFLAG_FILE_DLG|GUIWFLAG_MSG_DLG|GUIWFLAG_NUMPAD_DLG|GUIWFLAG_HELP_DLG))
	{
		flags &= (win->InternalFlags & GUIWFLAG_MSG_DLG) ? ~(GUIWFLAG_PANEL_FORMAT|GUIWFLAG_DRAW_PANEL|GUIWFLAG_DRAW_PANEL_CUSTOM|
					GUIWFLAG_DRAW_UPPER|GUIWFLAG_DRAW_CTLS|GUIWFLAG_BANNER_ERASE) :
					~(GUIWFLAG_PANEL_FORMAT|GUIWFLAG_DRAW_PANEL|GUIWFLAG_DRAW_PANEL_CUSTOM|GUIWFLAG_DRAW_UPPER|GUIWFLAG_DRAW_CUSTOM|
					GUIWFLAG_BANNER_ERASE);
	}
	else
	{
		if (!win->Ctls) flags &= ~GUIWFLAG_DRAW_CTLS;
		if (!win->LowerBtnsCtl.NumOfLabels) flags &= ~GUIWFLAG_DRAW_LOWER;
		if (!win->UpperBtnsCtl.NumOfLabels) flags &= ~GUIWFLAG_DRAW_UPPER;
		if (!win->PanelReserve) flags &= ~GUIWFLAG_DRAW_PANEL_CUSTOM;
		if (!win->Panel) flags &= ~(GUIWFLAG_PANEL_FORMAT|GUIWFLAG_DRAW_PANEL|GUIWFLAG_DRAW_PANEL_CUSTOM);
		if (!(win->Options & GUIWIN_OPT_CUSTOM_DRAWING)) flags &= ~GUIWFLAG_DRAW_CUSTOM;
	}

	if (!(win->InternalFlags & (GUIWFLAG_HAS_SIZEABLE|GUIWFLAG_HAS_CENTERED))) flags &= ~GUIWFLAG_DRAW_RESIZE;
	if (!win->Banner.Text && !((flags | win->InternalFlags) & GUIWFLAG_BANNER_ERASE)) flags &= ~GUIWFLAG_DRAW_BANNER;
	if (!(win->InternalFlags & GUIWFLAG_NOTITLEBAR)) flags &= ~GUIWFLAG_DRAW_CLOSEBOX;

	return flags;
}

static Window get_x_win(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register Window   xwin;
	Window				pwin;

	xwin = win->BaseWindow;
	if (app->AppOptions & GUIAPP_OPT_PLUGIN)
	{
		XQueryTree(app->XDisplay, xwin, 0, &pwin, 0, 0);
		xwin = pwin;
	}

	return xwin;
}

static void window_size(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	if (win->WinPos.Width && win->WinPos.Height)
	{
		XResizeWindow(app->XDisplay, get_x_win(app, win), win->WinPos.Width, win->WinPos.Height);
	}
}

static void window_visibility(register GUIAPPHANDLE app, register GUIWINHANDLE win, unsigned char visibleFlag)
{
	register Window            xwin;

	xwin = get_x_win(app, win);

	// If app wants window shown, and it currently is hidden, then set the minsize (if
	// it hasn't already been set), and show win
	if (visibleFlag)
	{
		XMapRaised(app->XDisplay, xwin);
		win->InternalFlags |= GUIWFLAG_IS_VISIBLE;
	}
	else
	{
		XUnmapWindow(app->XDisplay, xwin);
		win->InternalFlags &= ~GUIWFLAG_IS_VISIBLE;
	}
}

static void finish_pending_draw(register GUIAPPHANDLE app)
{
	register GUIWINHANDLE	win;

	#if defined(DEBUG_WINDOW_DRAW)
	printf("finish_pending_draw()\r\n");
	#endif

	win = &app->MainWin;
	do
	{
		if (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
		{
			#if defined(DEBUG_WINDOW_DRAW)
			printf("\tDrawing ");
			window_name(app, win);
			printf("\r\n");
			#endif

			// Finish drawing the standard (non-custom) features
			winDraw(app, win);
		}

		if (win->InternalFlags & GUIWFLAG_RECYCLED)
		{
			#if defined(DEBUG_WINDOW_DRAW)
			printf("\tRecycling ");
			window_name(app, win);
			printf("...\r\n");
			#endif

			if (win->InternalFlags & GUIWFLAG_HAS_CENTERED) center_ctls(app, win);
			if (win->InternalFlags & GUI_WIN_SIZE) window_size(app, win);
			if (win->InternalFlags & GUI_WIN_SHOW) window_visibility(app, win, 1);
			emptyMsgQueue(app, win, GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_KEY_ON|GUIMSG_TYPE_WINDOW);
			win->InternalFlags &= ~(GUI_WIN_SIZE|GUI_WIN_MOVE|GUIWFLAG_RECYCLED);
			SUBMIT_UPDATE(app, win, filter_flags(win, GUIWFLAG_DRAW_ALL_CUSTOM|GUIWFLAG_PANEL_FORMAT|GUIWFLAG_BANNER_ERASE|GUIWFLAG_DRAW_RESIZE),
				"finish_pending_draw");
		}

	} while ((win = win->Next));

	app->AppOptions &= ~GUIAPP_OPT_PENDING_DRAW;
}

/********************* winDraw() ******************
 * Called by GuiAppGetMsg to draw the standard components
 * (GUICTLs banner, Panel, upper/lower preset buttons,
 * and close box). This is done after the app is given a
 * chance to draw PANEL_RESERVE and custom drawing.
 */

static void winDraw(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register uint32_t		iflags;

	iflags = win->DrawFlags;

	// Banner already drawn in GuiAppGetMsg

	// Draw app's ctls for this window. NOTE: Draw ctls after any Banner in case of GUIWFLAG_MSGBOX_BTN
	if (win->Ctls && (iflags & GUIWFLAG_DRAW_CTLS)) draw_ctls(app);

	// Draw the panelbar
	if (iflags & GUIWFLAG_DRAW_PANEL) panelDraw(app, win);

	// Draw upper preset btns
	if (iflags & GUIWFLAG_DRAW_UPPER) draw_presets(app, &win->UpperBtnsCtl);

	// Lower preset btns
	if (iflags & GUIWFLAG_DRAW_LOWER) draw_presets(app, &win->LowerBtnsCtl);

	// Draw close button if no titlebar
	if (iflags & GUIWFLAG_DRAW_CLOSEBOX) draw_close(app, win);

	// Since winDraw is called after the app is allowed any custom drawing, then
	// we're now completely done drawing the window
	win->InternalFlags &= ~GUIWFLAG_DRAW_IN_PROGRESS;

	// End of XExpose handling for this window
	win->DrawFlags = 0;

	cairo_surface_flush(win->CairoWindow);
//	XFlush(app->XDisplay);
}














// ==============================
// Banner string
// ==============================

/**************** draw_banner() *****************
 * Draws the banner text.
 *
 * NOTE: Uses the GUIAPP String[] buffer.
 */

static void draw_banner(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	#if defined(DEBUG_WINDOW_DRAW)
	printf("draw_banner()\r\n");
	#endif

	// If the background wasn't filled in, or the BANNER_ERASE flag is set, blank the Banner's current area
	if ((win->DrawFlags & (GUIWFLAG_BANNER_ERASE|GUIWFLAG_DRAW_BACKGROUND)) != GUIWFLAG_DRAW_BACKGROUND && win->BannerArea.Bottom)
	{
		#if defined(DEBUG_WINDOW_DRAW)
		printf("\tErased old area of {L=%u, R=%u, T=%u, B=%u}. Win W=%u, H=%u\r\n", win->BannerArea.Left, win->BannerArea.Right,
				win->BannerArea.Top, win->BannerArea.Bottom, win->WinPos.Width, win->WinPos.Height);
		#endif
		blankBox(app, win, &win->BannerArea);
	}

	// If there's a banner, display it now, and update the area size
	if (win->Banner.Text)
	{
		uint16_t		bottomY;

		bottomY = win->BannerArea.Bottom;
		GuiTextDrawMsg(app, win->Banner.Text, &win->BannerArea, win->Banner.Color |
				(((uint32_t)win->Banner.Options) << 24) | GUIDRAW_FULL_WINDOW | GUIDRAW_UPDATE_BOX);

		#if defined(DEBUG_WINDOW_DRAW)
		printf("\tNew area of {L=%u, R=%u, T=%u, B=%u}.\r\n", win->BannerArea.Left, win->BannerArea.Right,
				win->BannerArea.Top, win->BannerArea.Bottom);
		#endif

		// If the banner now occupies more lines than before, then we need to move
		// everything else down, so mark everything. Note: Since draw_banner is called
		// first only during window drawing, we can directly set DrawFlags
		if (bottomY < win->BannerArea.Bottom)
		{
			win->DrawFlags |= filter_flags(win, GUIWFLAG_DRAW_LOWER|GUIWFLAG_DRAW_CTLS|GUIWFLAG_DRAW_CUSTOM);
			#if defined(DEBUG_WINDOW_DRAW)
			printf("\tSet ");
			prt_flags(filter_flags(win, GUIWFLAG_DRAW_LOWER|GUIWFLAG_DRAW_CTLS|GUIWFLAG_DRAW_CUSTOM), RedrawFlagNames);
			printf(" flags.\r\n");
			#endif
		}
	}
	else
		win->BannerArea.Bottom = win->BannerArea.Top = 0;
}





















// ===========================
// Lib initialization/cleanup, Window/App
// configuration
// ===========================

static void get_screen_size(register GUIAPPHANDLE app, register GUISCREENINFO * ptr)
{
	register Window            wid;
	XWindowAttributes          xwAttr;

	wid = DefaultRootWindow(app->XDisplay);
	XGetWindowAttributes(app->XDisplay, wid, &xwAttr);
	ptr->Width = xwAttr.width;
	ptr->Height = xwAttr.height;
}

/********************* GuiInit() ********************
 * Called at start to calculate font/ctls/window size
 * based upon desktop resolution, and obtain a GUIAPP.
 *
 * "extra" is an amount of bytes prepended to the
 * GUIAPP for the app's use. The app is responsible
 * for making sure it passes a pointer to the embbed
 * GUIAPP when calling lib functions.
 */

uint32_t GuiInit(GUIAPPHANDLE * guiptr, uint32_t extra)
{
	register struct GUIAPP2 *	app;

	if (!guiptr) return sizeof(struct GUIAPP2);

	if ((app = (struct GUIAPP2 *)malloc(sizeof(struct GUIAPP2) + extra)))
	{
		*guiptr = (GUIAPPHANDLE)app;

		memset(app, 0, sizeof(struct GUIAPP2) + extra);

		XInitThreads();

		// Assume an error below. Probably no XServer since it has been
		// replaced by Wayland
		extra = GUIERR_WINDOW_SYS;

		if ((app->XDisplay = XOpenDisplay(0)))
		{
			register GUIWINHANDLE		win;

			// We need an "event handle" for fast IPC that works with an
			// XWindows input loop
			if ((app->EventQueue = eventfd(0, EFD_NONBLOCK)) >= 0)
			{
				if ((app->EventHandle = epoll_create(2)) >= 0)
				{
					struct epoll_event   eventMsg;

					eventMsg.events = EPOLLIN;
					eventMsg.data.fd = app->EventQueue;

					if (epoll_ctl(app->EventHandle, EPOLL_CTL_ADD, eventMsg.data.fd, &eventMsg) >= 0)
					{
						eventMsg.events = EPOLLHUP | EPOLLERR | EPOLLIN;
						eventMsg.data.fd = XConnectionNumber(app->XDisplay);
						if (epoll_ctl(app->EventHandle, EPOLL_CTL_ADD, eventMsg.data.fd, &eventMsg) >= 0)
						{
							// XWindows stuff needed to get "close window" events
							app->WmDeleteWindowAtom = XInternAtom(app->XDisplay, &WmDeleteAtomName[0], 0);
							app->WmProtocolsAtom = XInternAtom(app->XDisplay, &WmProtocolsName[0], 0);
							app->NoTitleAtom = XInternAtom(app->XDisplay, &WmNoTitleBarName[0], 0);

							app->Shared.ClickDelay = GUI_CLICKDELAY;
							app->DClickFlag = app->Grab.SubCtl = 0xff;

							// The main window is embedded into the GUIAPP. Init it
							app->Shared.Window = win = &app->MainWin;
							init_guiwin(app, win);

							// Calculate default font size, and return it in GUIAPP->FontSize
							// so the app can access it
							get_screen_size(app, (GUISCREENINFO *)&app->Shared.WinInfo.Area.Width);

							{
							register uint16_t             width, height;
							register const uint16_t *     sizes;

							sizes = &ScreenSizes[0];
							width = 28;
							height = app->Shared.WinInfo.Area.Width;
						// width = (height/40) & ~1;
							while (*sizes++ > height && width > 10) width -= 2;
							app->Shared.FontSize = (unsigned char)width;
							}

							extra = 0;
							goto good;
						}
					}

					close(app->EventHandle);
				}

				close(app->EventQueue);
			}

			XCloseDisplay(app->XDisplay);
		}
		else
			extra = GUIERR_MEM;

		free(app);
	}

	*guiptr = 0;
good:
	return extra;
}

/*********************** GuiDone() ***********************
 * Called by app once when done using the lib.
 */

void GuiDone(GUIAPPHANDLE app)
{
	// See note in GuiWinClose
	if (app && !(app->InternalAppFlags & GUIAPP_IN_EVENT_LOOP))
	{
		GuiWinClose(app, 0);

		close(app->EventHandle);
		close(app->EventQueue);

		// Free XWindows stuff
		XCloseDisplay(app->XDisplay);

		free(app);
	}
}

/********************* initFont() *********************
 * Initializes variables associated with the 2 ("large"
 * and "small") fonts. This need be done once only, and
 * we choose to do it right after the main window is
 * opened. Must not be called before openWindow().
 */

static void initFont(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	cairo_font_extents_t fontextent;
	register unsigned char  fontsize;

	fontsize = app->Shared.FontSize;
	if (fontsize < 10) app->Shared.FontSize = fontsize = 10;
	app->SmallFontSize = fontsize - (fontsize/6);
	if (app->SmallFontSize == fontsize) app->SmallFontSize = fontsize - 2;

	// Get font character width/height for the 2 fonts
	win->InternalFlags &= ~GUIWFLAG_SMALLTEXT;
	GuiTextSetSmall(app, win);
	cairo_font_extents(win->CairoGraphics, &fontextent);
	app->GuiFont.SmallHeightOffset = (unsigned char)(fontextent.height - fontextent.descent);
	app->GuiFont.SmallHeight = fontextent.height;

	GuiTextSetLarge(app, win);
	cairo_font_extents(win->CairoGraphics, &fontextent);
	app->GuiFont.Height = fontextent.height;
	app->GuiFont.HeightOffset = app->GuiFont.Height - (uint16_t)fontextent.descent;
	app->GuiFont.CharWidth = GuiTextWidth(app, win, &TestStr[2]);
	app->GuiFont.Spacing = GuiTextWidth(app, win, &TestStr[0]) - (app->GuiFont.CharWidth * 2);
	app->GuiFont.QuarterWidth = app->GuiFont.CharWidth / 4;
}

/******************* openWindow() ********************
 * Creates a desktop window at GUIWIN->WinPos. Obtains
 * Cairo structs needed by GuiCtlScale (as well as all
 * draw routines, and scaling routines).
 *
 * NOTE: Window is not shown until you call GuiWinSetValue(GUI_WIN_SHOW).
 * Must not be called before GUI_WIN_CREATE.
 */

static Window openWindow(register GUIAPPHANDLE app, register GUIWINHANDLE win, register uint32_t operation)
{
	register void *         display;
	XSetWindowAttributes		attributes;
	Window						newWindow;

	display = app->XDisplay;

	attributes.background_pixmap = None;

	// Create the app window
	if ((newWindow = XCreateWindow(display, (operation & GUI_WIN_SET_PARENT_WINDOW) ? app->Shared.WinInfo.ParentInt : DefaultRootWindow(display),
		win->WinPos.X, win->WinPos.Y, win->WinPos.Width, win->WinPos.Height, 0, CopyFromParent, InputOutput, CopyFromParent, CWBackPixmap, &attributes)))
	{
		// Get cairo structs
		if ((win->CairoWindow = cairo_xlib_surface_create(display, newWindow, DefaultVisual(display, 0), win->WinPos.Width, win->WinPos.Height)))
		{
			if ((win->CairoGraphics = cairo_create(win->CairoWindow)))
			{
				// We want to know about the user clicking on the close window button
				XSetWMProtocols(display, newWindow, &app->WmDeleteWindowAtom, 1);

				XSelectInput(display, newWindow, ExposureMask|StructureNotifyMask|ButtonPressMask|KeyPressMask|ButtonReleaseMask|KeyReleaseMask|VisibilityChangeMask);
				cairo_set_source_rgb(win->CairoGraphics, ColorVal[0].Red, ColorVal[0].Green, ColorVal[0].Blue);
				win->InternalFlags |= GUIWFLAG_SMALLTEXT;

				goto out;
			}

			cairo_surface_destroy(win->CairoWindow);
		}

		XDestroyWindow(display, newWindow);
		newWindow = 0;
	}
out:
	win->BaseWindow = newWindow;
	GuiTextSetLarge(app, win);
	return newWindow;
}

// Safety check for badly written app
static GUIWINHANDLE check_valid_win(GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register GUIWINHANDLE nextWin;

	nextWin = &app->MainWin;
	do
	{
		if (win == nextWin) break;
	} while ((nextWin = nextWin->Next));

	return nextWin;
}

/******************* GuiWinClose() ********************
 * Closes an open window, or all open windows if win=0.
 */

int32_t GuiWinClose(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	register int32_t	result;

	result = GUIERR_ERROR;

	// To avoid pulling the rug out from under us, check if the app is
	// calling this from some "CallBack" function (ie, The lib is
	// still in control, looping in GuiAppGetMsg(). Then the lib called some
	// function in the app, which called here.) We can't have the app
	// go closing a window that we may be currently performing an operation
	// upon. Postpone this call until we get back to GuiAppGetMsg(). We
	// can safely handle it there. Or we can just return control to the
	// app (by returning from GuiAppGetMsg), and let the app call this function
	// again
	if (!(app->InternalAppFlags & GUIAPP_IN_EVENT_LOOP))
	{
		if (!win || win == &app->MainWin)
		{
			win = app->MainWin.Next;

			while (win)
			{
				win = win->Next;
				if ((result = close_win(app, win))) goto out;
			}

			win = &app->MainWin;
		}

		result = close_win(app, win);
	}
out:
	return result;
}

static void sys_close_win(register void * display, register GUIWINHANDLE win)
{
	register Window            xwin;

	if ((xwin = win->BaseWindow))
	{
		win->BaseWindow = 0;
		cairo_destroy(win->CairoGraphics);
		cairo_surface_destroy(win->CairoWindow);
		XDestroyWindow(display, xwin);
	}
}

static void init_guiwin(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	win->Color = GUICOLOR_BLACK;
	win->Banner.Color = GUICOLOR_PURPLE;

	win->LowerBtnsCtl.Ctl.Flags = win->UpperBtnsCtl.Ctl.Flags = GUI_PUSH_TYPE;
}

static int32_t close_win(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register GUIWINHANDLE   nextWin;
	register GUIWINHANDLE   parent;

	// If there's a GuiMsgBox open, it takes precedence over all other dialogs, and must have
	// been created last. It must be dismissed before we allow any other app windows to be closed
	if (app->BlockingWin && win != app->BlockingWin)
	{
		if (app->AppOptions & GUIAPP_OPT_ERROR_BELL) XBell(app->XDisplay, 50);
		return GUIERR_MSGBOXBLOCK;
	}

	if (win)
	{
		if (win == app->Grab.Win)
		{
			app->Grab.Ctl = 0;
			RESETGRAB(app, "close_win aborted grab.");
		}

		if ((app->InternalAppFlags & GUIAPP_POSTPONED_EDIT) && win == app->Postpone.Window)
			app->InternalAppFlags &= ~GUIAPP_POSTPONED_EDIT;
	}

	// Check that it really is in the list
	parent = &app->MainWin;
	if (parent != win)
	{
		while ((nextWin = parent->Next) && win != nextWin) parent = nextWin;

		// Did app pass in a GUIWIN that has already been deleted?
		if (!nextWin) return GUIERR_WINDOW;

		// Remove this GUIWIN from the list
		parent->Next = nextWin->Next;
	}

	// Close the window (or preset dialog), free any allocated resources,
	// remove any references to this window (ie, BlockingWin, Grab.Win, Postpone.Window)
	destroyDialog(app, win);

	return 0;
}

int32_t GuiWinGetValue(GUIAPPHANDLE app, uint32_t operation)
{
	register GUIWINHANDLE   win;

	win = app->Shared.Window;

	// ====================
	// ENUMERATE
	// GUIAPP->Window=0, operation=ENUMERATE returns the "main window" in GUIAPP->Window.
	// Otherwise returns the next window
	if (operation & GUI_WIN_ENUMERATE)
	{
		if (!win)
			win = &app->MainWin;
		else if ((win = check_valid_win(app, win)))
			win = win->Next;
		app->Shared.Window = win;
	}
	else
		win = check_valid_win(app, win);
	if (!win) return GUIERR_WINDOW;
	app->Shared.Window = win;

	// ====================
	// GET_MINSIZE returns the window's GUISCREENINFO containing the recommended
	// min width/height for the window in order to display all its ctls scaled via
	// GuiCtlScale(), and panel bars scaled through panelOperation(). The info is returned
	// in GUIAPP->WinInfo.Minimum
	if (operation & GUI_WIN_GET_MINSIZE)
	{
		app->Shared.WinInfo.Minimum.Width = win->Minimum.Width;
		app->Shared.WinInfo.Minimum.Height = win->Minimum.Height;
	}

	// ====================
	// GET_AREA returns the window's X, Y, Width, and Height in GUIAPP_>WinInfo.AREA
	if (operation & GUI_WIN_GET_AREA) memcpy(&app->Shared.WinInfo.Area, &win->WinPos, sizeof(GUIBOX));

	// ====================
	// GET_APPDATA returns any app pointer previously set via SET_APPDATA
	if (operation & GUI_WIN_GET_APPDATA) app->Shared.AppData = win->AppData;

	// ====================
	// GET_CTLLIST returns any GUICTL list pointer previously set via SET_CTLLIST
	if (operation & GUI_WIN_GET_CONTROLS) app->Shared.WinInfo.ControlsList = win->Ctls;

	// ====================
	// GET_OPTIONS returns any GUIWFLAG_xxx options previously set via SET_OPTIONS
	if (operation & GUI_WIN_GET_OPTIONS) app->Shared.WinInfo.Options = win->Options;

	// ====================
	// GET_PRESET_LOWER returns a bitmask of the GUIBTN_xxx_SHOW values for the preset
	// btns at the bottom of the window. Will be 0 if no lower preset btns. GET_PRESET_LOWER_STRS
	// returns a ptr to the nul-terminated string for any extra app-defined btns the app previously
	// set via SET_PRESET_LOWER_STRS. Will be 0 if no extra btns defined. Info is returned in
	// GUIAPP->WinInfo.Presets.Lower struct.
	//
	// GET_PRESET_UPPER and GET_PRESET_UPPER_STRS do the same for any preset btns at the top of the
	// window. But info is returned in GUIAPP->WinInfo.Presets.Upper struct.
	if (operation & GUI_WIN_GET_PRESET_LOWER_STRS) app->Shared.WinInfo.Presets.LowerStrs = win->LowerBtnsCtl.Ctl.PresetStrs;
	if (operation & GUI_WIN_GET_PRESET_LOWER) app->Shared.WinInfo.Presets.LowerMask = win->LowerBtnsCtl.Ctl.PresetMask;

	if (operation & GUI_WIN_GET_PRESET_UPPER_STRS) app->Shared.WinInfo.Presets.UpperStrs = win->UpperBtnsCtl.Ctl.PresetStrs;
	if (operation & GUI_WIN_GET_PRESET_UPPER) app->Shared.WinInfo.Presets.UpperMask = win->UpperBtnsCtl.Ctl.PresetMask;

	// Get panel info
	if (operation & GUI_WIN_GET_PANEL_ITEMS) app->Shared.WinInfo.Panel.List = win->Panel;
	if (operation & GUI_WIN_GET_PANEL_RESERVE) getPanelReserveArea(app, win, &app->Shared.WinInfo.Panel.Reserve);
	if (operation & GUI_WIN_GET_PANEL_NUM) app->Shared.WinInfo.Panel.PanelNum = win->PanelSelect;

	if (operation & (GUI_WIN_GET_BANNER_TEXT|GUI_WIN_GET_BANNER_OPTIONS|GUI_WIN_GET_BANNER_COLOR))
	{
		register GUIBANNER *       hdr;

		// NOTE: TEXT buffer must not be freed until Banner is cleared

		hdr = &app->Shared.WinInfo.Banner;
		if (operation & GUI_WIN_GET_BANNER_OPTIONS) hdr->Options = ((uint32_t)win->Banner.Options) << 24;
		if (operation & GUI_WIN_GET_BANNER_TEXT) hdr->Text = win->Banner.Text;
		if (operation & GUI_WIN_GET_BANNER_COLOR) hdr->Color = win->Banner.Color;
	}

	if (operation & GUI_WIN_GET_FOCUS)
	{
		app->Shared.SelectedCtl = win->CurrentCtl;
		app->Shared.SelectedSubCtl = win->CurrentSubCtl;
	}

	{
	register Window   xwin;

	// All operations below require an open window
	if (!(xwin = win->BaseWindow)) return GUIERR_WINDOW_SYS;
	if (operation & GUI_WIN_GET_RAWWINDOW) app->Shared.WinInfo.WindowHandle = (void *)xwin;
	if (operation & GUI_WIN_GET_DRAWHANDLE) app->Shared.WinInfo.DrawHandle = win->CairoGraphics;
	}

	return 0;
}

/************** check_for_sizeable() ***********
 * Checks whether the win has any components whose
 * size changes when the win's size changes (resizeable).
 * If so. sets a flag to indicate that we can't filter
 * out GUIWFLAG_DRAW_RESIZE.
 */

static void check_for_sizeable(GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register GUICTL *	ctlList;
	register uint32_t	winFlags;

	win->InternalFlags &= ~(GUIWFLAG_HAS_SIZEABLE|GUIWFLAG_HAS_CENTERED);
	winFlags = app->GroupStackIndex = 0;

	ctlList = win->Ctls;
group:
	while (ctlList)
	{
		register uint32_t		flags;

		flags = ctlList->Flags;

		if (flags & GUICFLAG_CENTER_ON) winFlags |= GUIWFLAG_HAS_CENTERED;

		if (!app->GroupStackIndex && (flags & GUICTL_ENUM_MASK) >= GUI_LIST_TYPE && (flags & GUICTL_ENUM_MASK) <= GUI_AREA_TYPE &&
			(flags & (GUICFLAG_X_EXPAND|GUICFLAG_Y_EXPAND)))
		{
			winFlags |= GUIWFLAG_HAS_SIZEABLE;
		}

		if (winFlags == (GUIWFLAG_HAS_SIZEABLE|GUIWFLAG_HAS_CENTERED)) goto out;

		if (GuiCtlIsGroup(ctlList))
		{
			app->GroupStack[++app->GroupStackIndex].GroupCtl = (GUICTL_GROUPBOX *)ctlList;
			ctlList = ((GUICTL_GROUPBOX *)ctlList)->Child;
			goto group;
		}
next:
		ctlList = ctlList->Next;
	}

	if (app->GroupStackIndex)
	{
		ctlList = (GUICTL *)app->GroupStack[app->GroupStackIndex--].GroupCtl;
		goto next;
	}
out:
	win->InternalFlags |= winFlags;
}

/********************* GuiWinSetValue() **********************
 * Set the configuration of a window.
 *
 * GUIAPP->Window =  The window to operate on, for most actions.
 * operation =			Bitmask of GUI_WIN_xx Operation flags.
 */

int32_t GuiWinSetValue(GUIAPPHANDLE app, uint32_t operation)
{
	register GUIWINHANDLE   win;
	uint32_t						drawFlags;

	win = app->Shared.Window;

	// Don't let the app mess with a window the lib is internally operating as a preset dialog.
	// If there's a msgbox, then shut the app out of here completely
	if (app->BlockingWin ||

	// Also, the app can not alter a window's settings while it is being drawn
		(win && (win->InternalFlags & (GUIWFLAG_DRAW_IN_PROGRESS|GUIWFLAG_FILE_DLG|GUIWFLAG_MSG_DLG|GUIWFLAG_HELP_DLG|GUIWFLAG_NUMPAD_DLG))))
	{
		// Give our preset dlg routines a way to bypass the above restrictions
		if (!(app->InternalAppFlags & GUIAPP_BYPASS_RESTRICT))
		{
			#ifdef DEBUG_PRESETDLG
			if (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
				printf("ERROR: App called GuiWinSetValue while the window is being drawn!\r\n");
			else
				printf("ERROR: App called GuiWinSetValue on a window displaying a preset dialog!\r\n");
			#endif
			return GUIERR_ERROR;
		}
	}

	// =================================
	// CREATE allocates a new GUIWIN. NOTE: Doesn't yet open an actual window
	if (operation & GUI_WIN_CREATE)
	{
		// NOTE: MainWin must be created/opened first. After, additional windows
		// can be created
		if (app->MainWin.BaseWindow)
		{
			// Alloc/init the GUIWIN and link it into the GUIAPP window list
			if (!(win = malloc(sizeof(struct GUIWIN)))) return GUIERR_MEM;
			memset(win, 0, sizeof(struct GUIWIN));
			init_guiwin(app, win);

			win->Next = app->MainWin.Next;
			app->MainWin.Next = win;
		}
		else
			win = &app->MainWin;
	}
	else
		win = check_valid_win(app, win);

	// The window the app specified automatically becomes the selected window
	if (!(app->Shared.Window = win)) return GUIERR_WINDOW;

	if (operation & GUI_WIN_SET_APPDATA) win->AppData = app->Shared.AppData;

	if (operation & GUI_WIN_SET_OPTIONS) win->Options = app->Shared.WinInfo.Options;

	// =======================
	drawFlags = 0;

	if (operation & GUI_WIN_MOVE)
	{
		// NOTE: If app doesn't specify position for Main window, it's placed in
		// upper left corner
		win->WinPos.X = app->Shared.WinInfo.Area.X;
		win->WinPos.Y = app->Shared.WinInfo.Area.Y;
	}
	// If app doesn't specify position for secondary (not Main) windows, they're
	// placed slightly to the right of upper left corner, unless already open
	else if (!win->BaseWindow && win != &app->MainWin)
	{
		win->WinPos.X = app->GuiFont.CharWidth;
		win->WinPos.Y = app->GuiFont.Height;
	}

	// If app is going to set the win's size from the minimum size (SET_MINSIZE),
	// then don't bother trying to set the size/position now. We'll set it after
	// the win is open, and we have the graphics structs we need to perform
	// scaling. But if the enduser wants a particular size, then the app should
	// initialize GUIAPP->WinInfo.Area.Width and Height, and pass GUI_WIN_SIZE (or
	// SIZE_ON_OPEN).
	//
	// Otherwise, pass SET_MINSIZE to use minimum size. In the latter case, app can
	// also pass SIZE or SIZE_ON_OPEN to size the window. Passing MINSIZE without
	// SIZE or SIZE_ON_OPEN calculates the MINSIZE, but doesn't actually change the
	// window's size
	if (!(operation & GUI_WIN_SET_MINSIZE) && (operation & (GUI_WIN_SIZE|GUI_WIN_SIZE_ON_OPEN)))
	{
		win->WinPos.Width = app->Shared.WinInfo.Area.Width;
		win->WinPos.Height = app->Shared.WinInfo.Area.Height;
	}
	{
	GUISCREENINFO	info;

	get_screen_size(app, &info);

	// If app hasn't set window size/position, use default of {0, 0, ScreenWidth, ScreenHeight} (fullscreen)
	// for main window
	if (win == &app->MainWin)
	{
		if (!win->WinPos.Width) win->WinPos.Width = info.Width;
		if (!win->WinPos.Height) win->WinPos.Height = info.Height;
	}
	else
	{
		// Default for secondary windows is MainWin's size, offset slightly
		if (!win->WinPos.Width) win->WinPos.Width = app->MainWin.WinPos.Width - win->WinPos.X;
		if (!win->WinPos.Height) win->WinPos.Height = app->MainWin.WinPos.Height - win->WinPos.Y;
	}

	if (win->WinPos.X + win->WinPos.Width > info.Width) win->WinPos.Width = info.Width - win->WinPos.X;
	if (win->WinPos.Y + win->WinPos.Height > info.Height) win->WinPos.Height = info.Height - win->WinPos.Y;
	}

	// For operations that typically require a complete redraw of the win, just
	// go ahead and schedule that. We can therefore bypass any unneeded partial draws
	if (operation & (GUI_WIN_SET_CONTROLS|GUI_WIN_SHOW|GUI_WIN_OPEN|GUI_WIN_SIZE|GUI_WIN_SIZE_ON_OPEN))
	{
		app->AppOptions |= GUIAPP_OPT_PENDING_DRAW;
		win->InternalFlags |= GUIWFLAG_RECYCLED;
	}

	// OPEN creates an actual window (if it doesn't already exist), but does not yet show
	// it onscreen. If app sets GUIAPP->WinInfo.ParentInt/ParentHandle non-zero, then this
	// becomes the new window's parent
	if (operation & GUI_WIN_OPEN)
	{
		if (!win->BaseWindow)
		{
			// Have OS's GUI create the window, perhaps within a parent. Not yet visible
			if (!openWindow(app, win, operation))
			{
				app->Shared.SystemErrno = GUIERR_WINDOW_SYS;
	bad:		if ((operation & GUI_WIN_CREATE) || (win->InternalFlags & GUIWFLAG_AUTO_CLOSE)) close_win(app, win);
				else sys_close_win(app, win);
				app->Shared.Window = 0;
				return app->Shared.SystemErrno;
			}

			// Don't set size/position again (below) after the win is opened
			// (unless app wants MINSIZE)
			operation &= ~GUI_WIN_MOVE;
			if (!(operation & GUI_WIN_SET_MINSIZE)) operation &= ~GUI_WIN_SIZE;

			// Set minsize
			{
			XWIN_SETUP	setup;

			get_min_size(app, &win->Minimum);

			setup.size_Hints.flags = PMinSize;
			setup.size_Hints.min_width = win->Minimum.Width;
			setup.size_Hints.min_height = win->Minimum.Height;
			setup.wm_Hints.initial_state = NormalState;
			setup.wm_Hints.input = True;
			setup.wm_Hints.flags = StateHint|InputHint;
			XSetWMProperties(app->XDisplay, win->BaseWindow, 0, 0, 0, 0, &setup.size_Hints, &setup.wm_Hints, 0);
			}
		}
		else
		{
			operation &= ~GUI_WIN_SIZE_ON_OPEN;

			// Reset state as if a new window
			reset_win_state(app, win, GUIWFLAG_DRAW_ALL_CUSTOM|GUIWFLAG_DRAW_CLIP|GUIWFLAG_DRAW_RESIZE|GUIWFLAG_BANNER_ERASE|GUIWFLAG_PANEL_FORMAT|
								GUIWFLAG_MODAL|GUIWFLAG_EDIT_DONE|GUIWFLAG_RECYCLED|GUIWFLAG_HAS_SIZEABLE|GUIWFLAG_HAS_CENTERED|GUIWFLAG_MSGBOX_BTN);
		}
	}

	// =================================
	// Set MODAL (based upon GUIAPP->CreateFlags)
	if (operation & GUI_WIN_SET_MODAL)
	{
		if (app->Shared.CreateFlags & GUICREATE_MODAL_ON)
			set_modal(app, win);
		else
		{
			win->InternalFlags &= ~GUIWFLAG_MODAL;
			update_modal(app);
		}
	}

	// For the remaining operations, an X window must already have been opened (above)
	{
	register Window   xwin;

	if ((xwin = win->BaseWindow))
	{
		register void *   display;

		display = app->XDisplay;

		// Set the font now that we have an actual window. If the app didn't
		// previously do a GuiAppSetValue() GUI_APP_SET_FONT, then it gets an
		// appropriate default. Do this once only -- not for each window
		if (!app->GuiFont.CharWidth) initFont(app, win);

		// The host opens the (frame) window for the LV2 plugin, so we should not alter
		// titlebar if LV2
		if (!(app->AppOptions & GUIAPP_OPT_PLUGIN))
		{
			if (operation & GUI_WIN_SET_TITLEBAR)
			{
				// If title=0, window is displayed without a titlebar
				if (!app->Shared.WinInfo.TitleBar)
				{
					MWMHints             mwmhints;

					memset(&mwmhints, 0, sizeof(mwmhints));
					mwmhints.flags = MWM_HINTS_DECORATIONS;
					// mwmhints.decorations = 0;
					XChangeProperty(display, xwin, app->NoTitleAtom, app->NoTitleAtom, 32, PropModeReplace, (unsigned char *)&mwmhints, PROP_MWM_HINTS_ELEMENTS);

					win->InternalFlags |= GUIWFLAG_NOTITLEBAR;
				}
				else
				{
					XStoreName(display, xwin, app->Shared.WinInfo.TitleBar);
					win->InternalFlags &= ~GUIWFLAG_NOTITLEBAR;
				}

				drawFlags |= GUIWFLAG_DRAW_ALL;
			}
		}

		// Set various features that the caller wants. Make sure we store the app's
		// info in the GUIWIN before we call some routine that overwrites GUIAPP (ie, GuiCtlScale).

		// Set/Clear Banner
		if (operation & (GUI_WIN_SET_BANNER_COLOR|GUI_WIN_SET_BANNER_OPTIONS|GUI_WIN_SET_BANNER_TEXT))
		{
			register const char *	orig;

			orig = win->Banner.Text;
			if (operation & GUI_WIN_SET_BANNER_COLOR) win->Banner.Color = app->Shared.WinInfo.Banner.Color;
			if (operation & GUI_WIN_SET_BANNER_OPTIONS) win->Banner.Options = (unsigned char)(app->Shared.WinInfo.Banner.Options >> 24);
			if (operation & GUI_WIN_SET_BANNER_TEXT)
			{
				// If there's currently a banner, we need to erase that area before displaying the new text
				if (orig) win->InternalFlags |= GUIWFLAG_BANNER_ERASE;

				if (!(win->Banner.Text = app->Shared.WinInfo.Banner.Text))
				{
					// Reset to defaults for the next banner
					win->Banner.Color = GUICOLOR_PURPLE;
					win->Banner.Options = 0;
				}
				else
					orig++;
			}

			if (orig) drawFlags |= GUIWFLAG_DRAW_BANNER;
		}

		// Set GUICTLs. Don't scale them yet
		if (operation & GUI_WIN_SET_CONTROLS)
		{
			win->Ctls = app->Shared.WinInfo.ControlsList;
			clear_current_ctl(win);
			clear_pending(app);
		}

		// Save these so GuiCtlScale doesn't overwrite them. Also we want
		// setSelect() to bypass change_focus()
		if (operation & GUI_WIN_SET_FOCUS)
		{
			win->CurrentCtl = app->Shared.SelectedCtl;
			win->CurrentSubCtl = app->Shared.SelectedSubCtl;
		}

		// If a new panel is being installed, schedule a full panel redraw, and
		// resize. If an existing panel is being removed, then schedule a full
		// redraw. If swapping panels, schedule draw only the panelbar, plus resize
		// (to calc label padding)
		if (operation & GUI_WIN_SET_PANEL_ITEMS)
		{
			register GUI_PANEL_ITEM * orig;

			orig = win->Panel;
			if ((win->Panel = app->Shared.WinInfo.Panel.List))
				drawFlags |= (!orig ? (GUIWFLAG_DRAW_BACKGROUND|GUIWFLAG_PANEL_FORMAT) : (GUIWFLAG_DRAW_PANEL|GUIWFLAG_PANEL_FORMAT));
			else drawFlags |= (orig ? GUIWFLAG_DRAW_BACKGROUND : GUIWFLAG_DRAW_PANEL|GUIWFLAG_PANEL_FORMAT);
		}

		if (operation & GUI_WIN_SET_PANEL_NUM)
		{
			win->PanelSelect = app->Shared.WinInfo.Panel.PanelNum;
			drawFlags |= GUIWFLAG_DRAW_PANEL;
		}

		if (operation & GUI_WIN_SET_PANEL_RESERVE)
		{
			if ((win->PanelReserve = app->Shared.WinInfo.Panel.Reserve.Width))
				drawFlags |= GUIWFLAG_DRAW_PANEL_CUSTOM;
		}

		// Install any lower/upper preset btns
		if (operation & GUI_WIN_SET_PRESET_UPPER_STRS) win->UpperBtnsCtl.Ctl.PresetStrs = app->Shared.WinInfo.Presets.UpperStrs;
		if (operation & GUI_WIN_SET_PRESET_UPPER) win->UpperBtnsCtl.Ctl.PresetMask = app->Shared.WinInfo.Presets.UpperMask;
		if (operation & GUI_WIN_SET_PRESET_LOWER_STRS) win->LowerBtnsCtl.Ctl.PresetStrs = app->Shared.WinInfo.Presets.LowerStrs;
		if (operation & GUI_WIN_SET_PRESET_LOWER) win->LowerBtnsCtl.Ctl.PresetMask = app->Shared.WinInfo.Presets.LowerMask;

		//  =================================
		if (operation & (GUI_WIN_SCALE_CONTROLS|GUI_WIN_SET_MINSIZE))
			win->Minimum.Width = win->Minimum.Height = 0;

		// Scale the ctls, and calc the window's min size needed
		// to contain these ctls. Do this only if the caller asks for it
		if (operation & GUI_WIN_SCALE_CONTROLS)
		{
			win->InternalFlags &= ~(GUIWFLAG_HAS_SIZEABLE|GUIWFLAG_HAS_CENTERED);
			app->Shared.SelectedCtl = win->Ctls;
			if ((app->Shared.SystemErrno = GuiCtlScale(app))) goto bad;
		}
		else if (operation & GUI_WIN_SET_CONTROLS)
			check_for_sizeable(app, win);

		if (operation & (GUI_WIN_SET_PRESET_UPPER|GUI_WIN_SET_PRESET_UPPER_STRS))
		{
			init_preset_btns(app, &win->UpperBtnsCtl);
			drawFlags |= GUIWFLAG_DRAW_UPPER|GUIWFLAG_DRAW_CTLS|GUIWFLAG_DRAW_CUSTOM;
		}

 		if (operation & (GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_PRESET_LOWER_STRS))
		{
			init_preset_btns(app, &win->LowerBtnsCtl);
			drawFlags |= GUIWFLAG_DRAW_LOWER;
		}

		// If app wants to size/move the win to something other than the minimum, app
		// should have specified GUI_WIN_MOVE and/or SIZE without GUI_WIN_SET_MINSIZE.
		// In this case, app set GUIAPP->WinInfo.Area X, Y, Width, and Height

		// Does app want the window large enough only to fully display the (non-custom) content?
		if (operation & GUI_WIN_SET_MINSIZE)
		{
			register uint16_t		width, height;

			// See if any panel or preset btns affect our minimum width/height, and adjust min if so
			{
			register unsigned char	cnt;

			height = width = cnt = 0;

			// Add in preset btns width/height
			if (win->LowerBtnsCtl.NumOfLabels)
			{
				width = win->LowerBtnsCtl.Ctl.Width;
				cnt++;
			}
			if (win->UpperBtnsCtl.NumOfLabels)
			{
				if (width < win->UpperBtnsCtl.Ctl.Width) width = win->UpperBtnsCtl.Ctl.Width;
				cnt++;
			}

			height += (getMetric(app, GUIMETRIC_BUTTON|GUIMETRIC_YBORDER) * cnt);
			}

			// Add in panel width/height
			if (win->Panel)
			{
				register uint16_t		size;

				size = panelCalcLabelWidths(app, (win->InternalFlags|drawFlags) & GUIWFLAG_PANEL_FORMAT) + panel_reserved(app, win);
				if (width < size) width = size;
				height += getMetric(app, GUIMETRIC_PANELHEIGHT);
			}

			// Check Banner string width/height. If the window has just been created above,
			// we may not have had a chance yet to get back to GuiAppGetMsg and collect the
			// actual size. We'll have to go by the size set so far
			if (win->Banner.Text)
			{
				GuiTextDrawMsg(app, win->Banner.Text, &win->BannerArea, (((uint32_t)win->Banner.Options) << 24) | GUIDRAW_FULL_WINDOW | GUIDRAW_NO_DRAW);
				app->Postpone.Mouse.AbsX -= app->Postpone.Mouse.X;
				if (width < app->Postpone.Mouse.AbsX) width = app->Postpone.Mouse.AbsX;
				height += win->BannerArea.Bottom - win->BannerArea.Top;
			}

			// If there are sizeable ctls, call each ctl's CmdFunc to ask its desired size
//			if (!(operation & GUI_WIN_SCALE_CONTROLS) && (win->InternalFlags & GUIWFLAG_HAS_SIZEABLE) resize_ctls(app, 0);

			// Finalize minimum width/height needed to show all contents of the window
			if (win->Minimum.Width < width) win->Minimum.Width = width;
			win->Minimum.Height += height;

			// If caller has set SIZE_ON_OPEN (as well as SET_MINSIZE), then resize
			// the window only if it was opened now (ie, don't resize an existing window)
			if (operation & GUI_WIN_SIZE_ON_OPEN)
			{
				win->WinPos.Width = win->Minimum.Width;
				win->WinPos.Height = win->Minimum.Height;
				operation |= GUI_WIN_SIZE;
			}
		}

		// Do any move/size now (whether it be because WinInfo.Area was set,
		// or because app wants SIZE_ON_OPEN)
		if (operation & GUI_WIN_MOVE) XMoveWindow(display, get_x_win(app, win), win->WinPos.X, win->WinPos.Y);

		if (!(win->InternalFlags & GUIWFLAG_RECYCLED))
		{
			if (operation & GUI_WIN_SIZE) window_size(app, win);

			// Show/Hide the window
			if (operation & GUI_WIN_SHOW) window_visibility(app, win, 1);
		}
		else
			win->InternalFlags |= (operation & (GUI_WIN_SIZE|GUI_WIN_SHOW));

		if (operation & GUI_WIN_HIDE) window_visibility(app, win, 0);
	}
	}

	// Let app chose to initially discard certain events. emptyMsgQueue will check if
	// the win is mapped
	if (operation & GUI_WIN_EMPTY_QUEUE) emptyMsgQueue(app, win, app->Shared.QueueTypes);

	// Set focus (after any SET_CONTROLS/PRESETS above)
	if (operation & GUI_WIN_SET_FOCUS)
	{
		register GUICTL *	ctl;

		if ((ctl = win->CurrentCtl))
		{
			if (ctl == GUISELECT_UPPERBTN) ctl = &win->UpperBtnsCtl.Ctl;
			if (ctl == GUISELECT_LOWERBTN) ctl = &win->LowerBtnsCtl.Ctl;
			win->CurrentCtl = app->Shared.SelectedCtl = ctl;
			app->Shared.SelectedSubCtl = win->CurrentSubCtl;
			ctlSetSelect(app);
		}
	}
	// If he specified a set of ctls without specifying focus, then set focus
	// to the first ctl
	else if (operation & GUI_WIN_SET_CONTROLS)
		GuiCtlNext(app);

	// Submit any draw requests made above
	SUBMIT_UPDATE(app, win, filter_flags(win, drawFlags), "GuiWinSetValue");

	return 0;
}

static void get_min_size(register GUIAPPHANDLE app, register GUISCREENINFO * ptr)
{
	ptr->Width = app->GuiFont.CharWidth * 8;
	ptr->Height = app->GuiFont.Height * 4;
}

uint32_t GuiAppGetValue(GUIAPPHANDLE app, uint32_t operation)
{
	// This operation directly returns just one value
	if (operation & GUI_APP_GET_CLOCK)
	{
		struct timespec      tv;

		clock_gettime(CLOCK_MONOTONIC, &tv);
		return (uint32_t)((1000 * tv.tv_sec) + (tv.tv_nsec/1000000));
	}

	// ====================================
	// These operations can return multiple values in GUIAPP->AppInfo
	// ====================================
	{
	register GUIAPP_INFO *	info;

	info = (GUIAPP_INFO *)&app->Shared.AppInfo;
	if (operation & GUI_APP_GET_SCREENSIZE)
		get_screen_size(app, &info->Screen);
	if (operation & GUI_APP_GET_TIMEOUT)
		info->TimeOut = app->TimeoutAmt;
	if (operation & GUI_APP_GET_ONESHOT)
		info->OneShot = (app->AppOptions & GUIAPP_OPT_ONESHOTTIMER) ? 1 : 0;
	if (operation & GUI_APP_GET_POLL)
	{
		// Query poll state returns 0=off, 1=on, 2=plugin, 3=plugin with poll on
		info->PollState = (app->AppOptions & (GUIAPP_OPT_PLUGIN|GUIAPP_OPT_POLL));
	}
	}

	return 0;
}


uint32_t GuiAppSetValue(GUIAPPHANDLE app, uint32_t operation)
{
	register GUIAPP_INFO *	info;

	info = (GUIAPP_INFO *)&app->Shared.AppInfo;

	if (!app->BlockingWin)
	{
		if (operation & (GUI_APP_SET_TIMEOUT|GUI_APP_SET_ONESHOT))
		{
			struct timespec      tv;

			if (operation & GUI_APP_SET_TIMEOUT) app->TimeoutAmt = info->TimeOut;
			if (operation & GUI_APP_SET_ONESHOT)
			{
				app->AppOptions &= ~GUIAPP_OPT_ONESHOTTIMER;
				if (app->TimeoutAmt && info->OneShot) app->AppOptions |= GUIAPP_OPT_ONESHOTTIMER;
			}
			if (app->AppOptions & GUIAPP_OPT_PLUGIN)
			{
				clock_gettime(CLOCK_MONOTONIC, &tv);
				app->Grab.Timeout = (uint32_t)((1000 * tv.tv_sec) + (tv.tv_nsec/1000000));
			}
		}

		if (operation & GUI_APP_SET_POLL)
		{
			if (info->PollState > 3) return GUIERR_VAL_LIMIT;
			app->AppOptions = (app->AppOptions & ~(GUIAPP_OPT_PLUGIN|GUIAPP_OPT_POLL)) | info->PollState;
		}
	}

	if (operation & GUI_APP_SET_BELL)
	{
		app->AppOptions &= ~GUIAPP_OPT_ERROR_BELL;
		if (info->Bell) app->AppOptions |= GUIAPP_OPT_ERROR_BELL;
	}

	if (operation & GUI_APP_SET_MSGTIMEOUT)
	{
		app->AppOptions &= ~GUIAPP_OPT_TIMEOUT_MSGBOX;
		if (info->MsgBoxTimeOut) app->AppOptions |= GUIAPP_OPT_TIMEOUT_MSGBOX;
	}

	return 0;
}
















// ================================
//  "File/Dir picker" Dialog
// ================================

static char * str_chrA(char *str, char chr)
{
	register char	tempch;

	if ((tempch = *str))
	{
		do
		{
			if (tempch == chr) return str;
		} while ((tempch = *(++str)));
	}

	// Not found
	return 0;
}

/********************* createMultDirs() *******************
 * Creates as many dirs as are specified in the
 * nul-terminated string pointed to by dirname.
 *
 * dirname =	The names of directories to create, each
 *				separated by a backslash (but no backslash
 *				at the head or tail of the string).
 *
 * RETURNS: 1 if success, 0 if error.
 */

static unsigned long createMultDirs(char *dirname, unsigned char isDir)
{
	register char *		ptr;
	register char *		pathbuf;

	pathbuf = dirname;

	// Skip drive
	if (dirname[0] == '/') ++dirname;

	// Another sub-dir to create?
	while (*dirname)
	{
		// Isolate next sub-dir name
		if (!(ptr = str_chrA(dirname, '/')))
		{
			if (!isDir) break;
		}
		else
		{
			// Nul-term path
			*ptr = 0;
		}

		if (mkdir(pathbuf, 0700) == -1 && errno != EEXIST)
		{
			if (ptr) *ptr = '/';
			return 0;
		}

		if (!ptr) break;

		// Restore overwritten char
		*ptr = '/';
		dirname = ++ptr;
	}

	return 1;
}

static uint32_t home_path(register char * buffer)
{
	register const char *	ptr;
	register uint32_t			len;

	len = 0;
	if ((ptr = getenv("HOME")))
	{
		strcpy(buffer, ptr);
		len = strlen(buffer);
	}

	buffer[len] = 0;
	return len;
}

static GUILIST_LINK * link_into_list(register GUILIST_LINK * list, register GUILIST_LINK * item)
{
	register GUILIST_LINK *	current;
	register GUILIST_LINK *	previous;

	if ((current = list))
	{
		previous = 0;
		do
		{
			if (strcasecmp(&item->String[0], &current->String[0]) < 0)
			{
				if (previous) break;
				goto out2;
			}

			previous = current;
		} while ((current = current->Next));

		previous->Next = item;
		goto out;
	}

out2:
	list = item;
out:
	item->Next = current;
	return list;
}

static void free_dir(register GUIWINHANDLE win)
{
	register	GUILIST_LINK *		items;
	register	GUILIST_LINK *		next;
	register struct FILEDLG * guifile;

	guifile = &win->FileDlg;

	if ((items = guifile->CurrentList))
	{
		do
		{
			next = items->Next;
			free(items);
		} while ((items = next));
	}

	guifile->CurrentList = 0;
}

static void show_back_btn(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register const char *			ptr;

	ptr = win->FileDlg.PathBuffer;
	ptr = (!ptr[0] || !ptr[1]) ? &NoBackStr[0] : &BackStr[0];
	if (win->FileDlg.NavigateBtns.Ctl.Label != ptr)
	{
		win->FileDlg.NavigateBtns.Ctl.Label = ptr;
		GUICTLUPDATE(app, win, &win->FileDlg.NavigateBtns.Ctl, GUIUPDATE_VALUE|GUIUPDATE_ALL_SUBCTLS, "show_back_btn()");
	}
}

static int32_t filterStub(void * appData, GUIAPPHANDLE app)
{
	register struct FILEDLG *  guifile;

	guifile = &app->Shared.Window->FileDlg;
	if (app->Shared.Command & GUICMD_GET_STR)
	{
		register unsigned char	cnt;

		if (!(cnt = app->Shared.StrCount))
		{
			app->Shared.Buffer = &AllFilesStr[0];
			goto out;
		}

		if (!(guifile->FileFlags & GUIFILE_FILTER_FUNC))
		{
			register const char *	ptr;

			ptr = (const char *)guifile->Filter.Ctl.Ptr;
			while (--cnt && ptr[0])
			{
				while (*ptr++);
			}
			app->Shared.Buffer = ptr;
		}
	}

//	else if (app->Shared.Command & GUICMD_GET_STR_WIDTH)
//		strcpy((char *)app->Shared.Buffer, &AllFilesStr[0]);

	if (guifile->FileFlags & GUIFILE_FILTER_FUNC)
		return ((((GUICMDFUNC *)guifile->Filter.Ctl.Ptr)(appData, app)));
out:
	return 0;
}

static int32_t do_nav_btn(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register char *			ptr;

	ptr = win->FileDlg.PathBuffer;
	switch (app->Shared.SelectedSubCtl)
	{
		case 0:
		{
			home_path(ptr);
			break;
		}

		case 1:
		{
			home_path(ptr);
			strcat(ptr, "/Desktop");
			break;
		}

		case 2:
		{
root:		ptr[0] = '/';
			ptr[1] = 0;
			break;
		}

		default:
		{
			register uint32_t		len;

			if (win->FileDlg.NavigateBtns.Ctl.Label == &NoBackStr[0]) return 0;

			if ((len = strlen(ptr)))
			{
				if (ptr[len - 1] == '/') --len;
				while (len && ptr[len - 1] != '/') --len;
				ptr[len] = 0;
			}

			if (!len) goto root;
		}
	}

	show_back_btn(app, win);
	return 1;
}

/****************** set_fn_ctl() ******************
 * Copies the passed string to the "Name:" EDIT ctl.
 */

static void set_fn_ctl(GUIAPPHANDLE app, GUIWINHANDLE win, const char *fn)
{
	register struct FILEDLG *	guifile;

	guifile = &win->FileDlg;

	guifile->Filename.StartCursorPos = guifile->Filename.CursorPos = 0;
	strncpy(&guifile->FileBuffer[0], fn, FILEDLG_SIZEOF_FILENAME);

	// If the Name: ctl is currently shown, redraw it
	if (!(guifile->FileFlags & GUIFILE_NO_NAME))
	{
		GUICTLUPDATE(app, win, &guifile->Filename.Ctl, GUIUPDATE_VALUE, "set_fn_ctl()");

		// Set/Clear changed flag
		guifile->Filename.Ctl.Flags &= ~GUICFLAG_HAS_CHANGED;
		if (guifile->Filename.Hash != GuiTextHash(&guifile->FileBuffer[0]))
			guifile->Filename.Ctl.Flags |= GUICFLAG_HAS_CHANGED;
	}
}

static void list_dir(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	DIR *				dirp;
	char *			fn;
	uint32_t			len;
	register struct FILEDLG * guifile;

	guifile = &win->FileDlg;

	// Free any existing listing
	free_dir(win);

	// Open the dir whose name is in PathBuffer[]
	fn = guifile->PathBuffer;
	for (;;)
	{
		len = strlen(fn);
		if (!len || fn[len - 1] != '/') fn[len++] = '/';
		fn[len] = '.';
		fn[len+1] = 0;

		if ((dirp = opendir(fn))) break;

		// If the dir doesn't exist, remove the last
		// dir name from the path and try again
		fn[len] = 0;
		app->Shared.SelectedSubCtl = -1;	// Back btn
		if ((errno != ENOTDIR && errno != ENOENT) || !do_nav_btn(app, win)) goto err;
	}

	// Init list
	guifile->DirCount = 0;
	app->Shared.SelectedCtl = &guifile->FileList.Ctl;
	GuiListInit(app, 0);

	{
	struct dirent *	dirEntryPtr;
	GUILIST_LINK *		dirItems;
	GUILIST_LINK *		fileItems;
	uint16_t				widest;
	uint16_t				fileListPadding;
	const char *		extStr;

	set_ctl_font(app, GUICFLAG_SMALLTEXT);
	fileListPadding = GuiTextWidth(app, win, "<>");
	dirItems = fileItems = 0;
	widest = 0;

	extStr = 0;
	if ((app->Shared.StrCount = guifile->Filter.Value) && !(guifile->FileFlags & GUIFILE_FILTER_FUNC))
	{
		app->Shared.Command = GUICMD_GET_STR;
		filterStub(0, app);
		extStr = app->Shared.Buffer;
		guifile->Filter.Ctl.IdNumber = strlen(extStr) + 1;
	}

	while ((dirEntryPtr = readdir(dirp)))
	{
		register char *			namePtr;

		namePtr = dirEntryPtr->d_name;
		if (namePtr[0] != '.')
		{
			uint32_t					val;
			uint16_t					width;
			unsigned char			dirFlag;
			{
			register char			chr;

			app->Shared.FilterStrLen = width = 0;
			while ((chr = *namePtr++))
			{
				fn[len + width++] = chr;

				// Isolate any .xxx extension string on the filename
				if (chr == '.') app->Shared.FilterStrLen = width;
			}
			}
			fn[len + width] = 0;

			{
			struct stat *			info;

			info = (struct stat *)&app->Shared.BinaryData[0];
			val = stat(&fn[0], info);
			dirFlag = (info->st_mode & S_IFDIR) ? 1 : 0;
			}
			if (!val)
			{
				// List only dirs if DIR dialog
				if ((guifile->FileFlags & GUIFILE_DIR) && !dirFlag) continue;

				// Does user want to filter by extension (or does he want "All files")?
				// Is this a file (not dir)?
//				if ((app->Shared.StrCount = guifile->Filter.Value) && !dirFlag)
				if (guifile->Filter.Value && !dirFlag)
				{
					// Did the filename have an extension?
					val = GUIERR_IGNORE;
					if (app->Shared.FilterStrLen > 1 && app->Shared.FilterStrLen < width)
					{
						// Upper-case the extension for an easier match. The App's extensions
						// must be upper-case
						{
						register char			chr;

						app->Shared.FilterStr = namePtr = &fn[len + app->Shared.FilterStrLen];
						while ((chr = *namePtr))
						{
							if (chr >= 'a' && chr <= 'z') chr &= 0x5f;
							*namePtr++ = chr;
						}
						}

						app->Shared.FilterStrLen = width - app->Shared.FilterStrLen;

						//  If app supplied a CmdFunc, do a FILTER_STR cmd
						if (!extStr)
						{
							app->Shared.Command = GUICMD_FILTER_STR;
							app->Shared.SelectedCtl = &guifile->Filter.Ctl;
							val = ((GUICMDFUNC *)guifile->Filter.Ctl.Ptr)(win->AppData, app);
						}

						// If app instead supplied a string of extensions, get the one selected
						// by the enduser and filter by that
						else if (guifile->Filter.Ctl.IdNumber == app->Shared.FilterStrLen + 1 &&
								!memcmp(app->Shared.FilterStr, extStr, guifile->Filter.Ctl.IdNumber))
						{
							val = 0;
						}
					}

					if (guifile->FileFlags & GUIFILE_FILTER_OUT) val -= GUIERR_IGNORE;
					if (val) continue;
				}

				{
				register GUILIST_LINK *	item;

				if (!(item = malloc(sizeof(GUILIST_LINK) + width))) break;
				namePtr = dirEntryPtr->d_name;
				memcpy(&item->String[0], namePtr, width + 1);

				if (dirFlag)
				{
					width = fileListPadding;
					guifile->DirCount++;
					dirItems = link_into_list(dirItems, item);
				}
				else
				{
					width = 0;
					fileItems = link_into_list(fileItems, item);
				}
				}
				guifile->FileList.List.NumOfItems++;

				width += GuiTextWidth(app, win, namePtr);
				if (width > widest) widest = width;
			}
		}
	}

	guifile->FileList.List.ColumnWidth = widest;

	closedir(dirp);

	guifile->CurrentList = dirItems;
	if (fileItems)
	{
		if (!dirItems)
			guifile->CurrentList = fileItems;
		else
		{
			while (dirItems->Next) dirItems = dirItems->Next;
			dirItems->Next = fileItems;
		}
	}
	}
err:
	// Redraw the Path description
	fn[len] = 0;
	GUICTLUPDATE(app, win, &win->FileDlg.PathDesc.Ctl, GUIUPDATE_VALUE, "list_dir()");
}

static void upd_file_list(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	GUICTLUPDATE(app, win, &win->FileDlg.FileList.Ctl, GUIUPDATE_VALUE, "upd_file_list");
	list_dir(app, win);
}

static void guifile_nav(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	do_nav_btn(app, win);
	upd_file_list(app, win);
//	list_dir(app, win);
//	GUICTLUPDATE(app, win, app->Shared.SelectedCtl, GUIUPDATE_VALUE, "guifile_nav");
}

static int32_t guifile_pathdesc(void * userdata, GUIAPPHANDLE app)
{
	GUIAREA *      				area;

	area = app->Shared.Area;
	if (app->Shared.Command & (GUICMD_RESIZE|GUICMD_GET_MIN_HEIGHT))
	{
		register GUICTL *		ctl;

		ctl = app->Shared.SelectedCtl;
		ctl->Height = app->GuiFont.Height;
	}

	else if (app->Shared.Command & GUICMD_DRAW)
	{
		register GUIWINHANDLE	win;
		WORDDESC *  				temp;
		register WORDDESC *  	stack;
		uint16_t						spacing;
		GUIBOX						box;

		win = app->Shared.Window;
		app->AppOptions |= GUIAPP_OPT_PATH;
		GuiTextSetSmall(app, win);

		temp = stack = break_into_words(app, win, win->FileDlg.PathBuffer);

		if (stack < (WORDDESC *)(&app->Shared.String[PATH_MAX]))
		{
			memcpy(&box, &area->Box, sizeof(GUIBOX));
			spacing = app->GuiFont.CharWidth << 1;
			box.Right -= box.Left;
			box.Right += spacing;
			do
			{
				if (box.Right < stack->Width + spacing) break;
				box.Right -= (stack->Width + spacing);
			} while (++stack < (WORDDESC *)(&app->Shared.String[PATH_MAX]));

			if (stack > temp)
			{
				register	char *	fn;
				WORDDESC *  		temp2;

				setColor(win, GUICOLOR_GRAY);

				temp2 = (WORDDESC *)(&app->Shared.String[PATH_MAX]);
				fn = win->FileDlg.PathBuffer;
				while (--temp2 >= stack) fn += temp2->Blank + temp2->Len;

				memcpy(&box, &area->Box, sizeof(GUIBOX));
				while (--stack >= temp)
				{
					char	buffer[80];

					fn += stack->Blank;
					memcpy(&buffer[0], fn, stack->Len);
					buffer[stack->Len] = 0;
					fn += stack->Len;
					GuiTextDraw(app, box.Left, box.Top, &buffer[0]);
					box.Left += stack->Width + spacing;
				}
			}
		}
	}

	return 0;
}

/************* guifile_list() **************
 * Displays the list of file/dir names.
 */

static int32_t guifile_list(void * userdata, GUIAPPHANDLE app)
{
	register GUIWINHANDLE		win;
	register	GUILIST_LINK *		items;

	if (app->Shared.Command & GUICMD_DRAW)
	{
		win = app->Shared.Window;
		if ((items = win->FileDlg.CurrentList))
		{
			win->FileDlg.FileList.Ctl.Color = (GUICOLOR_DARKGREEN << 4) | GUICOLOR_GREEN;
			do
			{
				char *	label;

				if (app->Shared.Area->ItemIndex >= win->FileDlg.DirCount)
				{
					win->FileDlg.FileList.Ctl.Color = (GUICOLOR_BLACK << 4) | GUICOLOR_BLUE;
					label = &items->String[0];
				}
				else
				{
					label = &app->Shared.String[0];
					sprintf(label, "<%s>", &items->String[0]);
				}

				if (GuiListDrawItem(app, label)) break;
			} while ((items = items->Next));
		}
	}

	return 0;
}

/********************* GuiFileDlg() ********************
 * Get the user's choice of filename to load and copies it to
 * buffer[].
 */

int32_t GuiFileDlg(GUIAPPHANDLE app, GUIWINHANDLE win, const void * filterData, uint32_t flags)
{
	register struct FILEDLG *   guifile;

	// Can't open if a MsgBox/Help/Numpad or another file dialog are currently in operation
	if (app->BlockingWin || (win && ((win->InternalFlags & (GUIWFLAG_FILE_DLG|GUIWFLAG_NUMPAD_DLG|GUIWFLAG_HELP_DLG)) ||

	// Also can't show numpad if this window is currently being drawn
		(win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS))))
	{
#ifdef DEBUG_PRESETDLG
		if (win && win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
			printf("ERROR: Called GuiFileDlg while the window is being drawn!\r\n");
		else
			printf("ERROR: GuiFileDlg called recursively!\r\n");
#endif
		return GUIERR_ERROR;
	}

	// Create/setup the window
	if (flags & GUIFILE_DEF_TITLE) app->Shared.WinInfo.TitleBar = (flags & GUIFILE_SAVE) ? "Save" : "Load";
	win = createDialog(app, win, GUIWFLAG_FILE_DLG);

	win->Options = GUIWIN_OPT_ESC_KEY_CANCEL|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_TAB_NEXT_CTL|
						GUIWIN_OPT_LIST_KEY_FOCUS;

	// Set the lower preset btns
	if (flags & GUIFILE_DEF_BUTTONS)
		app->Shared.WinInfo.Presets.LowerMask = (flags & GUIFILE_SAVE) ?	GUIBTN_CANCEL_SHOW|GUIBTN_SAVE_SHOW : GUIBTN_CANCEL_SHOW|GUIBTN_LOAD_SHOW;

	guifile = &win->FileDlg;
	memset(&guifile->CurrentList, 0, sizeof(GUICTL_PUSH) + sizeof(GUICTL_ARROWS) + sizeof(GUICTL_EDIT)
			+ sizeof(GUICTL_AREA) + sizeof(GUICTL_LIST) + sizeof(void *));
	guifile->PathBuffer = app->Shared.PathBuffer;
	guifile->FileFlags = flags;
	guifile->NavigateBtns.Ctl.Next = &guifile->PathDesc.Ctl;
	if (flags & GUIFILE_DIR) filterData = 0;
	if (filterData)
	{
		guifile->Filter.Ctl.Flags = GUI_ARROWS_TYPE|GUICFLAG_CMD_FUNC|GUICFLAG_CENTER_OFF;
		guifile->Filter.Ctl.Next = &guifile->PathDesc.Ctl;
		guifile->NavigateBtns.Ctl.Next = &guifile->Filter.Ctl;
		guifile->Filter.Heading = "Show";
		guifile->Filter.Ctl.Ptr = filterData;
		guifile->Filter.Ctl.CmdFunc = &filterStub;
		guifile->Filter.Value = 1;
	}

	guifile->PathDesc.Ctl.Flags = GUI_AREA_TYPE|GUICFLAG_CMD_FUNC|GUICFLAG_X_EXPAND;
	guifile->PathDesc.Ctl.LineNum = -1;
	guifile->PathDesc.Ctl.CmdFunc = guifile_pathdesc;
	guifile->PathDesc.Ctl.Next = (flags & GUIFILE_NO_NAME) ? &guifile->FileList.Ctl : &guifile->Filename.Ctl;

	guifile->Filename.Ctl.Next = &guifile->FileList.Ctl;
	guifile->Filename.Ctl.Flags = GUI_EDIT_TYPE|GUICFLAG_X_EXPAND|GUICFLAG_TRIM_SPACES;
	guifile->Filename.Ctl.LineNum = -1;
	guifile->Filename.Ctl.Label = "Name:";
	guifile->Filename.MaxChars = FILEDLG_SIZEOF_FILENAME - 1;
	guifile->Filename.Buffer = &guifile->FileBuffer[0];
	guifile->FileBuffer[0] = 0;

	guifile->FileList.Ctl.Flags = GUI_LIST_TYPE|GUICFLAG_X_EXPAND|GUICFLAG_Y_EXPAND|GUICFLAG_SMALLTEXT,
	guifile->FileList.Ctl.LineNum = -1;
	guifile->FileList.Ctl.CmdFunc = &guifile_list;
	guifile->FileList.Ctl.YSpan = -8;

	// If he initialized the path buffer to non-nul, then use this as the initial choice
	{
	register char *	ptr;
	uint32_t				len;

	ptr = guifile->PathBuffer;
	if ((len = strlen(ptr)))
	{
		// If not the DIR dialog, then break off any filename from the path
		if (!(flags & GUIFILE_DIR))
		{
			while (len && ptr[len - 1] != '/') --len;
			strncpy(&win->FileDlg.FileBuffer[0], &ptr[len], FILEDLG_SIZEOF_FILENAME);
			ptr[len] = 0;	// Chop off from PathBuffer

			// Set EDIT's CHKSUM so we can identify if user changes it
			guifile->Filename.Hash = GuiTextHash(&win->FileDlg.FileBuffer[0]);
		}
	}
	if (!len)
	{
		if (!(flags & GUIFILE_DEF_HOMEDIR) || !(len = home_path(ptr)))
		{
			if (!(flags & GUIFILE_DEF_EXEDIR) || !(len = GuiExeGetPath(ptr)))
			{
				if (!(flags & GUIFILE_DEF_CURRENTDIR) || !getcwd(ptr, PATH_MAX))
				{
					ptr[len++] = '/';
					ptr[len] = 0;
				}
			}
		}
	}

	guifile->NavigateBtns.NumOfLabels = 4;
	guifile->NavigateBtns.Ctl.Flags = filterData ? GUI_PUSH_TYPE|GUICFLAG_LABELBOX|GUICFLAG_SMALLTEXT|GUICFLAG_CENTER_ON :
																GUI_PUSH_TYPE|GUICFLAG_LABELBOX|GUICFLAG_SMALLTEXT|GUICFLAG_CENTER_ON|GUICFLAG_CENTER_OFF;
	guifile->NavigateBtns.Ctl.Label = &BackStr[0];
	guifile->NavigateBtns.Ctl.PresetUpdateMask = app->Shared.WinInfo.Presets.LowerMask;

	// Set or clear the Banner string
	if (flags & GUIFILE_NO_HEADING) app->Shared.WinInfo.Heading = 0;
	}

	// Scale the ctls
	app->Shared.WinInfo.ControlsList = &guifile->NavigateBtns.Ctl;
	app->Shared.CreateFlags = 0;

	GuiWinSetValue(app, GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_CONTROLS|GUI_WIN_SCALE_CONTROLS|GUI_WIN_SET_MINSIZE|GUI_WIN_SET_BANNER_TEXT|GUI_WIN_SHOW);

	// If "New Folder" as well as "No name", scale the dual-purpose EDIT for the former use only
	if ((win->LowerBtnsCtl.Ctl.PresetMask & GUIBTN_NEW_FOLDER_SHOW) & (flags & GUIFILE_NO_NAME))
	{
		app->Shared.CreateFlags = 0;
		app->Shared.SelectedCtl = &guifile->Filename.Ctl;
		GuiCtlScale(app);
	}
	win->InternalFlags |= (GUIWFLAG_HAS_SIZEABLE|GUIWFLAG_HAS_CENTERED);

	show_back_btn(app, win);
	list_dir(app, win);

	app->InternalAppFlags &= ~GUIAPP_BYPASS_RESTRICT;

	return 0;
}

static uint32_t append_fn_to_path(register struct FILEDLG * guifile)
{
	register uint32_t		len;
	register char *		ptr;

	len = 0;
	if ((len = guifile->FileBuffer[0]))
	{
		ptr = guifile->PathBuffer;
		len = strlen(ptr);
		if (len && ptr[len - 1] != '/') ptr[len++] = '/';
		strcpy(&ptr[len], &guifile->FileBuffer[0]);
	}

	return len;
}

static int32_t handle_file_msg(register GUIAPPHANDLE app, GUIWINHANDLE win)
{
	uint32_t				cmd;
	register struct FILEDLG *   guifile;

	guifile = &win->FileDlg;
	cmd = app->Shared.Command;

	// Pressed Enter key in the "Name" ctl
	if (GuiMsgActionIs(cmd, GUIMSG_ACTION_EDIT_DONE))
	{
final2:
		// If Name = "", keep going
		if (!guifile->FileBuffer[0]) goto ignore;

		// Fake an OK preset btn for below
		cmd = GUIMSG_TYPE_MOUSE_ON | GUIMSG_TYPE_PRESET | GUIMSG_ACTION_CLICK;
		app->Shared.SelectedSubCtl = GUIBTN_OK;
	}

	// One of the preset btns
	if (GuiMsgIsPreset(cmd))
	{
		register unsigned char	btnNum;
		int32_t		response;

		response = GUIERR_IGNORE;
		btnNum = app->Shared.SelectedSubCtl;

		// Is the "New Folder" dialog being displayed?
		if (win->Ctls == &guifile->Filename.Ctl)
		{
			if (btnNum == GUIBTN_OK)
			{
				if (append_fn_to_path(guifile))
				{
					createMultDirs(guifile->PathBuffer, 1);
					upd_file_list(app, win);
				}
			}
			win->Ctls = &guifile->NavigateBtns.Ctl;
			win->CurrentCtl = guifile->Filename.Ctl.Next = &guifile->FileList.Ctl;
			win->Banner.Text = (const char *)app->GroupStack[GROUPSTACKSIZE - 1].GroupCtl;
			win->CurrentSubCtl = 0;
			win->LowerBtnsCtl.Ctl.PresetMask = guifile->NavigateBtns.Ctl.PresetUpdateMask;
updnam:	guifile->FileBuffer[0] = 0;
			initCtlVals(app, &guifile->Filename.Ctl);
			GuiWinUpdate(app, win, 0);
			goto ignore;
		}

		else switch (btnNum)
		{
			// if "New Folder", create it
			case GUIBTN_NEW_FOLDER:
			{
				// Show only the Name ctl, plus Ok/Cancel presets, and a Header
				app->GroupStack[GROUPSTACKSIZE - 1].GroupCtl = (GUICTL_GROUPBOX *)win->Banner.Text;
				win->Banner.Text = "Type the name for the new folder.";
				win->CurrentCtl = win->Ctls = &guifile->Filename.Ctl;
				win->CurrentSubCtl = 0;
				guifile->Filename.Ctl.Next = 0;
				win->LowerBtnsCtl.Ctl.PresetMask = GUIBTN_OK_SHOW|GUIBTN_CANCEL_SHOW;
				goto updnam;
			}

			// If "Delete" then erase file or dir
			case GUIBTN_DEL:
			{
				register uint32_t	len;

				if ((len = append_fn_to_path(guifile)))
				{
					unlink(guifile->PathBuffer);
					guifile->PathBuffer[len] = 0;
					win->CurrentCtl = &guifile->Filename.Ctl;
					win->CurrentSubCtl = 0;
					goto list;
				}

				break;
			}

			// If "Cancel" then return GUIERR_CANCEL
			case GUIBTN_ABORT:
			case GUIBTN_CANCEL:
			{
				response = GUIERR_CANCEL;
				break;
			}

			// For any other preset btn, we format the complete path name
			// in PathBuffer, including anything in the "Name" EDIT ctl.
			// Then we pass this to the app's "PresetBtn" callback if he
			// supplied one. He will return GUIERR_DONE, GUIERR_QUIT, GUIERR_TIMEOUT,
			// GUIERR_CANCEL, or GUIERR_ERROR if he wants the File Dialog to close
			// with one of those return values. Otherwise, to keep the dialog going,
			// he returns 0 if he wants the lib to take its default action, GUIERR_IGNORE
			// if he wants the dialog to ignore the button, or some other GUIERR value
			// that will be returned by GuiAppGetMsg().
			//
			// If closing with those value. returns the selection
			default:
			{
				register uint32_t		len;
				register char *		ptr;

				// If a FILE dialog, and there's no filename part, then keep going
				if (!(guifile->FileFlags & GUIFILE_DIR) && !guifile->FileBuffer[0]) goto ignore;

				ptr = guifile->PathBuffer;
				len = strlen(ptr);

				// Append the filename (FileBuffer) to the path. Strip any terminating '/'
				// off the path, even if it's a dir
				if (guifile->FileBuffer[0])
				{
					if (len && ptr[len - 1] != '/') ptr[len++] = '/';
					strcpy(&ptr[len], &guifile->FileBuffer[0]);
				}
				else if (len && ptr[len - 1] == '/') ptr[--len] = 0;

				// Give the app access to it
				app->Shared.PathBuffer = guifile->PathBuffer;

				// If user supplied a callback, let him process this file
				if (!guifile->Filename.Ctl.Ptr || !(response = ((GUICMDFUNC *)guifile->Filename.Ctl.Ptr)(win->AppData, app)))
				{
					// Return GUIERR_DONE, and GUIAPP->SelectedSubCtl is GUIBTN_xxx
					app->Shared.Command = cmd;
					app->Shared.SelectedSubCtl = btnNum;
					response = GUIERR_DONE;
				}
			}
		}

		if (response < 0) close_win(app, win);
		return response;
	}

	if (win->Ctls == &guifile->Filename.Ctl)
	{
		switch (GuiMsgAction(cmd))
		{
			case GUIMSG_ACTION_WINDOW_DRAW:
				goto draw;
			case GUIMSG_ACTION_WINDOW_CLOSE:
				goto close;
		}
	}
	else
	{
		// Has the user selected a new item in the file list via single click or arrow keys?
		if (GuiMsgIsValueChange(cmd) && app->Shared.SelectedCtl == &guifile->FileList.Ctl)
		{
			register uint32_t			len;
			register	GUILIST_LINK *	items;

			// A file (not dir) name?
			if ((len = guifile->FileList.List.CurrItemNum) >= guifile->DirCount)
			{
				// Copy the name to FileBuffer (even if ctl is hidden) if it's a filename
				items = guifile->CurrentList;
				while (len-- && (items = items->Next));
				if (items) set_fn_ctl(app, win, &items->String[0]);
			}

			// Fall through
		}

		// Double-clicked a name in the list, or pressed Enter on it
		if (GuiMsgActionIs(cmd, GUIMSG_ACTION_LIST_DONE))
		{
			register uint32_t			len;
			register	GUILIST_LINK *	items;

			// The above GuiMsgIsValueChange should have caught any new file selection, and copied its
			// string to FileBuffer

			// If he clicked on a filename, then we have our pick
			if ((len = guifile->FileList.List.CurrItemNum) >= guifile->DirCount) goto final2;

			// Otherwise, user clicked on a directory name, so dive into it
			items = guifile->CurrentList;
			while (len-- && (items = items->Next));
			if (items)
			{
				register char *	fn;

				// Append chosen dir to path
				fn = guifile->PathBuffer;
				len = strlen(fn);
				if (!len || fn[len - 1] != '/') fn[len++] = '/';
				strcpy(&fn[len], &items->String[0]);

				// Clear out the filename EDIT
list:			guifile->FileBuffer[0] = guifile->Filename.CursorPos = guifile->Filename.StartCursorPos = 0;
				if (!(guifile->FileFlags & GUIFILE_NO_NAME))
					GUICTLUPDATE(app, win, &guifile->Filename.Ctl, GUIUPDATE_VALUE, "handle_file_msg");

				// Redo the list
				show_back_btn(app, win);
				upd_file_list(app, win);
			}

			goto ignore;
		}

		if (GuiMsgIsMouseOn(cmd))
		{
			register GUICTL *		ctl;

			ctl = app->Shared.SelectedCtl;
			if (ctl == &guifile->NavigateBtns.Ctl) guifile_nav(app, win);
			if (ctl == &guifile->Filter.Ctl) upd_file_list(app, win);
			goto ignore;
		}

		switch (GuiMsgAction(cmd))
		{
			case GUIMSG_ACTION_BACK:
			{
				app->Shared.SelectedSubCtl = -1;	// Back btn
				if (do_nav_btn(app, win)) goto list;
				break;
			}
			case GUIMSG_ACTION_WINDOW_DRAW:
			{
draw:			winDraw(app, win);
				break;
			}

			case GUIMSG_ACTION_WINDOW_CLOSE:
			{
close:		close_win(app, win);
				return GUIERR_QUIT;
			}
		}
	}
ignore:
	return GUIERR_IGNORE;
}














//===========================================
// Scrollable List (GUICTL_LIST)
//===========================================

// A LIST displays text-based "items". It contains an additional struct (GUILIST)
// that tells how many items total (NumOfItems), and the width of the longest item
// (ColumnWidth). This helps in arranging the items on screen. A list's height
// must be evenly divisible by the height of the font in order for our algorithm
// to correctly convert a mouse location to an item number (where 0 is the first
// item, 1 is the second, etc). An item # of -1 (0xffff) means "no selection"

static uint16_t xyToListnum(GUIAPPHANDLE app, register GUICTL_LIST * ctl, register uint16_t xPos, register uint16_t yPos)
{
	register uint16_t    item;
	register uint16_t    itemsPerColumn;

	itemsPerColumn = ctl->Ctl.Height / ctl->List.LineHeight;

	// if y > LIST height rounded down, then no item selected
	if (yPos >= itemsPerColumn * ctl->List.LineHeight)
none: return (uint16_t)-1;

	// If column width isn't specified, assume 1 column
	if ((item = ctl->List.ColumnWidth))
	{
		item = xPos / (item + (app->GuiFont.CharWidth * 3));
	}

	item = (itemsPerColumn * item) + (yPos / ctl->List.LineHeight);

	if (item >= ctl->List.NumOfItemsInView) goto none;
	return item + ctl->List.TopItemNum;
}

/*********************** GuiListDrawItem() ********************
 * Displays the specified Item name in List ctl.
 *
 * RETURN: 0 if more items can be displayed. GUIERR_VAL_LIMIT if the
 * ctl is filled with text.
 *
 * NOTE: App should not change the font size while drawing the list.
 */

char GuiListDrawItem(GUIAPPHANDLE app, const char * name)
{
	register GUIAREA *      area;
	register GUICTL_LIST *  ctl;
	GUIWINHANDLE            win;
	register uint16_t       width;

	win = app->Shared.Window;
	ctl = (GUICTL_LIST *)app->Shared.SelectedCtl;
	area = app->Shared.Area;

	// If app didn't specify total count of items, it's going to feed us all items,
	// one at a time, so we eventually get the final count. Otherwise, tell app to
	// abort when we get to the last
	if (ctl->List.NumOfItems && area->ItemIndex >= ctl->List.NumOfItems) goto done;

	// If app didn't specify column width, then it is going to feed us all the
	// items, and wants us to set "area->Widest" to the widest item
	if (!(width = ctl->List.ColumnWidth) && *name)
	{
		width = GuiTextWidth(app, win, name);
		if (area->Widest < width) area->Widest = width;
	}

	// Are we drawing the list, or only setting NumOfItems and ColumnWidth?
	if (!(ctl->Ctl.Flags & GUICFLAG_LIST_INIT))
	{
		// Is this item currently on screen?
		if (area->ItemIndex >= ctl->List.TopItemNum)
		{
			// Yes. We must draw it. Have we gotten to the bottom of the List box?
			if (area->YPos + ctl->List.LineHeight > area->Box.Bottom)
			{
				// Yes. If app didn't specify column width, then assume 1 column. In that case,
				// we're done. Otherwise reset Y to the top of the list box, and increment X to
				// the next (righthand) column. Continue displaying items in the new column
				if (!ctl->List.ColumnWidth)
				{
					// Set LIST_INIT. So if the app continues making calls, it continues counting
					// items ("ItemIndex"), and calc widest string ("Widest)". If the app isn't
					// actually doing GUICFLAG_LIST_INIT, it should regard this non-zero return value
					// as its signal to return (to listCtlDraw). Otherwise, if the app doesn't yet
					// know how many more items it will be adding, then it should ignore this return
					// and continue calling GuiListDrawItem until its list is "complete" (in whatever
					// way it determines that)
done:				ctl->Ctl.Flags |= GUICFLAG_LIST_INIT;
					return GUIERR_VAL_LIMIT;
				}

				// Move X to next column
				// Add spacing between columns
				area->XPos += width + (app->GuiFont.CharWidth * 3);

				// Is there room for another column (even a partial one -- ie 3/4 of ColumnWidth avail)?
				if (area->Box.Right - area->XPos < ((width >> 1) + (width >> 2)))
				{
					// Flag further calls to not display items. Only count items, and calc widest string
					if (ctl->List.NumOfItems) goto done;
					ctl->Ctl.Flags |= GUICFLAG_LIST_INIT;
					goto cnt;
				}

				// If we're not checking for the longest string, then count the columns
//				if (ctl->List.ColumnWidth) area->NumOfCols++;

				// Reset Y to top
				area->YPos = area->Box.Top;
			}

			// Note: name="" inserts a blank item (space)
			if (*name && (win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS))
			{
				register uint16_t    current, prev;

				current = ctl->List.CurrItemNum;
				prev = ctl->List.TempItemNum;

				// If updating the selection only, then we have at most 2 items to redraw (current, new). Otherwise
				// redrawing all (SEL_CHANGE=0)
				if (area->ItemIndex == current || area->ItemIndex == prev || !(ctl->Ctl.Flags & GUICFLAG_SEL_CHANGE))
				{
					register unsigned char  color;

					// If app sets color to 0, then it has already set ths itme's desired color/highlighting. In
					// this case, we only display the item text
					if ((color = ctl->Ctl.Color))
					{
						// If currently selected item, highlight it
						if (area->ItemIndex == current)
						{
							// If the list has the focus, then the selected item's background is bright red. Otherwise,
							// a faint red
							if ((GUICTL *)ctl == win->CurrentCtl)
							{
								setColor(win, GUICOLOR_RED);
								goto blank;
							}
							cairo_set_source_rgb(win->CairoGraphics, 1.f, .8f, .8f);
							goto blank2;
						}

						// Unhighlighting prev selection?
						else if (area->ItemIndex == prev && (ctl->Ctl.Flags & GUICFLAG_SEL_CHANGE))
						{
							cairo_set_source_rgb(win->CairoGraphics, 1.f, 1.f, 1.f);
blank2:					win->Color &= 0xF0;
blank:					cairo_rectangle(win->CairoGraphics, area->XPos - 1, area->YPos - 1, width + 2, ctl->List.LineHeight + 2);
							cairo_fill(win->CairoGraphics);
						}

						setColor(win, color >> 4);
					}

					GuiTextDraw(app, area->XPos, area->YPos, name);
				}
			}

			// Count items actually displayed
			ctl->List.NumOfItemsInView++;

			// Move to next line for the next call
			area->YPos += ctl->List.LineHeight;
		}
	}

cnt:
	area->ItemIndex++;

	// Tell app to continue displaying the list
	return 0;
}

static void init_list_call(GUIAPPHANDLE app, register GUIAREA * area)
{
	// Set start position
	area->XPos = area->Box.Left;
	area->YPos = area->Box.Top;

	// ListDrawItem uses these, so init them
	area->Widest = area->ItemIndex = 0;
}

static void list_get_cnt(GUIAPPHANDLE app, register GUIAREA * area)
{
	register GUICTL_LIST *		ctl;

	ctl = (GUICTL_LIST *)app->Shared.SelectedCtl;

	// Do we first need to go through the list to determine the total #
	// of items and width of a column? App set GUICFLAG_LIST_INIT if so
	if ((ctl->Ctl.Flags & (GUICFLAG_LIST_INIT|GUICTL_ENUM_MASK)) == (GUICFLAG_LIST_INIT|GUI_LIST_TYPE))
	{
		GUIWINHANDLE				win;
		GUIPOINT						pt;

		win = app->Shared.Window;
		app->Shared.Area = area;

		init_list_call(app, area);

		// Clear the list, and reset selection to none
		GuiListInit(app, 0);

		// Temp save
		pt.X = ctl->Ctl.Width;
		pt.Y = ctl->Ctl.Height;

		// Tell it to pretend it's drawing so GuiListDrawItem can count items
		app->Shared.Command = GUICMD_DRAW;
		(ctl->Ctl.CmdFunc)(win->AppData, app);

		// Restore in case app altered these
		ctl->Ctl.Width = pt.X;
		ctl->Ctl.Height = pt.Y;

		ctl->Ctl.Flags &= ~GUICFLAG_LIST_INIT;

		if (!ctl->List.ColumnWidth) ctl->List.ColumnWidth = area->Widest;
		if (!ctl->List.NumOfItems) ctl->List.NumOfItems = area->ItemIndex;

		#ifdef DEBUG_CTL_RESIZE
		printf("list_get_cnt()\r\n\tIntialize list to %u items with width of %u\r\n", area->ItemIndex, area->Widest);
		#endif
	}
}


/********************* listCtlDraw() *********************
 * Called by draw_ctls() to draw a GUICTL_LIST.
 */

static void listCtlDraw(GUIAPPHANDLE app)
{
	GUIWINHANDLE					win;
	register GUICTL_LIST *		ctl;
	register GUIAREA *			area;

	win = app->Shared.Window;
	ctl = (GUICTL_LIST *)app->Shared.SelectedCtl;
	area = app->Shared.Area;

	// ListDrawItem uses these, so init them
	init_list_call(app, area);
	ctl->List.NumOfItemsInView = 0;

	// Are we asking for the app to draw the list, or just a RESIZE?
	if (app->Shared.Command & GUICMD_DRAW)
	{
		register uint32_t				flags, upd;

		// Drawing the list

		// If the previously selected item is not -1, then ListDrawItem()
		// must unhighlight this item (in addition to highlighting current selection).
		// The exception is if the prev is same as current
		if (ctl->List.TempItemNum == ctl->List.CurrItemNum) ctl->List.TempItemNum = (uint16_t)-1;

		// Save arrows state so we can compare after calling app's CmdFunc
		flags = ctl->Ctl.Flags & (GUICFLAG_UP_ARROW|GUICFLAG_DOWN_ARROW);

		// Let app draw the list using multiple calls to GuiListDrawItem()
		upd = ctl->Ctl.CmdFunc(win->AppData, app);

		// If app didn't set the total count of items (NumOfItems=0), then he was
		// supposed to pass every possible item to GuiListDrawItem(), in which case
		// we now have the total count
		if (!ctl->List.NumOfItems) ctl->List.NumOfItems = area->ItemIndex;

		// Lock in any change to selection, by setting prev selection to "none"
		ctl->List.TempItemNum = (uint16_t)-1;

		// Does app want us to test for the arrows needing redraw?
		if (!upd)
		{
			// If UP/DOWN arrow state is different, then mark arrows for redraw
			// If we're at the start/end of the list, enable/disable up/down arrows
			upd = (ctl->List.TopItemNum ? GUICFLAG_UP_ARROW : 0);
			if (ctl->List.TopItemNum + ctl->List.NumOfItemsInView < ctl->List.NumOfItems) upd |= GUICFLAG_DOWN_ARROW;
			if (upd != flags)
			{
				ctl->Ctl.Flags = (ctl->Ctl.Flags & ~(GUICFLAG_DOWN_ARROW|GUICFLAG_UP_ARROW)) | upd | GUICFLAG_ARROW_UPDATE | GUICFLAG_SEL_CHANGE;

				// Since this call happens during a DRAW, we don't need to schedule anything
	//			SUBMIT_UPDATE(app, app->Shared.Window, GUIWFLAG_DRAW_CTLS, "listCtlDraw");
			}
		}
	}

	else // if (app->Shared.Command & GUICMD_RESIZE)
	{
		// A RESIZE. Let app return updated GUICTL->Width and GUICTL->Height
		ctl->Ctl.CmdFunc(win->AppData, app);
	}

 	ctl->Ctl.Flags &= ~GUICFLAG_LIST_INIT;
}

/***************** getMaxItems ************
 * Calculates the max # of GUICTL_LIST items
 * that can fit in the given rectangle, given
 * the longest item in the list.
 *
 * Also sets GUIAPP->Postpone.TempColumns to
 * how many items fit in one row of the rect (ie
 * along the X axis).
 */

static uint16_t getMaxItems(GUIAPPHANDLE app, register GUILIST * list, register GUIPOINT * avail)
{
	register uint16_t    itemWidth, cnt, i;

	cnt = avail->Y;

	// Always indicate at least 1 column
	i = 1;

	// Round the available width down to evenly divisible by widest item,
	// to get the max # of items per row
	if ((itemWidth = list->ColumnWidth) && itemWidth >= avail->X)
	{
		i = app->GuiFont.CharWidth * 3;
		itemWidth += i;
		i += avail->X;
		i /= itemWidth;

		// Allow a partially-displayed column, if 3/4 of it is viewable
		if (!i || (avail->X % itemWidth) >= ((list->ColumnWidth >> 1) + (list->ColumnWidth >> 2))) i++;

//	printf("GETMAXITEMS: Items per width = %u, Items per column = %u. TotalItems = %u\r\n", i, cnt, cnt * i);

		// multiply by # of items per row to get the total # of items that can be displayed in the specified area
		cnt *= i;
	}

	app->Postpone.TempColumns = i;

	return cnt;
}

/****************** listUserAction() *******************
 * Handles user actions for LIST ctl.
 *
 * GUIAPP->Command must be set to one of the GUIMSG_ACTION_xxx
 * values.
 *
 * GUIAPP->Window =        The GUIWIN containing the LIST.
 *
 * GUIAPP->SelectedCtl =   The LIST ctl
 *
 * RETURN: 0 if an event needs to be reported to the app,
 * GUIERR_VAL_LIMIT if ignored, GUIERR_BADCMD if not an
 * event that a LIST implements.
 *
 * Sets GUICTL_LIST's VALUE_CHANGE/SEL_CHANGE if appropriate,
 * and marks the window as needing the list redrawn.
 */

static unsigned char listUserAction(GUIAPPHANDLE app)
{
	register uint32_t       flags, type;
	register GUICTL_LIST *  ctl;

	ctl = (GUICTL_LIST *)app->Shared.SelectedCtl;
	if (ctl->List.NumOfItemsInView)
	{
		register uint16_t       itemNum;

		// Assume no change to another item, and therefore minimal redraw
		flags = GUICFLAG_SEL_CHANGE;
		type = app->Shared.Command & GUIMSG_ACTION_MASK;

		// Set TempItemNum to the current (soon to be former) item #.
		// Then set CurrItemNum to the new #. Thus, the two #'s are different, and
		// listCtlDraw() will unhighlight the previous item (after which it sets
		// Temp = -1 to bring the update to completion). But if Temp is currently
		// not -1, then we have a pending redraw. In this case, don't
		// update Temp, because that old item has not yet been unhighlighted
		itemNum = ctl->List.CurrItemNum;
		if (ctl->List.TempItemNum == (uint16_t)-1) ctl->List.TempItemNum = itemNum;

		// Did user click the mouse on the list?
		if (type == GUIMSG_ACTION_CLICK)
		{
			// Get item # set by GuiCtlSelectXY()
			itemNum = app->Shared.ListValue;

			// Double click: Report as MOUSE ON with VALUE_CHANGE Type, and Action of GUIMSG_ACTION_LIST_DONE
			if (app->DClickFlag)
			{
				type = GUIMSG_TYPE_MOUSE_DBLCLICK;
				goto final;
			}

// !!! check itemnum is onscreen. Maybe don't need this, because a mouse click inherently must
// be onscreen. But if this code path is taken by other than a mouse click, we should implement this


			// Single click: Report as MOUSE ON Type, perhaps with VALUE_CHANGE and Action of GUIMSG_ACTION_CLICK
			type = GUIMSG_TYPE_MOUSE_ON | GUIMSG_ACTION_CLICK;
			goto newi2;
		}

		switch (type)
		{
			// Page down advances to the next screen of items
			case GUIMSG_ACTION_PAGE_DOWN:
			{
				register uint16_t       total;

				// If the last item is already onscreen, then we can't page down any more
				total = getMaxItems(app, &ctl->List, (GUIPOINT *)&ctl->Ctl.Width);
				if (ctl->List.TopItemNum + ctl->List.NumOfItemsInView >= ctl->List.NumOfItems) break;

				// Move topline down past the visible items. But we want to keep the screen full of items
				// (there may be less items than can fill even 1 screen). So if there are less remaining
				// items than a full screen, adjust topline. Note: We aren't changing the selection
				ctl->List.TopItemNum += ctl->List.NumOfItemsInView;
				if (ctl->List.NumOfItems - ctl->List.TopItemNum < total)
					ctl->List.TopItemNum = ((total >= ctl->List.NumOfItems) ? 0 : ctl->List.NumOfItems - total);

				goto all;
			}

			case GUIMSG_ACTION_PAGE_UP:
			{
				if (!ctl->List.TopItemNum) break;

				if (ctl->List.TopItemNum < ctl->List.NumOfItemsInView)
					ctl->List.TopItemNum = 0;
				else
					ctl->List.TopItemNum -= ctl->List.NumOfItemsInView;
all:        flags = GUICFLAG_VALUE_CHANGE;

				goto newi;
			}

			// ----------------- UP arrow key decs the selection
			case GUIMSG_ACTION_UP:
			{
				// If no selection, select first item onscreen
				if (itemNum == (uint16_t)-1)
				{
					itemNum = ctl->List.TopItemNum;
					goto newi;
				}
				if (itemNum) itemNum--;
				else if (!ctl->List.TopItemNum) break;

				// If selection is after last displayed line, and the user wants to scroll up,
				// set selection to top line
				if (itemNum >= ctl->List.TopItemNum + ctl->List.NumOfItemsInView) goto setfirst;

				// If selection is before top line, and the user wants to scroll up,
				// set selection to top line
				if (itemNum < ctl->List.TopItemNum)
				{
					// If selection is at the top line, scroll/redraw entire list
					if (itemNum == ctl->List.TopItemNum - 1)
					{
						ctl->List.TopItemNum--;
						flags = GUICFLAG_VALUE_CHANGE;
					}
					else
setfirst:			itemNum = ctl->List.TopItemNum;
				}

				goto newi;
			}

			// ----------------- DOWN arrow key incs the selection
			case GUIMSG_ACTION_DOWN:
			{
				uint16_t    bottom;

				bottom = ctl->List.TopItemNum + ctl->List.NumOfItemsInView - 1;
				if (itemNum == (uint16_t)-1)
setlast:			itemNum = bottom;
				else
				{
					if (++itemNum >= ctl->List.NumOfItems) break;
					if (itemNum <= ctl->List.TopItemNum) goto setlast;
					if (itemNum >= bottom + 1)
					{
						if (itemNum == bottom + 1)
						{
							ctl->List.TopItemNum++;
							flags = GUICFLAG_VALUE_CHANGE;
						}
						else
							itemNum = bottom;
					}
				}

newi:       type |= GUIMSG_TYPE_KEY_ON;

				// Add VALUE_CHANGE flag to GUIAPP->Command if selection changed above
newi2:      if (ctl->List.TempItemNum != itemNum) type |= GUIMSG_TYPE_VALUE_CHANGE;

				// Set the new item #
				app->Shared.ListValue = ctl->List.CurrItemNum = itemNum;

				// Set SEL_CHANGE or VALUE CHANGE ctl flag to schedule redraw upon the next GuiAppGetMsg
				ctl->Ctl.Flags |= flags;

				// Mark list for redraw
				SUBMIT_UPDATE(app, app->Shared.Window, GUIWFLAG_DRAW_CTLS, "listUserAction");

				// Inform app about an operation upon this GUICTL_LIST
cancel:		app->Shared.Command = type;

				return 0;
			}

			case GUIMSG_ACTION_ESC:
			{
				if (ctl->Ctl.Flags & GUICFLAG_OK_BTN_CLICK)
				{
					// Report as MOUSE ON evt with CLICK Action on the Cancel (lower preset) btn
					app->Shared.SelectedSubCtl = (unsigned char)GUIBTN_CANCEL;
					app->Shared.SelectedCtl = (GUICTL *)&app->Shared.Window->LowerBtnsCtl;
					type = GUIMSG_TYPE_MOUSE_ON | GUIMSG_TYPE_PRESET | GUIMSG_ACTION_CLICK;
					goto cancel;
				}

				goto badcmd;
			}

			case GUIMSG_ACTION_RETURN:
			case GUIMSG_ACTION_SPACE:
			{
				type = 0;

				// If user hasn't made a choice, do nothing
//          if (itemNum != -1)
				{
					// Does app want selection reported as a MOUSE_ON/LIST_DONE or a click on
					// a virtual OK btn (MOUSE ON/CLICK)?
final:         if (ctl->Ctl.Flags & GUICFLAG_OK_BTN_CLICK)
					{
						// Report as MOUSE ON evt with CLICK Action on the Ok (lower preset) btn
						app->Shared.SelectedSubCtl = (unsigned char)GUIBTN_OK;
						app->Shared.SelectedCtl = (GUICTL *)&app->Shared.Window->LowerBtnsCtl;
						type |= GUIMSG_TYPE_MOUSE_ON | GUIMSG_TYPE_PRESET | GUIMSG_ACTION_CLICK;
					}
					else
					{
						// Report as MOUSE ON evt with a LIST_DONE action
						type |= GUIMSG_TYPE_MOUSE_ON | GUIMSG_ACTION_LIST_DONE;
//						ctl->List.CurrItemNum = (uint16_t)-1; // Force VALUE_CHANGE
					}
//					flags = GUICFLAG_SEL_CHANGE;
					goto newi2;
				}

//				goto badcmd;
			}

			default:
badcmd:		return GUIERR_BADCMD;
		}
	}

	return GUIERR_VAL_LIMIT;
}

/***************** GuiListInit() *********************
 * Passed each nul-terminated item, before the list is
 * displayed for the first time. Sets "ColumnWidth" to
 * the widest item's pixel width, and "NumOfItems"
 * to the count of items. If name = 0, clears those 2
 * variables.
 */

void GuiListInit(GUIAPPHANDLE app, const char * name)
{
	register GUICTL_LIST *  ctl;

	ctl = (GUICTL_LIST *)(app->Shared.SelectedCtl);
	if (name)
	{
		if (name[0])
		{
			register uint16_t    width;

			// The first time, set text size
			if (!ctl->List.ColumnWidth) ctl->List.LineHeight = set_ctl_font(app, ctl->Ctl.Flags);

			width = GuiTextWidth(app, app->Shared.Window, name);
			if (ctl->List.ColumnWidth < width) ctl->List.ColumnWidth = width;
		}
		ctl->List.NumOfItems++;
	}
	else
	{
		memset(&ctl->List, 0, sizeof(GUILIST));

		initCtlVals(app, (GUICTL *)ctl);
	}
}


/************* set_ctl_font() **************
 * Sets the current font based upon a ctl's
 * GUIFLAG_SMALLTEXT flag.
 *
 * NOTE: Font must already be set via GuiAppSetValue()'s
 * GUI_APP_SET_FONT, or GuiWinSetValue()'s GUI_WIN_OPEN.
 */

static uint16_t set_ctl_font(register GUIAPPHANDLE app, register uint32_t flags)
{
	if (app->GuiFont.CharWidth)
	{
		if (flags & GUICFLAG_SMALLTEXT)
		{
			GuiTextSetSmall(app, app->Shared.Window);
			return app->GuiFont.SmallHeight;
		}

		GuiTextSetLarge(app, app->Shared.Window);
		return app->GuiFont.Height;
	}

	return 1;
}








//=====================================================
// NumPad (Numeric Input) Preset Dialog
// ====================================================

/********************** asciiToNum() **********************
 * Converts the ascii str of digits (expressed in base 10)
 * to a long.
 */
/*
static int32_t asciiToNum(register const char * buf)
{
	register uint32_t       result, extra;
	register unsigned char  chr, firstchr;

	// A negative value?
	if ((firstchr = *buf) == '-') ++buf;

	// Convert next digit
	result = 0;
	while (*buf)
	{
		chr = *buf++ - '0';
		if (chr > 9) break;
		extra = result << 3;
		result += (result + extra + (uint32_t)chr);
	}

	// Return value
	if (firstchr != '-') return (int32_t)result;

	return -result;
}
*/

static uint16_t cancel_btn_size(register GUIAPPHANDLE app)
{
	return GuiTextWidth(app, app->Shared.Window, &CancelStr[0]);
}

static uint16_t get_numpad_btnsize(register GUIAPPHANDLE app, register GUIPOINT * pt)
{
	register uint16_t    cancelWidth, padding;

	if ((padding = set_ctl_font(app, app->Shared.SelectedCtl->Flags) / 6) < 2) padding = 2;
	cancelWidth = cancel_btn_size(app);
	pt->X = cancelWidth + (padding * 8);
	pt->Y = cancelWidth - padding;
	return padding;
}

// GUIAPP->SelectedCtl = Ptr to GUICTL_GROUPBOX for the numpad
// GUIAPP->Window = Ptr to GUIWIN
//
// NOTE: Font should already be set, and window created.
static uint16_t get_numpad_grpsize(register GUIAPPHANDLE app)
{
	register GUICTL_NUMPAD * ctl;
	GUIPOINT						pt;
	register uint16_t 	   padding, width;

	ctl = (GUICTL_NUMPAD *)app->Shared.SelectedCtl;
	padding = get_numpad_btnsize(app, &pt);
	width = (3 * (pt.X + padding)) - padding;
	ctl->Ctl.Height = (5 * (pt.Y + padding)) -  padding;

	if ((ctl->Ctl.Flags & (GUICFLAG_INVISIBLE|GUICFLAG_LABELBOX)) == GUICFLAG_LABELBOX)
	{
		GUIWINHANDLE				win;

		ctl->Ctl.Height += getMetric(app, GUIMETRIC_GRPTEXT|GUIMETRIC_YBORDER);
		win = app->Shared.Window;
		GuiTextSetSmall(app, win);
		padding = GuiTextWidth(app, win, ctl->Ctl.Label) + app->GuiFont.CharWidth;
		if (padding > width) width = padding;
//		GuiTextSetLarge(app, win);
	}

	return width;
}

// Draws a NUMPAD ctl.
// GUIAPP->SelectedCtl = Ptr to GUICTL_GROUPBOX for the numpad
// GUIAPP->Window = Ptr to GUIWIN
// box = Ptr to X/Y upper left corner of NUMPAD
static void draw_numpad(GUIAPPHANDLE app, GUIBOX * box)
{
	register GUICTL_NUMPAD * numpadCtl;
	GUIWINHANDLE				win;
	register uint16_t			x, padding;
	uint16_t						numpadBtnWidth, numpadBtnHeight;
	register unsigned char	i, loop;
	unsigned char				color;
	GUICHECKBOX					check;

	win = app->Shared.Window;
	numpadCtl = (GUICTL_NUMPAD *)app->Shared.SelectedCtl;

	padding = get_numpad_btnsize(app, (GUIPOINT *)(&check.Width));
	numpadBtnWidth = check.Width;
	numpadBtnHeight = check.Height;

	x = box->X;
	check.Y = box->Y + numpadCtl->Ctl.Height;

	check.HollowShadow = check.HollowBox = check.XColor = GUICOLOR_BACKGROUND;
	check.ShadowColor = GUICOLOR_BLACK;

	loop = 1;
	check.X = x + numpadBtnWidth + padding;
	i = 0;
	goto fixy;
	do
	{
		const char *   label;
		char           buffer[32];

		if (--loop == 0)
		{
			loop = 3;
			check.X = x;
fixy:		check.Y -= (numpadBtnHeight + padding);
		}

		// Highlight label if the current ctl
		if (&numpadCtl->Ctl == win->CurrentCtl && i == win->CurrentSubCtl)
		{
			color = GUICOLOR_RED;
			if (&numpadCtl->Ctl == app->Grab.Ctl && i == app->Grab.SubCtl)
			{
				check.BoxColor = GUICOLOR_GREEN;
				goto fill;
			}
			goto fill2;
		}

		// Draw the entire ctl, or just update the result btn (GUICFLAG_SEL_CHANGE=1)?
		if (!(numpadCtl->Ctl.Flags & GUICFLAG_SEL_CHANGE))
		{
			color = GUICOLOR_BLUE;
fill2:	check.BoxColor = i == 10 ? GUICOLOR_LIGHTGOLD : GUICOLOR_GRAY;
fill:		GuiCtlDrawCheck(app, &check);

			setColor(win, color);

			label = buffer;
			switch (i)
			{
				case 12:
					label = CancelStr;
					break;
				case 11:
					label = "Clear";
					break;
				case 10:
					sprintf(buffer, "%i", numpadCtl->Numpad->Value);
					break;
				default:
					buffer[0] = BtnNums[i] + '0';
					buffer[1] = 0;
			}

			cairo_move_to(win->CairoGraphics, check.X + ((numpadBtnWidth - GuiTextWidth(app, win, label)) / 2),
							check.Y + (numpadBtnWidth / 2) - padding);
			cairo_show_text(win->CairoGraphics, label);
		}

		check.X += numpadBtnWidth + padding;
	} while (++i < ((numpadCtl->Ctl.Flags & GUICFLAG_NUMPAD_CANCEL) ? 13 : 12));
}

/******************* numpadOperation() ********************
 * GUIAPP->SelectedCtl
 * GUIAPP->Key.Key
 *
 * Handles key or mouse input for a numeric pad ctl.
 *
 * RETURNS:  0 if this evt should be reported to the app,
 * GUIERR_IGNORE if not reported, or other non-zero value if
 * an error.
 */

static int32_t numpadOperation(GUIAPPHANDLE app)
{
	register GUICTL_NUMPAD * numpadCtl;
	register GUINUMPAD *    numpadResult;
	register uint32_t       digit;

	numpadCtl = (GUICTL_NUMPAD *)app->Shared.SelectedCtl;

	if ((numpadResult = numpadCtl->Numpad))
	{
		// If a mouse btn brought us here, use the subctl # GuiCtlSelectXY() saved
		if (app->Shared.Command & (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_MOUSE_OFF))
			digit = BtnNums[app->Shared.SelectedSubCtl];

		// If a key press, translate the virtual keycode
		else
		{
			digit = app->Shared.Key.Key;
			if (digit >= '0' && digit <= '9') digit -= '0';

			else switch (digit)
			{
				case GUIMSG_ACTION_RETURN:
				case GUIMSG_ACTION_SPACE:
					digit = 10;
					break;
				case GUIMSG_ACTION_BACK:
					digit = 11;
					break;
				case GUIMSG_ACTION_ESC:
					digit = 12;
					break;
				default:
					goto ignore;
			}
			set_mouse_type(app, &numpadCtl->Ctl);
		}

		numpadCtl->Ctl.NumpadBtn = digit;
		if (digit <= 9)
		{
			// If entering the first digit, clear any default value
			if (!(numpadCtl->Ctl.Flags & GUICFLAG_NUMPAD_ENTRY)) numpadResult->Value = 0;

			digit += (numpadResult->Value * 10);
			if (digit > numpadResult->Range.High)
			{
				digit = numpadResult->Range.High;
clear:		numpadCtl->Ctl.Flags &= ~GUICFLAG_NUMPAD_ENTRY;
			}
			else
				numpadCtl->Ctl.Flags |= GUICFLAG_NUMPAD_ENTRY;
			numpadResult->Value = digit;

			// Update the btn that shows the entered value
			GUICTLUPDATE(app, app->Shared.Window, &numpadCtl->Ctl, GUICFLAG_VALUE_CHANGE, "numpadOperation");

			// Don't report number keys to app. Only Return/Esc (Cancel)
		}

		else switch (digit)
		{
			case 11:
			{
				digit = 0;
				goto clear;
			}

			case 10:
			{
				if (numpadResult->Value < numpadResult->Range.Low) numpadResult->Value = numpadResult->Range.Low;
				app->Shared.NumpadValue = numpadResult->Value;
				if (numpadCtl->Ctl.Flags & GUICFLAG_NUMPAD_ENTRY) app->Shared.Command |= GUIMSG_TYPE_VALUE_CHANGE;
retcode:		app->Shared.SelectedSubCtl = digit == 10 ? GUINUM_RESULT : GUINUM_CANCEL;
				numpadCtl->Ctl.Flags &= ~GUICFLAG_NUMPAD_ENTRY;
				return 0;
			}

			case 12:
			{
				if (numpadCtl->Ctl.Flags & GUICFLAG_NUMPAD_CANCEL) goto retcode;
			}
		}
	}
ignore:
	app->Shared.SelectedSubCtl = 0;
	return GUIERR_IGNORE;
}

static int32_t handle_numpad_msg(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register uint32_t			cmd;
	register int32_t			result;

	result = GUIERR_IGNORE;
	win = app->Shared.Window;
	cmd = app->Shared.Command;

	if (GuiMsgAction(cmd) == GUIMSG_ACTION_CLICK)
	{
		result = (app->Shared.SelectedSubCtl != GUINUM_RESULT ? GUIERR_CANCEL : GUIERR_DONE);
		goto done;
	}
	if (cmd == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_DRAW))
		winDraw(app, win);
	else if (cmd == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_CLOSE))
	{
		result = GUIERR_QUIT;
done:	close_win(app, win);
	}

	return result;
}

/****************** GuiNumpadShow() *************
 * Displays a number pad ctl for the user to enter
 * a value.
 *
 * win = GUIWIN displaying the numpad. If 0, then a new
 *			window is opened (and automatically closed upon
 *			completion).
 *
 * GUIAPP->WinInfo.Heading = Nul-terminated heading string, or 0
 * 						if none.
 *
 * GUIAPP->SelectedSubCtl = GUINUM_RESULT to select the VALUE button as
 * default. 0 to 9 to select one of the number buttons and enter
 * it as the first digit. GUINUM_CANCEL to select Cancel btn.
 *
 * GUIAPP_>WinInfo.TitleBar must be set if opening a new window.
 *
 * RETURNS: 0 if success, or GUIERR_xxx value.
 */

int32_t GuiNumpadShow(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	register struct NUMPADDLG *	numpadDlg;
	register GUICTL_NUMPAD *		numpadCtl;
	GUICTL_NUMPAD						tempCtl;

	// Can't show the numpad if a MsgBox/File Dlg/Help window, or another numpad being shown in this win
	if (app->BlockingWin || (win && ((win->InternalFlags & (GUIWFLAG_FILE_DLG|GUIWFLAG_NUMPAD_DLG|GUIWFLAG_HELP_DLG)) ||

	// Also can't show numpad if this window is currently being drawn
		(win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS))))
	{
#ifdef DEBUG_PRESETDLG
		if (win && win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
			printf("ERROR: Called GuiNumpadShow while the window is being drawn!\r\n");
		else
			printf("ERROR: GuiNumpadShow called recursively!\r\n");
#endif
		return GUIERR_ERROR;
	}

	app->Shared.SelectedCtl = &tempCtl.Ctl;
	memset(&tempCtl, 0, sizeof(GUICTL_NUMPAD));
	tempCtl.Ctl.Flags = GUI_NUMPAD_TYPE|GUICFLAG_NUMPAD_CANCEL|GUICFLAG_CENTER_OFF|GUICFLAG_CENTER_ON;
	app->Shared.WinInfo.Area.Width = tempCtl.Ctl.Width = get_numpad_grpsize(app);
	app->Shared.WinInfo.Area.Height = tempCtl.Ctl.Height;
	app->Shared.WinInfo.Area.X = app->Shared.WinInfo.Area.Y = 0;

	win = createDialog(app, win, GUIWFLAG_NUMPAD_DLG);

	// Set or clear the Banner string
	win->Banner.Color = GUICOLOR_BLUE;
	win->Banner.Options = 0;

	numpadDlg = &win->NumpadDlg;
	numpadCtl = &numpadDlg->NumpadCtl;
	memcpy(numpadCtl, &tempCtl, sizeof(GUICTL_NUMPAD));
	numpadCtl->Numpad = &numpadDlg->NumpadResult;
	app->Shared.SelectedCtl = app->Shared.WinInfo.ControlsList = &numpadCtl->Ctl;
	if (app->Shared.SelectedSubCtl <= 9)
	{
		numpadDlg->NumpadResult.Value = app->Shared.SelectedSubCtl;
		numpadCtl->Ctl.Flags |= GUICFLAG_NUMPAD_ENTRY;
		app->Shared.SelectedSubCtl = GUINUM_RESULT;
	}

	win->Options = GUIWIN_OPT_ESC_KEY_CANCEL|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_NUMPAD_KEYS;

	app->Shared.WinInfo.Presets.LowerMask = 0;

	GuiWinSetValue(app, GUI_WIN_SHOW|GUI_WIN_SET_BANNER_TEXT|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_FOCUS|GUI_WIN_SET_PRESET_LOWER);

	// Let app have access to the GUINUMPAD
	app->Shared.NumpadResult = &numpadDlg->NumpadResult;

	app->InternalAppFlags &= ~GUIAPP_BYPASS_RESTRICT;

	return 0;
}















#if 0

static const char NumStrs[] =	{'1',0,'2',0,'3',0,'4',0,'5',0,'6',0,'7',0,'8',0,'9',0,'0',0,'-',0,'=',0};
static const char NumStrsCaps[] =	{'!',0,'@',0,'#',0,'$',0,'%',0,'^',0,'&',0,'*',0,'(',0,')',0,'_','+',0};
static const char Row1Strs[] =	{'Q',0,'W',0,'E',0,'R',0,'T',0,'Y',0,'U',0,'I',0,'O',0,'P',0,'[',0,']',0,'\\',0};
static const char Row2Strs[] =	{'A',0,'S',0,'D',0,'F',0,'G',0,'H',0,'J',0,'K',0,'L',0,';',0,'\'',0};
static const char Row3Strs[] =	{'Z',0,'X',0,'C',0,'V',0,'B',0,'N',0,'M',0,',',0,'.',0,'/',0};

int32_t GuiKeypadShow(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	register struct KEYPADDLG *	keypadDlg;

	if (app->BlockingWin || (win && ((win->InternalFlags & (GUIWFLAG_FILE_DLG|GUIWFLAG_NUMPAD_DLG|GUIWFLAG_KEYPAD_DLG|GUIWFLAG_HELP_DLG)) ||
		(win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS))))
	{
#ifdef DEBUG_PRESETDLG
		if (win && win->InternalFlags & GUIWFLAG_DRAW_IN_PROGRESS)
			printf("ERROR: Called GuiKeypadShow while the window is being drawn!\r\n");
		else
			printf("ERROR: GuiKeypadShow called recursively!\r\n");
#endif
		return GUIERR_ERROR;
	}

	{
	register char *	buffer;

	buffer =	app->Shared.Buffer;

	win = createDialog(app, win, GUIWFLAG_KEYPAD_DLG);

	keypadDlg = &win->KeypadDlg;
	memset(keypadDlg, 0, sizeof(struct KEYPADDLG));
	keypadDlg->ResultStr = buffer;
	}

	{
	register unsigned char cnt;

	for (i=0; i<4; i++)
	{
		tempCtl.Ctl.Flags = GUI_NUMPAD_TYPE|GUICFLAG_NUMPAD_CANCEL;
	app->Shared.WinInfo.Area.Width = tempCtl.Ctl.Width = get_numpad_grpsize(app);
	app->Shared.WinInfo.Area.Height = tempCtl.Ctl.Height;
	app->Shared.WinInfo.Area.X = app->Shared.WinInfo.Area.Y = 0;


	return 0;
}
#endif











// =================================
// Input Handling
// =================================

/******************** GuiAppGetMsg() *********************
 * Gets the next XWindows message, saving the msg data in
 * the app's GUIMSG for processing by the app, and returns
 * a GUIERR_ error number (0 for success).
 *
 * Actually this does an XWindows input loop, handling all
 * the user interaction until such time that some input event
 * requires the app's processing. At that time, GuiAppGetMsg
 * fills in the GUIMSG, and returns to the app.
 */

#if defined(DEBUG_XLOOP)
static uint32_t			debugcount = 0;
#endif

int32_t GuiAppGetMsg(GUIAPPHANDLE app)
{
	register GUIWINHANDLE   win;
	uint32_t                timeref;
	int32_t                 result;

	#if defined(DEBUG_ALL)
	printf("GuiAppGetMsg()\r\n");
	#endif

	// The app's gui thread is now entering GuiAppGetMsg()'s event loop. So right now, this
	// library is in control of what functions we call, as opposed to the app. The "IN_EVENT_LOOP"
	// flag lets me know when we're in control. Also it allows us to prevent the app from
	// doing recursive GuiAppGetMsg calls where such a thing could result in a horrible mess, such as
	// calling GuiAppGetMsg() from an app function that GuiAppGetMsg itself calls. We'll clear the
	// IN_EVENT_LOOP flag later (below) when GuiAppGetMsg finally returns to the app
	if (app->InternalAppFlags & GUIAPP_IN_EVENT_LOOP)
	{
		#ifdef DEBUG_XLOOP
		printf("WARNING! The app has called GuiAppGetMsg while inside a call to GuiAppGetMsg!\r\n");
		if (app->AppOptions & (GUIAPP_OPT_PLUGIN|GUIAPP_OPT_POLL))
			printf("Even worse, the app is %s\r\n", (app->InternalAppFlags & GUIAPP_OPT_PLUGIN) ? "a plugin" : "using GUIAPP_OPT_POLL");
		#endif
badwin:
		return GUIERR_ERROR;
	}

	// Main window must actually be open to do X calls
	if (!(app->MainWin.BaseWindow)) goto badwin;

	// OK, we're settled in here. Flag that the lib is now in charge
	app->InternalAppFlags |= GUIAPP_IN_EVENT_LOOP;

	// Finish handling any pending DRAW or RESIZE operations
	if (app->AppOptions & GUIAPP_OPT_PENDING_DRAW)
redraw:
		finish_pending_draw(app);

	// Special handling for GUICTL_EDIT's REPORT_CHANGE option
	if (app->InternalAppFlags & GUIAPP_POSTPONED_EDIT)
	{
		register struct POSTPONE * ptr;

		// Mark it handled
		app->InternalAppFlags &= ~GUIAPP_POSTPONED_EDIT;

		#if defined(DEBUG_XLOOP) || defined(DEBUG_CTL)
		printf("Reporting event postponed by EDIT control's REPORT_CHANGE option.\r\n");
		#endif
		ptr = &app->Postpone;

		if ((win = check_valid_win(app, ptr->Window)))
		{
			app->Shared.SelectedCtl = ptr->Ctl;
			app->Shared.SelectedSubCtl = ptr->SubCtl;
			app->Shared.Command = ptr->Action;
			app->Shared.Qualifiers = ptr->Qualifiers;
			if (ptr->Action & GUIMSG_TYPE_MOUSE_ON)
			{
				app->Shared.Mouse.AbsX = ptr->Mouse.AbsX;
				app->Shared.Mouse.AbsY = ptr->Mouse.AbsY;
				app->Shared.Mouse.X = ptr->Mouse.X;
				app->Shared.Mouse.Y = ptr->Mouse.Y;
			}
			if (ptr->Action & GUIMSG_TYPE_KEY_ON)
			{
				app->Shared.Key.Key = ptr->Key.Key;
				app->Shared.Key.RawKey = ptr->Key.RawKey;
				app->Shared.Key.Keycap = ptr->Key.Keycap;
			}

			// Immediately return it to the app
			goto success;
		}
	}

	if ((win = app->Grab.Win) && !check_valid_win(app, win)) app->Grab.Win = 0;

	// ================== XWindows loop ==============
	// Get a reference start time for any timeout
	timeref = app->TimeoutAmt;

	for (;;)
	{
		// Do a loop, emptying the XWindows queue and handling each event. So is there
		// an XWindows event for us?
		while (XPending(app->XDisplay))
		{
			register XEvent *    evt;

			// Yes. Fetch it, and put the event into an area of our GUIMSG's String[] buffer we're unlikely
			// to overwrite until after we've extracted everything we want
			evt = (XEvent *)(&app->Shared.BinaryData[sizeof(GUIMOUSE)]);
			XNextEvent(app->XDisplay, evt);

			#if defined(DEBUG_XLOOP)
			++debugcount;
			#endif

			// Get which GUIWIN this evt is for. Set GUIAPP'S "current window" to this.
			// Ignore evts not sent specifically to one of our windows
			win = &app->MainWin;
			do
			{
				if (evt->xany.window == win->BaseWindow)
				{
					// Make this the "current window" for most of the lib funcs we may call
					app->Shared.Window = win;

					switch (evt->type)
					{
						// ================ Size/draw related ==================
						case ConfigureNotify:
						{
							#if defined(DEBUG_XLOOP)
							printf("\n\n------------------------- ConfigureNotify event for ");
							window_name(app, win);
							printf("\r\n");
							#endif

							// Save new size in the GUIWIN, and resize gui
							cairo_xlib_surface_set_size(win->CairoWindow, evt->xconfigure.width, evt->xconfigure.height);
							win->WinPos.X = evt->xconfigure.x;
							win->WinPos.Y = evt->xconfigure.y;
//							if (win->WinPos.Width != evt->xconfigure.width || win->WinPos.Height != evt->xconfigure.height)
							{
								win->WinPos.Width = evt->xconfigure.width;
								win->WinPos.Height = evt->xconfigure.height;

								// Schedule redraw of resizeable components like Panel, LIST/DOC/AREA ctls, banner
								win->InternalFlags |= GUIWFLAG_DRAW_RESIZE;

								#if defined(DEBUG_CTL_RESIZE)
								printf("ConfigureNotify requests ");
								window_name(app, win);
								printf(" to be resized.\r\n");
								#endif
							}
							break;
						}

						case Expose:
						{
							register uint32_t       iflags;

							// Cache the flags so we have an unalterable "snapshot" of what we need to draw
							iflags = win->InternalFlags & (GUIWFLAG_DRAW_ALL_CUSTOM|GUIWFLAG_DRAW_CLIP|GUIWFLAG_PANEL_FORMAT|GUIWFLAG_BANNER_ERASE|GUIWFLAG_DRAW_RESIZE|GUIWFLAG_HAS_SIZEABLE|GUIWFLAG_HAS_CENTERED);

							#if defined(DEBUG_WINDOW_DRAW) || defined(DEBUG_XLOOP)
							printf("\n\n------------------------- XEXPOSE event for ");
							window_name(app, win);
							printf("\r\nProcessing ");
							#endif

							// If this expose message was sent by us (submit_update), then whatever needs to
							// be drawn has already been flagged. But if the OS sent this, we need to go
							// through our Panel, Banner, ctl list, preset btns, etc, and flag everything
							// in the update region. Exception: If we're going to erase the entire window
							// below, then don't bother with partial redraw
							if (!evt->xexpose.send_event && !(iflags & GUIWFLAG_DRAW_BACKGROUND))
							{
								register GUIBOX *	box;

								#if defined(DEBUG_WINDOW_DRAW)
								printf("(ConfigureNotify) ");
								#endif

								// Blank that area of the window's background specified in
								// this expose message (IE, fill that section of the window
								// with GUIWIN's background color)
								box = (GUIBOX *)((char *)&app->Shared.BinaryData[PATH_MAX] - sizeof(GUIBOX));
								box->X = evt->xexpose.x;
								box->Y = evt->xexpose.y;
								box->Width = evt->xexpose.width;
								box->Height = evt->xexpose.height;
								blankWindow(app, win, box);

								// Set the VALUE_CHANGE flag of all ctls that overlap
								// that area, PANEL, PRESETS, BANNER, CLOSEBOX
								box->Width += box->X;
								box->Height += box->Y;
								if (!(result = markCtlsInsideArea(app, box)))
								{
									if (!iflags)
									{
										#if defined(DEBUG_WINDOW_DRAW)
										printf(" no flags.\r\n");
										#endif
										break;
									}
								}
								else
									iflags |= (GUIWFLAG_DRAW_CLIP|result);
							}
							#if defined(DEBUG_WINDOW_DRAW)
							prt_flags(iflags, RedrawFlagNames);
							printf(" flags...\r\n");
							#endif

							if (evt->xexpose.count)
							{
								#if defined(DEBUG_WINDOW_DRAW)
								printf("There is another XExpose msg queued.\r\n");
								#endif

								win->InternalFlags |= iflags;
								break;
							}

							// Blank the window background with GUIWIN's background color if doing a full redraw. That
							// saves each individual ctl of needing to clear its own background
							if (iflags & (GUIWFLAG_DRAW_BACKGROUND|GUIWFLAG_DRAW_RESIZE))
							{
								#if defined(DEBUG_WINDOW_DRAW)
								printf("Erased window background.\r\n");
								#endif
								blankWindow(app, win, 0);

								iflags |= GUIWFLAG_DRAW_ALL_CUSTOM;
								win->BannerArea.Height = 0;
							}

							// If expose messages only from OS, then background erasing has already been done
							else if (iflags & GUIWFLAG_DRAW_CLIP)
								iflags |= GUIWFLAG_DRAW_BACKGROUND|GUIWFLAG_DRAW_ALL_CUSTOM;

							if (iflags & GUIWFLAG_DRAW_RESIZE)
							{
								if (iflags & GUIWFLAG_HAS_SIZEABLE) resize_ctls(app, 0);
								if (iflags & GUIWFLAG_HAS_CENTERED) center_ctls(app, win);
							}

							iflags = filter_flags(win, iflags) & ~(GUIWFLAG_DRAW_CLIP|GUIWFLAG_HAS_SIZEABLE|GUIWFLAG_HAS_CENTERED);

							// Clear the window's draw flags since we're doing the drawing right now. If the app
							// calls GuiWinUpdate/GuiCtlUpdate, it will send off another XExpose msg which we'll
							// handle later
							win->InternalFlags &= ~(GUIWFLAG_DRAW_ALL_CUSTOM|GUIWFLAG_DRAW_CLIP|GUIWFLAG_PANEL_FORMAT|GUIWFLAG_BANNER_ERASE|GUIWFLAG_DRAW_RESIZE);

							// Does this window need any drawing?
							if (iflags)
							{
								app->Shared.Command = GUIMSG_TYPE_WINDOW | GUIMSG_ACTION_WINDOW_DRAW;

								// Indicate that this win is now being drawn
								win->InternalFlags |= GUIWFLAG_DRAW_IN_PROGRESS;

								// For winDraw()/draw_ctls() etc
								win->DrawFlags = (uint16_t)iflags;

								#if defined(DEBUG_WINDOW_DRAW)
								printf("GuiAppGetMsg() filtered ");
								prt_flags(iflags, RedrawFlagNames);
								printf(" flags.\r\n");
								#endif

								// Always draw the Banner first since it can vary how much area it
								// takes up, and other parts of the window need to know what space
								// is free. It affects the getMetric(GETMETRIC_IS_HEADSTR) calculation.
								// NOTE: Overwrites GUIMSG contents
								if (iflags & GUIWFLAG_DRAW_BANNER) draw_banner(app, win);

// =================================
// The following code is always executed
// in order for GuiAppGetMsg() to return
// control to the app
// =================================

								// Assume success
success:						result = 0;
ret_to_app:
//								app->Shared.Window = win;

								// These 2 must be reported to the app immediately without intervention
								// by preset dlgs. Expose doesn't generate these, but handling of other
								// cases (handle_misc) may
								if (result != GUIERR_NO_MSG && result != GUIERR_ERROR)
								{
									// For GuiMsgBox/GuiHelpShow/GuiFileDlg/GuiNumpadShow's window, always handle most msgs here,
									// without informing the app. For example, we siphon off the DRAW_WINDOW event so that the
									// app can't draw anything into our preset dialog.
									//
									// GuiMsgBox gets overriding control of all returns to app for any window...
									if (app->BlockingWin)
									{
										// MsgBox disallows the app from getting any notifications
										// except SIGNAL, DRAW, DONE, CANCEL, QUIT, ERROR, NO_MSG, TIMEOUT.
										// This includes siphoning of errors
										result = handle_msgbox_msg(app, result);
									}

									// ...then other preset dialogs only if the evt is for them, and it's not
									// an error
									else if (!result && win->InternalFlags & (GUIWFLAG_HELP_DLG|GUIWFLAG_FILE_DLG|GUIWFLAG_NUMPAD_DLG))
									{
										switch (win->InternalFlags & (GUIWFLAG_HELP_DLG|GUIWFLAG_FILE_DLG|GUIWFLAG_NUMPAD_DLG))
										{
											case GUIWFLAG_FILE_DLG:
												result = handle_file_msg(app, win);
												break;
											case GUIWFLAG_HELP_DLG:
												result = handle_help_msg(app, win);
												break;
											case GUIWFLAG_NUMPAD_DLG:
												result = handle_numpad_msg(app, win);
										}
									}
								}

								// If a non-critical error, report it only if the app requests it. (NOTE: GUIERR_IGNORE
								// is non-critical. So the preset dialogs generally siphon off all events, unless the
								// app sets GUIWIN_OPT_REPORT_ERRORS. Even then, the app doesn't know what input event
								// caused the IGNORE. GUIWIN_OPT_REPORT_ERRORS is really just for debug use). Critical errors,
								// and normal input evts get reported
								if (result)
								{
									if (result > 0 && !(win->Options & GUIWIN_OPT_REPORT_ERRORS)) break;
									app->Shared.Command = GUIMSG_ERROR;
									app->Shared.ErrorNumber = result;
								}
								else
								{
									// If a draw evt, and the app hasn't indicated it does custom drawing, then we
									// can just handle the drawing here without returning to the app
									if (GuiMsgAction(app->Shared.Command) == GUIMSG_ACTION_WINDOW_DRAW)
									{
										if (!(win->Options & GUIWIN_OPT_CUSTOM_DRAWING))
										{
											winDraw(app, win);
											break;
										}

										// App wants us to return a WINDOW_DRAW evt. Fill in the GUIDRAW_PARAMS
//										app->Postpone.Window = win;
										set_guidraw_params(app, win);

										// Indicate we need to do a winDraw() on this window the next time
										// the app calls GuiAppGetMsg()
										app->AppOptions |= GUIAPP_OPT_PENDING_DRAW;
									}
								}

								#if defined(DEBUG_GETMSG_RET) || defined(DEBUG_XLOOP) || defined(DEBUG_TIMER) || defined(DEBUG_CTL)
								printf("\tReturning ");
								if (result)
								{
									printf("%s %d (", result < 0 ? "preset dialog response" : "error", result);
									debug_guimsg_err(app, result);
									printf(")");
								}
								else
									debug_guimsg_cmd(app);
								printf(" to %s.\r\n", caller_name(app->Shared.Window));
								#endif

								// We're giving control back to the app
								app->InternalAppFlags &= ~GUIAPP_IN_EVENT_LOOP;

								// Return 0 if success, or non-zero if an error # that needs
								// reporting to the app. Negative are severe errors. Positive
								// are non-critical
								return result;
							}

							break;
						} // case EXPOSE

						// ==================== Window close, and signals from other threads ===============
						case ClientMessage:
						{
							// Did some app thread send a proprietary msg (ClientMessage with type=1000)
							// to the app's gui thread via GuiWinSignal()?
							if (evt->xclient.message_type == 1000)
							{
								// Yes. Or the bits with what we've accumulated since we last reported signals to the app
								app->ThreadSignal |= evt->xclient.data.l[0];

sig:							// Return control to the app with a TYPE_SERVICE event performing an ACTION_SIGNAL
								#if defined(DEBUG_SIGNAL) || defined(DEBUG_GUIWINSIGNAL) || defined(DEBUG_XLOOP)
								printf("\n\n------------------------- App Signal event\r\nReceived signal bits 0x%08x.\r\n", app->ThreadSignal);
								#endif

								// Prevent other threads from accessing GUIAPP->ThreadSignal while we access it
								if (!(app->AppOptions & GUIAPP_OPT_PLUGIN))
								{
									while (__atomic_or_fetch(&app->Lock, 0x80, __ATOMIC_RELAXED) != 0x80)
									{
//										__atomic_and_fetch(&app->Lock, ~0x80, __ATOMIC_RELAXED);
										usleep(500);
									}
								}

								app->Shared.Signal = app->ThreadSignal;

								// Clear the signal bits now that we're reporting them to the app
								app->ThreadSignal = 0;

								if (!(app->AppOptions & GUIAPP_OPT_PLUGIN)) __atomic_and_fetch(&app->Lock, ~0x80, __ATOMIC_RELAXED);

								app->Shared.Command = GUIMSG_TYPE_SERVICE | GUIMSG_ACTION_SIGNAL;
ret_to_main2:				result = 0;
ret_to_main:				app->Shared.Window = win = &app->MainWin; // all signal events are sent to the main window
								goto ret_to_app;
							}

							#if defined(DEBUG_XLOOP)
							printf("\n\n------------------------- Close Window event\r\n");
							#endif

							// Is the user trying to close this window? Return control to the app with a TYPE_WINDOW event
							// performing a WINDOW_CLOSE action
							if (evt->xclient.message_type == app->WmProtocolsAtom && evt->xclient.data.l[0] == app->WmDeleteWindowAtom)
							{
closew:						app->Shared.Command = GUIMSG_TYPE_WINDOW | GUIMSG_ACTION_WINDOW_CLOSE;
								goto success;
							}

							#if defined(DEBUG_XLOOP)
							printf("\n\n------------------------- Ignored unknown XWindows ClientMessage event %lu\r\n", evt->xclient.message_type);
							#endif
							break
							;
						}

						// ==================== XWindows mouse, keyboard handling =================
						default:
						{
							if (evt->type >= KeyPress && evt->type <= MotionNotify)
							{
								// Clicked on the custom drawn close box (in a window without a titlebar)?
								if ((win->InternalFlags & GUIWFLAG_NOTITLEBAR) && evt->xbutton.button == 1 &&
									evt->xbutton.y <= getMetric(app, GUIMETRIC_PANELHEIGHT) &&
									evt->xbutton.x > win->WinPos.Width - getMetric(app, GUIMETRIC_WINDOWCLOSE))
								{
									goto closew;
								}

								#if defined(DEBUG_XLOOP) || defined(DEBUG_CTL)
								printf("\n\n------------------------- %s event\r\n", xmsg_str(evt->type));
								#endif

								// If GuiMsgBox is blocking, ignore the evts for all other windows
								if ((!app->BlockingWin || app->BlockingWin == win) &&

								// If the app put us in modal mode, and this isn't a modal window, then throw away the event. This
								// prevents the user from interacting with non-modal windows (and their ctls)
									(!(app->InternalAppFlags & GUIAPP_MODAL) || (win->InternalFlags & GUIWFLAG_MODAL)))
								{
									// Process the evt, and fill in our GUIMSG with pertinent info. Typically the event will be
									// reported as a KEY_DOWN, KEY_UP, MOUSE_ON, or MOUSE_UP type of evt
									result = handle_misc(app);

									goto ret_to_app;
								}

								#ifdef DEBUG_XLOOP
								printf("\tA MODAL window blocked the handling of this %s event.\r\n\r\n", xmsg_str(evt->type));
								#endif
								if (app->AppOptions & GUIAPP_OPT_ERROR_BELL) XBell(app->XDisplay, 50);
								break;
							}

							#ifdef DEBUG_XLOOP
							printf("\tIgnored %s XWindows event.\r\n\r\n", xmsg_str(evt->type));
							#endif

						} // default:
					} // switch

					break;
				} // found our GUIWIN

			} while ((win = win->Next));

			#ifdef DEBUG_XLOOP
			if (!win) printf("\tNot an event for any of this toolkit's windows. Ignored.\r\n\r\n");
			#endif
		} // while XPending()

		if (app->AppOptions & GUIAPP_OPT_PENDING_DRAW) goto redraw;

		//  =================== Timer =================
		// Now that there are no more queued XEvents, let's check for any timeout.
		// This code below is for polling apps. Non-polling instead use the return of epoll_wait() below
		if ((app->AppOptions & GUIAPP_OPT_PLUGIN) && app->TimeoutAmt)
		{
			// Check the elapsed time
			timeref = GuiAppGetValue(app, GUI_APP_GET_CLOCK);

			if (timeref - app->Grab.Timeout < app->TimeoutAmt)
			{
				// PLUGIN model can't sleep/wait. If there aren't any msgs, and a tick hasn't yet
				// passed, we're done now. Return GUIERR_NO_MSG to caller
poll_quit:	result = GUIERR_NO_MSG;
				goto ret_to_main;
			}

			// Is this a Grab timeout? Grab timeouts happen when the enduser clicks on some GUICTL,
			// and continues holding down the mouse button. This is used to do any automated
			// increment or decrement to an ARROWS ctl, or waiting for a PUSH ctl to be released
			// before we report it clicked upon.
			// Grab.Win will be non-zero if user has clicked/held the left mouse button on the up
			// or down arrow of an ARROWS GUICTL. Here we automatically inc/dec the ctl's value at
			// a rate of 100 msec. So we need to timeout each "tick".
			// Grab.Win will also be non-zero if the user is "pressing" a PUSH GUICTL. We have nothing
			// to timeout, but we still need to do absolutely nothing else until the user releases the
			// mouse button
			if (app->Grab.Win)
			{
				app->Grab.Timeout = timeref + 100;

grab:       if ((win = app->Grab.Win) && !checkGrab(app, GUIMSG_TYPE_GRAB))
				{
					#if defined(DEBUG_GRAB)
					printf("\tReporting Grab tick to app.\r\n");
					#endif
					goto success;

				}
				#if defined(DEBUG_GRAB)
				printf("\tGrab tick. GuiAppGetMsg() ignores this.\r\n");
				#endif
			}

			// Must be a plugin's timeout
			else
			{
				app->Grab.Timeout = timeref + app->TimeoutAmt;
				goto timeout;
			}
		}

		// ====================================
		// Wait for a XWindows evt, or an app thread calling GuiWinSignal(), or optionally a timeout
		// set by the app

		// Plugin format can't wait/sleep. Return control to plugin. Return GUIERR_PLUGIN_QUIT so the plugin knows
		// there's no more user input. He'll call again when he needs more input
		if (app->AppOptions & GUIAPP_OPT_PLUGIN) goto poll_quit;

		// We use epoll_wait to sleep on both the XWindows "display socket", as well as the
		// signal that some app thread sends to this GUI thread (via GuiWinSignal)
		{
		register int      sleepAmt;

		if (!(sleepAmt = timeref) || (app->Grab.Timeout && app->Grab.Timeout < sleepAmt)) sleepAmt = app->Grab.Timeout;
		if (!sleepAmt) sleepAmt = (app->AppOptions & GUIAPP_OPT_POLL) ? 1 : -1;

		#if defined(DEBUG_XLOOP) || defined(DEBUG_TIMER)
		printf("\tWaiting (epoll) for message. Timeout = %i\r\n", sleepAmt);
		#endif

		if ((result = epoll_wait(app->EventHandle, &app->PollEvent, 1, sleepAmt)) < 0)
		{
			#if defined(DEBUG_XLOOP)
			printf("\tSOCKET ERROR! %i\r\n", result);
			#endif
			result = GUIERR_ERROR;
			goto ret_to_main;
		}

		// Timeout? (For non-polling app only)
		if (!result)
		{
			if (app->TimeoutAmt)
			{
				// This is a timeout the app requested. The app can specify any amount of
				// time. For example, GuiMsgBox can automatically dismiss its dialog after 5 secs.
				// Return control to the app with GUIMSG_ACTION_TIMER_TICK
				if (timeref <= sleepAmt)
				{
					#ifdef DEBUG_TIMER
					printf("\tTimer tick\r\n");
					#endif

timeout:			app->Shared.Command = GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_TIMER_TICK;
					// If app wants a ONESHOT timer, disable the timer now that it timed out.
					// Otherwise reset it to time out again
					if (!app->BlockingWin && (app->AppOptions & GUIAPP_OPT_ONESHOTTIMER)) app->TimeoutAmt = 0;
					goto ret_to_main2;
				}

				timeref -= sleepAmt;
			}

			// Is this a timeout involving a GUICTL?
			else if (app->Grab.Timeout)
			{
				// Yes. Do something with that GUICTL
				if (app->Grab.Timeout <= sleepAmt) goto grab;
				app->Grab.Timeout -= sleepAmt;
			}

			else if (app->AppOptions & GUIAPP_OPT_POLL)
			{
				goto poll_quit;
			}
		}
		// Is this a signal from one of the app's threads calling GuiWinSignal()?
		else if (app->PollEvent.data.fd == app->EventQueue)
		{
			uint64_t		data;

			// Yes. Report to app
			#pragma GCC diagnostic push
			#pragma GCC diagnostic ignored "-Wunused-result"
			#if defined(DEBUG_SIGNAL) || defined(DEBUG_GUIWINSIGNAL)
			if (read(app->EventQueue, &data, sizeof(uint64_t)) < 0)
				printf("\tThread signal via event. Error reading data from signal socket\r\n ");
			#else
			read(app->EventQueue, &data, sizeof(uint64_t));
			#endif
			#pragma GCC diagnostic pop
			goto sig;
		}
		}
	} // forever loop
}


static char check_for_preset(register GUIAPPHANDLE app, register unsigned char mouseBtn)
{
	if (guiCtlIsPreset(app->Shared.Window, app->Shared.SelectedCtl))
	{
		app->Shared.Command |= GUIMSG_TYPE_PRESET;

		// If GUIBTN_HELP clicked on with the left mouse button, then reports SERVICE/SHOW_HELP
		if (mouseBtn == 1 && app->Shared.SelectedSubCtl == GUIBTN_HELP)
		{
			app->Shared.Command = GUIMSG_TYPE_PRESET | GUIMSG_TYPE_SERVICE | GUIMSG_ACTION_SHOW_HELP;
			return 1;
		}

		return -1;
	}
	return 0;
}

/****************** key_to_guiAction() ****************
 * Converts an XWindows XKeyEvent type to my own format of
 * an "event type" and "action" combined into a 32-bit
 * value.
 *
 * Stores the value in GUIAPP->Command.
 */

static void key_to_guiAction(register GUIAPPHANDLE app, register uint32_t keycode)
{
	register unsigned char	match;

	app->KeyFlags &= ~GUIMSG_FLAG_NUMPAD;

	match = (unsigned char)keycode;
	if (keycode == XK_Escape)
	{
		match = GUIMSG_ACTION_ESC;
		goto ret;
	}

	if (keycode == 0xffff)
	{
		match = GUIMSG_ACTION_DEL;
		goto ret;
	}

	if (keycode == XK_Menu)
	{
		// If menu key is being held down, notify app by setting the MENU flag of GUIAPP->Qualifiers. Otherwise
		// clear it
		match = (app->Shared.Command & GUIMSG_TYPE_KEY_OFF) ? GUIMSG_ACTION_PANEL_HOVER_OFF : GUIMSG_ACTION_PANEL_HOVER_ON;
		app->Shared.Command = GUIMSG_TYPE_PANEL;
		app->KeyFlags &= ~GUIMSG_FLAG_MENUKEY;
		if (GUIMSG_ACTION_PANEL_HOVER_ON == match) app->KeyFlags |= GUIMSG_FLAG_MENUKEY;
		goto ret;
	}

	if (keycode >= XK_Home && keycode <= XK_End)
	{
		match = KeyActions[keycode - XK_Home];
		goto ret;
	}

	if (keycode >= XK_F1 && keycode <= XK_F35)
	{
		match = (keycode - XK_F1) | 0x80;
		goto ret;
	}

	if ((keycode & 0xff00) == 0xff00)
	{
		register const unsigned char *   data;

		match = (unsigned char)keycode;
		data = KeyMatch;

		if (keycode >= 0xffb0 && keycode <= 0xffb9)
		{
			app->Shared.Key.Keycap = (match - 0xb0) + '1';
			app->KeyFlags |= GUIMSG_FLAG_NUMPAD;
		}
		else do
		{
			if (match == *data)
			{
				match = (unsigned char)(data - KeyMatch) + GUIMSG_ACTION_BACK;
				goto ret;
			}
			data++;
		} while (match >= *data && *data);
	}

	if (keycode != XK_space)
	{
		app->Shared.Key.Key = match;
		match = GUIMSG_ACTION_OTHER;
	}
	else
ret:	app->Shared.Key.Key = match;

	app->Shared.Qualifiers = app->KeyFlags;
	app->Shared.Command |= match;
}

/****************** mouse_to_guiAction() ****************
 * Converts an XWindows mouse press/release event to my own
 * format of an "event type" and "action" combined into a 32-bit
 * value.
 *
 * Stores the value in GUIAPP->Command.
 */

static void mouse_to_guiAction(register GUIAPPHANDLE app)
{
	switch (app->Grab.MouseBtn & 0x7F)
	{
		// For left mouse button, report to the app a MOUSE_ON event (or a MOUSE_OFF if
		// the button is being released) performing a CLICK action (plus DBLCICK type if the button
		// was double-clicked)
		case 1:
		{
			app->Shared.Command |= GUIMSG_ACTION_CLICK;
			break;
		}

		// For wheel mouse button, report a MOUSE_ON/OFF performing a WHEEL_CLICK action
		case 2:
		{
			app->Shared.Command |= GUIMSG_ACTION_WHEEL_CLICK;
			break;
		}

		// For right mouse button, report a MOUSE_ON/OFF performing a POPUPMENU action
		case 3:
		{
			app->Shared.Command |= GUIMSG_ACTION_POPUPMENU;
			break;
		}

		// For wheel mouse scroll up, report a MOUSE_ON/OFF performing a WHEEL_UP action
		case 4:
		{
			app->Shared.Command |= GUIMSG_ACTION_WHEEL_UP;
			break;
		}

		// For wheel mouse scroll down, report a MOUSE_ON/OFF performing a WHEEL_DOWN action
		case 5:
		{
			app->Shared.Command |= GUIMSG_ACTION_WHEEL_DOWN;
			break;
		}

		// For all other mouse buttons, report a MOUSE_ON/OFF) performing an EXTRABUTTON
		// action. GUIAPP->Mouse.ButtonNum contains the button number
		default:
			app->Shared.Command |= GUIMSG_ACTION_EXTRABUTTON;
	}
}

/************** init_guimsg_mouse() ******************
 * Copies over several data fields of an XWindows
 * mouse XEvent struct to my own GUIAPP format.
 *
 * RETURNS: 0 if an event is to be returned to the
 * app, or GUIERR_IGNORE if the lib should keep control and
 * continue the GuiAppGetMsg() loop.
 */

static int32_t init_guimsg_mouse(GUIAPPHANDLE app, register XEvent * evt, register uint32_t optbits)
{
	// If not left mouse button, check if app wants this
	if (app->Grab.MouseBtn == 1 || (optbits & GUIWIN_OPT_ALL_MOUSEBTN))
	{
		app->Shared.Mouse.X = app->Shared.Mouse.AbsX = (uint16_t)evt->xbutton.x;
		app->Shared.Mouse.Y = app->Shared.Mouse.AbsY = (uint16_t)evt->xbutton.y;
		app->Shared.Mouse.ButtonNum = app->Grab.MouseBtn;
		app->Shared.Qualifiers = (unsigned char)evt->xbutton.state | app->KeyFlags;
		mouse_to_guiAction(app);
	}
	else
	{
		#ifdef DEBUG_CTL
		printf("\tMouse button %u ignored because window's GUIWIN_OPT_ALL_MOUSEBTN not enabled.", evt->xbutton.button);
		#endif
		return GUIERR_IGNORE;
	}

	return 0;
}

/*************** handle_misc() ***************
 * Processes XWindows mouse and keyboard events,
 * both presses and releases.
 */

static int32_t handle_misc(register GUIAPPHANDLE app)
{
	register GUIWINHANDLE win;
	register GUICTL *    ctl;
	register XEvent *    evt;
	uint32_t					optbits;

	win = app->Shared.Window;
	optbits = win->Options;

	#ifdef DEBUG_CTL
	printf("handle_misc() for %s.\r\n", caller_name(win));
	#endif

	// If a different window was operated upon, with the previous evt, then reset
	// doubleclick detection and any grab
	if (app->Grab.Win && app->Grab.Win != win)
	{
		RESETGRAB(app, "\tCancelled grab due to a change of windows.");
		app->Grab.MouseBtn = app->DClickFlag = 0xff;
	}

	evt = (XEvent *)(&app->Shared.BinaryData[sizeof(GUIMOUSE)]);

	switch (evt->type)
	{
		// ===========================================================
		case ButtonPress:
		{
			// Mouse doubleclick detection.
			// Set DClickFlag to 1 if the current mouse btn # matches the previous
			// button # (ie, so far, we have a double-click. But more tests need to be
			// satisfied)
			if (app->DClickFlag)
				app->DClickFlag = 0;
			else if (app->Grab.MouseBtn == evt->xbutton.button)
				app->DClickFlag = 1;

			// If a grab is in progress, and this btn is not the same one that started
			// the grab, silently cancel the grab, and reset doubleclick detection.
			// Ignore this click.
			//
			// If grab was initiated with SPACE or Enter PC key, then ignore this
			// mouse event, but don't cancel grab.
			//
			// If it's the same btn doing the grabbing, we have an error. How can you have a
			//	ButtonPress for _that_ btn when the user has supposedly been holding it down?
			// The user would first need to ButtonRelease it, and we would have ended the grab
			// below. So, this situation means we somehow missed that btn release. Let's fake
			// that grab release now
			if (app->Grab.Win)
			{
				if (app->Grab.MouseBtn > 0x80) goto reset;
				if (!app->DClickFlag)
				{
					RESETGRAB(app, "\tCancelled grab due to different mouse button.");
reset:			app->DClickFlag = 0;
					goto keep_control;
				}
				goto ungrab; // fake a release
			}

			// Save in Grab
			app->Grab.MouseBtn = evt->xbutton.button;

			// Leave DClickFlag = 1 if this 2nd click is within the ClickDelay
			if ((evt->xbutton.time - app->DblClickTime) > (app->Shared.ClickDelay << 4)) app->DClickFlag = 0;
			app->DblClickTime = evt->xbutton.time;

			// Collect info for caller in a generic GUIMOUSE struct, and check whether the button
			// pressed is one the app wants
			app->Shared.Command = GUIMSG_TYPE_MOUSE_ON;
			if (init_guimsg_mouse(app, evt, optbits))
			{
				// The app doesn't want this btn. Reset double-click detection so that the next
				// click will NOT result in any double-click. Instead it will be regarded as the
				// first click of possibly the next double-click
				goto reset;
			}

			// No further processing if RAW_MOUSE. Just which mouse button, whether it
			// was pressed or released, XY coords of the mouse pointer, and if there were
			// any qualifier keys being held (ie SHIFT, CTRL, ALT, MENU)
			if (optbits & GUIWIN_OPT_RAW_MOUSE)
			{
				if (app->DClickFlag) app->Shared.Command |= GUIMSG_TYPE_MOUSE_DBLCLICK;
				goto return_to_app;
			}

			// Check for click on panel
			if (panelOperation(app, GUIPANEL_HOVER|GUIPANEL_CLICK) == GUIPANEL_NONE)
			{
				// Find the ctl clicked on
				ctl = GuiCtlSelectXY(app);

				// A left button TYPE_MOUSE_ON event causes the ctl to be activated, which typically changes
				// its value. For example, clicking on a CHECK toggles the checkbox on/off
				if (app->Grab.MouseBtn == 1)
				{
					// For LIST, it isn't a double-click unless the same item is clicked on
					if (ctl && GuiCtlTypeIs(ctl, GUI_LIST_TYPE) && ((GUICTL_LIST *)ctl)->List.CurrItemNum != app->Shared.ListValue)
						app->DClickFlag = 0;

					if (change_focus(app)) goto return_to_app;
				}

				if (!ctl)
				{
					// Click on a ctl, but not an active component? Ignore
					if (app->Shared.SelectedCtl) goto keep_control;

					// Subtract area containing panelbar, upper preset buttons, and any Banner string
					app->Shared.Mouse.Y -= GuiGetMetric(app, GUIMETRIC_Y_UPPER);

					// If not a click on any ctl, see if app wants it as a background click.
					// For a background mouse click, return what would normally be returned. For example,
					// pressing the right mouse button would result in a TYPE_MOUSE_ON event performing
					// POPUPMENU action on a ctl. But there are 2 differences when the mouse is clicked on some
					// empty space (versus a control).
					//
					// 1) GUIAPP->SelectedCtl is 0 (instead of pointing to the control under the mouse).
					//
					// 2) The event type includes the BACKGROUND (and perhaps DBLCLICK) TYPE flag.
					if (app->DClickFlag && (optbits & GUIWIN_OPT_BACKGROUND_DBLCLICK))
					{
						app->Shared.Command |= GUIMSG_TYPE_MOUSE_DBLCLICK;
						goto background2;
					}

background:		if (!(optbits & GUIWIN_OPT_BACKGROUND_CLICK))
					{
						#ifdef DEBUG_CTLREPORT
						printf("\tNo ctl is selected/active. Ignored due to window's BACKGROUND_CLICK/DBLCLICK option not enabled.\r\n");
						#endif
						goto keep_control;
					}

background2:   app->Shared.Command |= GUIMSG_TYPE_BACKGROUND;

					#ifdef DEBUG_CTL
					printf("\tNo ctl is selected/active. Reporting a MOUSE %s event with a CLICK action, and the BACKGROUND%s flag set.\r\n",
							(app->Shared.Command & GUIMSG_TYPE_MOUSE_OFF) ? "OFF" : "ON",
							(app->DClickFlag) ? " and DBLCLICK" : "");
					#endif
				}
				else
				{
					// If a click on a list/doc up/down arrow, then it has been replaced by
					// a key on evt (in GuiCtlSelectXY)
					if (app->Shared.Command & GUIMSG_TYPE_KEY_ON) goto setval;

					// If a double-click, report as TYPE_DBLCLICK
					if (app->DClickFlag && (ctl->Flags & GUICFLAG_DBLCLICK))
					{
						app->Shared.Command |= GUIMSG_TYPE_MOUSE_DBLCLICK;

						// If a PUSH or ARROWS ctl's DBLCLICK_ACTIVATE flag is set, then bring up a
						// numpad to enter a new value. If an EDIT control, bring up an onscreen keyboard
//						if ((ctl->Flags & (GUICFLAG_DBLCLICK_ACTIVATE|GUICTL_ENUM_MASK)) == (GUICFLAG_DBLCLICK_ACTIVATE|GUI_PUSH_TYPE))
						{

						}
					}

					// If mouse left button, implement mouse grab and/or activate the control (for
					// example toggle a CHECK button)
					if (app->Grab.MouseBtn == 1)
					{
						// Start mouse grab? If so, don't activate the ctl now. Wait until a grab tick
						// or mouse release. Don't report anything to the app right now
keygrab:				if (checkGrab(app, GUIMSG_TYPE_MOUSE_ON) >= 0) goto keep_control;

						// No mouse grab. Set the ctl's new value, and also its VALUE/SEL_CHANGE flags. Note
						// we don't do the actual drawing until app next calls GuiAppGetMsg again, and we get
						// an EXPOSE msg from OS. GuiAppGetMsg() will now return an event to the app
setval:				if (GuiCtlSetValue(app, GUICVALUE_CTL_CLICK) || (ctl->Flags & GUICFLAG_SILENT)) goto keep_control;

						// If the evt involved an upper or lower preset button, let the app know
						// by setting the GUIMSG_TYPE_PRESET flag. But if it's specifically the "Help"
						// preset btn, let the app know by alsp reporting a SERVICE type of evt
						// with a SHOW_HELP action. F1 help key also reports SHOW_HELP, but instead of
						// GUIAPP->Command having TYPE_PRESET set and GUIAPP->SelectedSubCtl = GUIBTN_HELP,
						// TYPE_PRESET is not set, and GUIAPP->SelectedSubCtl = the currently active ctl.
						// So the app can present a generic help page for the help btn, and a page specific to
						// one ctl for F1
						check_for_preset(app, app->Grab.MouseBtn);
					}
				}

			} // panelOperation()

			// Return an event to the app
			goto return_to_app;
		}

		// ===========================================================
		case ButtonRelease:
		{
			app->Shared.Command = GUIMSG_TYPE_MOUSE_OFF;

			// If a grab is in progress, and this btn is the same one that started
			// the grab, we need to do one of 2 things:
			//
			// 1) Check if the initial "hold delay" (before the grab action actually
			// begins) has timed out. If so, then we simply end the grab, report a
			// mouse ON (substitute a mouse ON for this mouse OFF. Note: We didn't
			// report the preceding MOUSE ON which initiated the grab), and reset
			// the double-click detection. (DClickFlag = 0xFF)
			//
			// 2) If no initial time-out occurred, then we end the grab, and report a mouse
			// ON. We do NOT reset double-click detection. Instead we advance it to the
			// first click of a possible double-click. (ie, DClickFlag is set to this mouse
			// btn # instead of 0xFF).
			//
			// If a different mouse btn #, we silently end the grab, reset doubleclick, and send
			// a mouse OFF for this new btn. This should not occur unless we missed the
			// preceding ButtonRelease for the grab button, as well as the ButtonPress for
			// this new btn. But since we don't actually "grab" the system input queue, it's
			// possible those evts got sent to another app).
			if (app->Grab.Win)
			{
				if (evt->xbutton.button != app->Grab.MouseBtn)
				{
					app->DClickFlag = 0xff;
					if (app->Grab.MouseBtn < 0x80)
					{
						#ifdef DEBUG_GRAB
						app->Shared.Buffer = "\tCancelled Grab due to different mouse button.";
						#endif
						goto cgrab;
					}
				}
				else
				{
					// Check if the mouse pointer is over the ctl when released. If
					// not, abort the grab. So to activate a PUSH, the user must both
					// press and release the mouse over the button
					app->Shared.SelectedCtl = ctl = app->Grab.Ctl;
					app->Shared.Window = win = app->Grab.Win;
					init_guimsg_mouse(app, evt, GUIWIN_OPT_ALL_MOUSEBTN);
					GuiCtlSelectXY(app);
					if (app->Shared.SelectedCtl != ctl)
					{
						#ifdef DEBUG_GRAB
						app->Shared.Buffer = "\tCancelled Grab due to a different ctl released upon.";
						#endif
cgrab:				RESETGRAB(app, app->Shared.Buffer);
					}
					else
					{
ungrab:		   	if (!checkGrab(app, GUIMSG_TYPE_MOUSE_OFF)) goto silent;
					}
				}

				goto keep_control;
			}

			if (!(optbits & GUIWIN_OPT_WANT_MOUSEUP) || init_guimsg_mouse(app, evt, optbits)) goto keep_control;

			// Does app want GUIAPP->SelectedCtl set to the ctl or panel item released upon?
			if (optbits & GUIWIN_OPT_MOUSEUP_REPORT_CTL)
			{
				// Panel items take precedence over ctls. If mouse ptr over panel when button released, set
				// GUIAPP->Command to
				if (panelOperation(app, GUIPANEL_HOVER) == GUIPANEL_NONE)
				{
					// Yes. Set GUIAPP->SelectedCtl, but note that mouse button release doesn't change the (win->CurrentCtl) selection
					GuiCtlSelectXY(app);
					goto silent;
				}
			}
			else
			{
				app->Shared.SelectedCtl = win->CurrentCtl;
silent:		if (!(ctl = app->Shared.SelectedCtl)) goto background;
silent2:		if (ctl->Flags & GUICFLAG_SILENT) goto keep_control;
			}

return_to_app:
			return 0;
		}

		// ===========================================================
		case KeyRelease:
		{
			register XEvent * ptr;

			// Eliminate key repeat except for arrow keys
			if (evt->xkey.keycode != app->Arrows[0] &&
				evt->xkey.keycode != app->Arrows[1] &&
				evt->xkey.keycode != app->Arrows[2] &&
				evt->xkey.keycode != app->Arrows[3])
			{
				ptr = (XEvent *)((char *)&app->Shared.BinaryData[PATH_MAX] - sizeof(XEvent));
				if (XEventsQueued(app->XDisplay, QueuedAfterReading))
				{
					XPeekEvent(app->XDisplay, ptr);
					if (ptr->type != KeyPress || ptr->xkey.time != evt->xkey.time || ptr->xkey.keycode != evt->xkey.keycode) break;
					XNextEvent(app->XDisplay, evt);

					#if defined(DEBUG_XLOOP) || defined(DEBUG_GRAB)
					printf("\tRepeated key ignored.\r\n");
					#endif
					goto keep_control;
				}
			}

			if (app->SuperKeycode == evt->xkey.keycode)
			{
				#if defined(DEBUG_CTL)
				printf("\tWindows super key is OFF.\r\n");
				#endif
				app->InternalAppFlags &= ~GUIAPP_WINKEY;
				goto keep_control;
			}

			app->Shared.Command = GUIMSG_TYPE_KEY_OFF;

			// If we're not currently doing a keygrab for RETURN or SPACE, or tossing away this release event,
			// then see if the app wants key releases
			if (!app->Grab.Win && !win->SiphonKey && !(optbits & GUIWIN_OPT_WANT_KEYUP))
			{
				#if defined(DEBUG_CTL) || defined(DEBUG_GRAB)
				printf("\tIgnored because %s.\r\n", (optbits & GUIWIN_OPT_WANT_KEYUP) ? "key release is siphoned" : "window's WANT_KEYUP option not enabled");
				#endif
keep_control:
				#ifdef DEBUG_CTL
				printf("\tReturned to GuiAppGetMsg\r\n\r\n");
				#endif
				return GUIERR_IGNORE;
			}

			goto keyoff;
		}

		// ===========================================================
		case KeyPress:
		{
			register uint32_t    keycode;

			// Key press is reported as a GUIMSG_TYPE_KEY_ON event. Because there are many keys,
			// there are many actions associated with key press. For most keys, the
			// action is OTHER, and GUIAPP->Key.Key will contain an ascii character.
			// Non-printable chars will typically have their own action. For example,
			// the Page Up key performs a PAGE_UP action. Some keys can take on different
			// actions, depending upon what window options you choose. For example, the
			// Enter key will by default report a GUIMSG_TYPE_KEY_ON (or KEY_OFF if being
			// released) with a GUIMSG_ACTION_RETURN action, But if you enable the ENTER_AS_CLICK
			// window option, then it simulates a left mouse button click, and will instead
			// report a GUIMSG_TYPE_MOUSE_ON (or MOUSE_OFF) with a GUIMSG_ACTION_CLICK action.
			app->Shared.Command = GUIMSG_TYPE_KEY_ON;
keyoff:	keycode = XLookupKeysym((XKeyEvent *)evt, 0) & 0xFFFF;

			// Is this is a key release for a preceding key press that we siphoned off below?
			// If so, silently toss away this release
			if (app->Shared.Command & GUIMSG_TYPE_KEY_OFF)
			{
				if (keycode == win->SiphonKey)
				{
					win->SiphonKey = 0;
					if (app->Grab.Win)
					{
						app->DClickFlag = 1;
						app->Grab.MouseBtn = 0x81;
						goto ungrab;
					}

					#if defined(DEBUG_CTL)
					printf("\tDiscarded this KEY_OFF because its KEY_ON was used for some window option.\r\n");
					#endif
					goto keep_control;
				}

				win->SiphonKey = 0;
			}
			else
			{
				if (keycode == XK_Super_L)
				{
					#if defined(DEBUG_CTL)
					printf("\tWindows super key is ON.\r\n");
					#endif
					app->SuperKeycode = evt->xkey.keycode;
					app->InternalAppFlags |= GUIAPP_WINKEY;
					win->SiphonKey = 0;
					goto keep_control;
				}

				// Assume we need to siphon the subsequent key release
				win->SiphonKey = keycode;
			}

			if ((keycode & 0xffff) == 0xFFFF || keycode < XK_Shift_L)
			{
				// Store arrow raw codes so our keyrelease code above can filter out
				// repeated keys, except for arrows
				if (keycode >= XK_Left && keycode <= XK_Down)
				{
					// Don't filter arrow key release
					win->SiphonKey = 0;
					app->Arrows[keycode - XK_Left] = evt->xkey.keycode;
				}

				// See if there's a currently selected ctl
				app->Shared.SelectedSubCtl = win->CurrentSubCtl;
				app->Shared.SelectedCtl = ctl = win->CurrentCtl;

				// Translate certain (mostly non-ascii) "command keys" to my own generic abstract coding
				{
				register unsigned char  flag;

				app->Shared.Qualifiers = app->KeyFlags;
				flag = (optbits & GUIWIN_OPT_KEYCAP) ? 1 : 0;
				if (ctl && GuiCtlTypeIs(ctl, GUI_EDIT_TYPE)) flag = 2;
				else if (keycode == XK_space && (optbits & GUIWIN_OPT_SPACE_AS_ENTER)) keycode = XK_Return;
				key_to_guiAction(app, keycode);
				app->Shared.Qualifiers |= (unsigned char)evt->xkey.state | (app->InternalAppFlags & GUIAPP_WINKEY);

				// If an edit ctl is currently selected, or app set window's KEYCAP option,
				// translate virtual to keycap. Mostly this is for characters that are
				// language dependent like umlauts and such
				if (flag) virtkey_to_keymap(app, flag & 1);
				else app->Shared.Key.Keycap = 0;
				}

				app->Shared.Key.RawKey = keycode;

				// If a grab is in progress, ignore all keys except qualifiers. The exception is ESC key cancels grab
				// and SPACE/return can initiate/end mouse grab
				if (app->Grab.Win)
				{
					if (keycode == XK_Escape) goto ungrab;

					// If the grab was started via mouse btn (not PC key), then we ignore all
					// but the ESC key. But if started via the SPACE or Return keys, then look
					// for the respective KEYUP
					if (app->Grab.MouseBtn != 0x81 || keycode != XK_Return) goto keep_control;
				}

				// If RAW_KEY set, the above is all we return to the app. Just the key "id" (Type/Action), whether it's
				// pressed or released, whether any qualifier keys are also being held, and whether some control is
				// currently selected (highlighted in a red color)
				if (optbits & GUIWIN_OPT_RAW_KEY) goto return_to_app;

				// For keydown, apply some extra processing
				if (app->Shared.Command & GUIMSG_TYPE_KEY_ON)
				{
					// App wants ESC key to generate a MOUSE ON event with CLICK action for a virtual GUIBTN_CANCEL preset btn?
					if (keycode == XK_Escape)
					{
						if (optbits & GUIWIN_OPT_ESC_KEY_CANCEL)
						{
							app->Shared.Command = GUIMSG_TYPE_MOUSE_ON | GUIMSG_TYPE_PRESET | GUIMSG_ACTION_CLICK;
							app->Shared.SelectedCtl = ctl = &win->LowerBtnsCtl.Ctl;
							app->Shared.SelectedSubCtl = ((GUICTL_PUSH *)ctl)->Select = (unsigned char)GUIBTN_CANCEL;
							app->Shared.Mouse.ButtonNum = app->Grab.MouseBtn = 1;
							goto return_to_app;
						}
					}

					// Did the app enable special functionality of the TAB key? TAB can be used to rotate focus
					// among the ctls. Setting window option TAB_NEXT_CTL enables this. Also TAB_NEXT_PANEL enables
					// CTRL + TAB to cycle through the panelbar items
					if (keycode == XK_Tab)
					{
						if (optbits & (GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_TAB_NEXT_PANEL))
						{
							if ((optbits & GUIWIN_OPT_TAB_NEXT_PANEL) && (app->Shared.Qualifiers & GUIMSG_FLAG_CTRL))
								panelOperation(app, (optbits & GUIWIN_OPT_ENTER_AS_PANEL) ? GUIPANEL_NEXT|GUIPANEL_CLICK : GUIPANEL_NEXT);
							else if (optbits & GUIWIN_OPT_TAB_NEXT_CTL)
							{
								if (GuiCtlNext(app) || guiCtlIsPreset(win, app->Shared.SelectedCtl) || (app->Shared.SelectedCtl->Flags & GUICFLAG_SILENT)) goto keep_control;
							}
							#ifdef DEBUG_CTL
							if (app->Shared.Command & (GUIMSG_TYPE_FOCUS_ON|GUIMSG_TYPE_SUBFOCUS_ON))
							{
								const char *   name;

								name = ((app->Shared.Command & GUIMSG_ACTION_MASK) == GUIMSG_ACTION_FOCUS_CTL ? "CTL" : "PANEL");
								printf("\tTranslated to a TYPE_FOCUS event with a FOCUS_%s action because window's TAB_NEXT_%s option is enabled.", name, name);
							}
							#endif
						}
						else
							win->SiphonKey = 0;

						goto return_to_app;
					}

					// If GUIWIN_OPT_SHOW_HELP, then F1 selects help
					if ((optbits & GUIWIN_OPT_SHOW_HELP) && keycode == XK_F1)
					{
						app->Shared.Command = GUIMSG_TYPE_SERVICE | GUIMSG_ACTION_SHOW_HELP;

						#if defined(DEBUG_CTL)
						printf("\tConsumed as a help key because window's SHOW_HELP option enabled.\r\n");
						#endif
						goto return_to_app;
					}

					// If no ctl was selected when user pressed/released a key, does the app want it anyway?
					if (!ctl)
					{
						// If app set LIST_KEY_FOCUS, and user pressed ENTER, PAGE up/down, arrow up/down
						// then app wants the active LIST (or first LIST) to process this keystroke
						if ((optbits & GUIWIN_OPT_LIST_KEY_FOCUS) && (app->Shared.SelectedCtl = findCtlByType(win->Ctls, GUI_LIST_TYPE))) goto keyjmp4;

						if ((optbits & GUIWIN_OPT_NUMPAD_KEYS) && (app->Shared.SelectedCtl = findCtlByType(win->Ctls, GUI_NUMPAD_TYPE))) goto keyjmp3;

						if ((optbits & GUIWIN_OPT_DOC_KEYS) && (app->Shared.SelectedCtl = findCtlByType(win->Ctls, GUI_DOC_TYPE))) goto keyjmp;

bk:					if (!(optbits & GUIWIN_OPT_BACKGROUND_KEY))
						{
							#if defined(DEBUG_CTL)
							printf("\tIgnored because no control is currently selected, and the window's BACKGROUND_KEY option isn't enabled.\r\n");
							#endif
							goto keep_control;
						}

						win->SiphonKey = 0;
						goto background2;
					}

					// An EDIT ctl is a very key-intensive ctl, so we handle it first, as a special case
					if (GuiCtlTypeIs(ctl, GUI_EDIT_TYPE))
					{
						// Always return the ENTER key as an EDIT_DONE action. This differentiates between
						// "entering" and "leaving" the ctl, since entering (ie, selecting) the ctl will
						// result in a CLICK/DBLCLICK event if the user clicks the mouse on it, or a
						// FOCUS_CTL event if he tab-keys to it
						if (keycode == XK_Return)
						{
							#if defined(DEBUG_CTL)
							printf("\tConsumed by EDIT control.\r\n");
							#endif

							if (!(ctl->Flags & GUICFLAG_SILENT))
							{
								set_edit_done(app, (GUICTL_EDIT *)ctl, 0);
								goto return_to_app;
							}
						}

						// Insert the char without interaction with app
						else
							insertEditboxKey(app);
						goto keep_control;
					}

found2:			if (GuiCtlTypeIs(ctl, GUI_DOC_TYPE))
					{
						register char  result;

keyjmp:				if ((result = doc_handler(app)) >= 0)
						{
							#if defined(DEBUG_CTL)
							printf("\tProcessed by DOC control. %seported to app.\r\n", result ? "Not r" : "R");
							#endif
							return result;
						}

						goto keep_control;
					}

					// GUICTL_LIST
					if (GuiCtlTypeIs(ctl, GUI_LIST_TYPE))
					{
keyjmp4:				switch (listUserAction(app))
						{
							case 0:
								goto silent2;
							case GUIERR_BADCMD:
								app->Shared.SelectedCtl = ctl;
						}

						goto keep_control;
					}

					if (GuiCtlIsNumpad(ctl))
					{
keyjmp3:				if (!numpadOperation(app))	goto silent2;
						goto keep_control;
					}

					// Special functionality of Return key. It can be set to function like a left mouse button click
					if (keycode == XK_Return &&

						// App wants us to handle ENTER key by translating to GUIMSG_TYPE_MOUSE_ON | GUIMSG_ACTION_CLICK?
						// This is automatically enabled for preset btns
						(guiCtlIsPreset(win, ctl) || (optbits & GUIWIN_OPT_ENTER_AS_CLICK)))
					{
						#if defined(DEBUG_CTL)
						printf("\tRegarded as a click on some control because window's ENTER_AS_CLICK enabled.\r\n");
						#endif
						if (GuiCtlTypeIs(ctl, GUI_ARROWS_TYPE) && getNewArrowsValue(app, (GUICTL_ARROWS *)ctl, app->Shared.SelectedSubCtl) < 0) goto keep_control;

						// Fake a mouse click. Keep KeyFlags
						set_mouse_type(app, ctl);
						goto keygrab;
					}

					{
					register GUICTL *	try;

					if ((optbits & GUIWIN_OPT_LIST_KEY_FOCUS) && (try = findCtlByType(win->Ctls, GUI_LIST_TYPE)))
					{
						#if defined(DEBUG_CTL)
						printf("\tConsumed by LIST control because of GUIWIN_OPT_LIST_KEY_FOCUS.\r\n");
						#endif
found:				app->Shared.SelectedCtl = ctl = try;
						goto found2;
					}

					if ((optbits & GUIWIN_OPT_NUMPAD_KEYS) && (try = findCtlByType(win->Ctls, GUI_NUMPAD_TYPE)))
					{
						#if defined(DEBUG_CTL)
						printf("\tConsumed by NUMPAD control because of GUIWIN_OPT_NUMPAD_KEYS.\r\n");
						#endif
						goto found;
					}

					if ((optbits & GUIWIN_OPT_DOC_KEYS) && (try = findCtlByType(win->Ctls, GUI_DOC_TYPE)))
					{
						#if defined(DEBUG_CTL)
						printf("\tConsumed by DOC control because of GUIWIN_OPT_DOC_KEYS.\r\n");
						#endif
						goto found;
					}
					}
				} // key down

				if (!ctl || !guiCtlIsPreset(win, ctl))
					goto bk;

			} // < XK_Shift_L
		} // KeyPress
	} // (evt->type)

	goto keep_control;
}

static void set_mouse_type(register GUIAPPHANDLE app, register GUICTL *ctl)
{
	app->Shared.Command = (ctl->Flags & GUICFLAG_DBLCLICK) ? GUIMSG_TYPE_MOUSE_ON|GUIMSG_ACTION_CLICK|GUIMSG_TYPE_MOUSE_DBLCLICK : GUIMSG_TYPE_MOUSE_ON|GUIMSG_ACTION_CLICK;
	app->Shared.Mouse.ButtonNum = app->Grab.MouseBtn = 1;
}

/*
 * GUIAPP->Window
 * GUIAPP->SelectedCtl and SelectedSubCtl are the ctl to be given the focus.
 */

static char change_focus(register GUIAPPHANDLE app)
{
	GUIWINHANDLE               win;
	register unsigned char     focusChgFlag;
	register GUICTL *          ctl;

	win = app->Shared.Window;
	ctl = app->Shared.SelectedCtl;

	// Is this a click on a different ctl (CurrentCtl != SelectedCtl)? If so, we have a focus change.
	// If a different sub-ctl of the same ctl (RADIO/PUSH/CHECK/ARROWS), then we don't have a focus
	// change per se. But we do have a highlight change.
	focusChgFlag  = 0;
	if (win->CurrentCtl != ctl) focusChgFlag = 2;
	else if (win->CurrentSubCtl != app->Shared.SelectedSubCtl) focusChgFlag |= 1;

	// If this ctl is already selected, we're done (as far as focus change is concerned. There may
	// also be value change concerns. For example clicking on the same CHECK ctl will toggle the
	// checkmark on/off. But clicking on a selected RADIO btn does nothing. We leave it to the
	// caller to handle any value change situation. Here we determine only whether to set
	// GUICFLAG_SEL_CHANGE, not GUICFLAG_VALUE_CHANGE)
	if (focusChgFlag)
	{
		// Focus change means no double-click
		app->DClickFlag = 0;

		// Also cancels mouse grab
		RESETGRAB(app, "Grab cancelled due to a different control being selected.");

		app->Shared.Command |= (focusChgFlag == 1 ? GUIMSG_TYPE_SUBFOCUS_ON : GUIMSG_TYPE_FOCUS_ON);

		// Mark the current ctl for redraw (in unselected state)
		if (win->CurrentCtl)
		{
			GUICTLUPDATE(app, win, win->CurrentCtl, GUICFLAG_SEL_CHANGE | GUIUPDATE_SUB_ID(win->CurrentSubCtl), "change_focus");

			// If the ctl losing the focus is an EDIT ctl, we may need to substitute an EDIT CHANGE/DONE event
			if (handleEditFocusLoss(app, win)) return -1;
		}

		// Make sure the ctl gathers user input. If not, it can't be "selected" for such
		if (!(win->CurrentCtl = ctl) || (ctl->Flags & (GUICFLAG_NO_FOCUS|GUICFLAG_HIDE)))
			clear_current_ctl(win);
		else
		{
			// Set the new ctl as current, and schedule for redraw
			win->CurrentSubCtl = app->Shared.SelectedSubCtl;
			GUICTLUPDATE(app, win, ctl, GUICFLAG_SEL_CHANGE | GUIUPDATE_SUB_ID(win->CurrentSubCtl), "change_focus");
			check_for_preset(app, 0);
		}
	}

	return 0;
}

static void virtkey_to_keymap(register GUIAPPHANDLE app, register unsigned char israw)
{
	KeySym            keysym;
	register char *   buffer;

	buffer = &app->Shared.String[sizeof(XKeyEvent) + sizeof(GUIMOUSE)];
	XLookupString((XKeyEvent *)(&app->Shared.String[sizeof(GUIMOUSE)]), buffer, ((char *)&app->Shared.String[PATH_MAX] - buffer) - 1, &keysym, 0);
	app->Shared.Key.Keycap = buffer[0];

	if (israw)
	{
		register char *      temp;

		temp = (char *)&app->Shared.Key.Name;
		while ((*temp++ = *buffer++));
	}
}

#if defined(DEBUG_GRAB)
static void resetGrab(register GUIAPPHANDLE app, const char * name)
#else
static void resetGrab(register GUIAPPHANDLE app)
#endif
{
	if (app->Grab.Win)
	{
		if (app->Grab.Ctl)
			GUICTLUPDATE(app, app->Grab.Win, app->Grab.Ctl, GUIUPDATE_ALL_SUBCTLS|GUIUPDATE_VALUE, name);
		app->Grab.Win = 0;
		app->Grab.Ctl = 0;
		app->Grab.Timeout = 0;
//		app->Grab.SubCtl = 0xFF;
		app->InternalAppFlags &= ~GUIAPP_GRAB_IN_PROGRESS;
	}
}

static char checkGrab(register GUIAPPHANDLE app, register uint32_t type)
{
	register GUIWINHANDLE      win;
	register GUICTL *          ctl;
	register uint32_t          flags;
	register char              result;

	#ifdef DEBUG_GRAB
	printf("checkGrab()\r\n");
	#endif

	// Are we dealing with starting a Grab (ON)? Or continuing/ending it (GRAB or OFF)?
	if (!(type & GUIMSG_TYPE_MOUSE_ON))
	{
		// Continue/end

		win = app->Grab.Win;
		ctl = app->Grab.Ctl;

		// Make sure we're still grabbing the same ctl that was initially clicked upon
		if (win->CurrentCtl != ctl)
		{
			RESETGRAB(app, "\tCancelled Grab due to a change in control.");
			return GUIERR_GRAB;
		}

		app->Shared.SelectedCtl = ctl;
		app->Shared.SelectedSubCtl = app->Grab.SubCtl;
		app->Shared.Window = win;

		flags = ctl->Flags;

		// Is a grab already in progress? (the initial click has been held past the
		// startup delay)
		if (!(app->InternalAppFlags & GUIAPP_GRAB_IN_PROGRESS))
		{
			// Not in progress. If caller passed TYPE_MOUSE_OFF or TYPE_KEY_OFF, then the user has released the
			// mouse button before the initial 1 sec grab delay. So the grab hasn't actually started
			// yet (and we're not going to start). Instead we silently cancel grab, and treat this
			// as a single (MOUSE_ON) click. On the other hand, if caller passes GUIMSG_TYPE_GRAB, then
			// the 1 sec has just timed out, and we're therefore officially entering grab mode
			if (type & GUIMSG_TYPE_GRAB)
			{
				// We're officially in grab mode. Set a flag to note this
				app->InternalAppFlags |= GUIAPP_GRAB_IN_PROGRESS;

				#if defined(DEBUG_GRAB)
				if (app->Grab.MouseBtn == 0x81)
					printf("\tStarting grab on PC key...\r\n");
				else
					printf("\tStarting grab on mouse button %u...\r\n", app->Grab.MouseBtn);
				#endif

				// QUIET flag doesn't want to know about the incrementing/decrementing values. Only the final
				// value (on MOUSE OFF). So just increment/decreapp->Grab.MouseBtn;ment the value without informing app
				if (flags & GUICFLAG_GRAB_QUIET) goto none;

				// Without QUIET mode, we report the first event as GUIMSG_TYPE_MOUSE_ON | GUIMSG_ACTION_GRAB
				goto start;
			}

			// Report MOUSE ON (as well as perhaps DBLCLICK) to app
			app->Shared.Command = (app->DClickFlag && app->Grab.MouseBtn != 0x81 ? (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_MOUSE_DBLCLICK) : GUIMSG_TYPE_MOUSE_ON);

			// If a preset btn, report GUIMSG_TYPE_PRESET to app
			// Exception: Help preset button reports GUIMSG_TYPE_PRESET|GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_SHOW_HELP
			check_for_preset(app, app->Grab.MouseBtn);
		}

		// Grab has been happening. Just check if user wants it to end (by releasing the
		// mouse btn)
		else if (type & (GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_KEY_OFF))
		{
			type = GUIMSG_TYPE_MOUSE_OFF;

			// Yes, he does. Now we just need to know how the app wants this reported. EXPLICIT
			// wants GUIMSG_TYPE_MOUSE OFF | GUIMSG_ACTION_GRAB command
			if (flags & GUICFLAG_GRAB_EXPLICIT) goto ex;

			// GRAB QUIET wants only this final value, reported as if a normal single click of
			// just GUIMSG_TYPE_MOUSE ON
			app->Shared.Command = GUIMSG_TYPE_MOUSE_ON;
		}
		else
		{
			// Since this is a continue event, QUIET doesn't want to hear about it
			if (flags & GUICFLAG_GRAB_QUIET)
none:			app->Shared.Command = 0;

			// For EXPLICIT, the app wants to differentiate between start and continue. The first event is
			// GUIMSG_TYPE_MOUSE_ON with GUIMSG_ACTION_CLICK. (ie, A normal mouse press.) Subsequent events
			// are GUIMSG_TYPE_MOUSE_ON with GUIMSG_ACTION_GRAB. (The final event will be GUIMSG_TYPE_MOUSE_OFF
			// with GUIMSG_ACTION_GRAB)
			else
			{
				if (!(flags & GUICFLAG_GRAB_EXPLICIT))
start:			type = GUIMSG_TYPE_MOUSE_ON;
ex:			app->Shared.Command = type | GUIMSG_TYPE_GRAB;
			}
		}

		// =============
		// Change the value
		// =============
		switch (flags & GUICTL_ENUM_MASK)
		{
			case GUI_NUMPAD_TYPE:
			{
				if ((result = numpadOperation(app))) app->Shared.Command = 0;
				GUICTLUPDATE(app, app->Shared.Window, ctl, GUICFLAG_SEL_CHANGE | GUIUPDATE_SUB_ID(app->Grab.SubCtl), "checkGrab Numpad");
				goto pad;
			}

			case GUI_ARROWS_TYPE:
			{
				// Can the value be inc/dec?
				if ((result = getNewArrowsValue(app, (GUICTL_ARROWS *)ctl, app->Grab.SubCtl)) <= 0)
				{
					// No. Stop the timer ticks and just "freeze" the slider in a grab state (until mouse release)
					if (result < 0)
					{
						#ifdef DEBUG_GRAB
						printf("\tThe ARROWS' value has hit the low/high limit. Grab is \"frozen\".\r\n");
						#endif
						type = app->Shared.Command = 0;
					}
					else
					{
						// If result = 0, then the value can be inc/dec, but it will then be
						// at its max/min limit. (The grab must freeze after this final event)
						app->Shared.Command = (flags & GUICFLAG_GRAB_EXPLICIT) ? GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_GRAB : GUIMSG_TYPE_MOUSE_ON;
						type = GUIMSG_TYPE_MOUSE_OFF;
					}
				}

				// fall through
			}

			case GUI_PUSH_TYPE:
				result = 0;
		}

		// Inc/dec the ctl's value. Enable/disable its up/down arrows if needed.
		// Mark ctl for graphical update
		GuiCtlSetValue(app, GUICVALUE_CTL_CLICK);

		// App wants to know about this event?
pad:	if (app->Shared.Command)
		{
			#ifdef DEBUG_GRAB
			printf("\tReporting this grab event to app...\r\n");
			#endif
			app->Shared.Mouse.ButtonNum = app->Grab.MouseBtn & 0x7f;
			if (app->Shared.Command & (GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_GRAB|GUIMSG_TYPE_MOUSE_ON)) mouse_to_guiAction(app);
			app->Shared.Qualifiers = app->KeyFlags;
		}
		else
		{
			#ifdef DEBUG_GRAB
			if (type) printf("\tThe control's value has changed. But no report to app because of GUICFLAG_GRAB_QUIET.\r\n");
			#endif
			result = GUIERR_IGNORE; // Consider this a silent tick
		}

		// Grab is ending?
		if ((type & (GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_KEY_OFF)))
		{
			app->Grab.Ctl = 0;
			RESETGRAB(app, "\tGrab successfully ended.");
		}
		else if (type)
		{
			#ifdef DEBUG_GRAB
			printf("\tStarting another Grab tick timeout.\r\n");
			#endif
			// Reset for another tick
			if (app->AppOptions & GUIAPP_OPT_PLUGIN)
				app->TimeoutAmt = 100;
			else
				app->Grab.Timeout = 100;
		}
		else
			result = GUIERR_IGNORE;

		return result;
	}

	// ====================================
	// Caller wants us to start a grab, if applicable to the selected ctl
	// if (type == GUIMSG_TYPE_MOUSE_ON)
	{
		ctl = app->Shared.SelectedCtl;
		flags = ctl->Flags;

		switch (flags & GUICTL_ENUM_MASK)
		{
			case GUI_PUSH_TYPE:
			{
				if (flags & GUICFLAG_ON_ONLY) break;
				GuiCtlSetValue(app, GUICVALUE_CTL_CLICK);
				goto grab;
			}

			case GUI_NUMPAD_TYPE:
			{
				GUICTLUPDATE(app, app->Shared.Window, ctl, GUICFLAG_SEL_CHANGE | GUIUPDATE_SUB_ID(app->Shared.SelectedSubCtl), "checkGrab Numpad");
				flags &= ~GUICFLAG_GRABABLE;
				goto grab;
			}

			case GUI_ARROWS_TYPE:
			{
				// Have we already inc/dec the ctl to its high/low limit? If so,
				// don't start the grab
				if (getNewArrowsValue(app, (GUICTL_ARROWS *)ctl, app->Shared.SelectedSubCtl) >= 0)
				{
					flags |= GUICFLAG_GRABABLE;	// to pass if() below
grab:				app->Grab.Win = app->Shared.Window;
					app->Grab.Ctl = ctl;
					app->Grab.SubCtl = app->Shared.SelectedSubCtl;
					if (flags & GUICFLAG_GRABABLE)
					{
						// Start with an initial delay of 1 sec, in which the user can release
						// the mouse btn to cancel the grab. In that case, his action is viewed
						// as merely a single click
						app->Grab.Timeout = 1000;

						// Get initial time, to be used as a start reference. If not polling, we don't
						// need a start reference -- just an amount of time to delay
						if (app->AppOptions & GUIAPP_OPT_PLUGIN)
						{
							app->Grab.Timeout = GuiAppGetValue(app, GUI_APP_GET_CLOCK);
							app->TimeoutAmt = 1000;
						}
						#if defined(DEBUG_GRAB)
						printf("\tStarting initial grab timeout...\r\n");
						#endif
					}
					#if defined(DEBUG_GRAB)
					else
						printf("\tCtl doesn't support grabbing.\r\n");
					#endif
				}

				// Don't report to app, and don't trigger the ctl. Wait until mouse release, or
				// grab tick
				return GUIERR_IGNORE;
			}
		}
	}

	return -1; // Proceed with normal (non-grab) handling for this ctl
}

/******************* GuiCtlSetValue() ********************
 * Sets the current value of a ctl, based upon the
 * values in the GUIAPP. Used to accept the new
 * value processed in handle_misc().
 *
 * GUIAPP fields must be set:
 * Window =       Window containing the GUICTL.
 * SelectedCtl =  Ptr to the GUICTL.
 * SelectedSubCtl =  0-BASED index of the sub ctl (for PUSH, CHECK,
 *                RADIO, ARROWS, LIST, DOC).
 *
 * LIST ctl must also set GUIAPP->Command to the action performed
 * on the list -- GUIMSG_ACTION_UP/DOWN/PAGE_UP/PAGE_DOWN/CLICK.
 * For CLICK, also set ListValue to the item number to be
 * selected.
 *
 * ARROWS must set ArrowsValue.
 *
 * RETURN: 0 if success. GUIERR value if fail.
 *
 * NOTE: Sets the GUIAPP->Command VALUE_CHANGE flag, and returns 0 if the
 * value changes. Also sets the window's DRAW_CTLS flag.
 */

unsigned char GuiCtlSetValue(GUIAPPHANDLE app, uint32_t operation)
{
	register GUICTL *       ctl;
	register uint32_t       flags;
	register unsigned char  subCtlId;

	subCtlId = app->Shared.SelectedSubCtl;
	if ((ctl = app->Shared.SelectedCtl))
	{
		flags = ctl->Flags;
		switch (GuiCtlTypeF(flags))
		{
			case GUI_PUSH_TYPE:
			{
				// App wants to simulate a button push?
				if (operation & (GUICVALUE_CTL_CLICK|GUICVALUE_NEW_VALUE))
				{
					if (operation & GUICVALUE_CTL_CLICK)
						((GUICTL_PUSH *)ctl)->Select = 0xff;	// Ensure the new value is accepted

					if (ctl->Flags & GUICFLAG_NOSTRINGS)
					{
						if (ctl->IdNumber != subCtlId)
						{
							ctl->IdNumber = subCtlId;
							flags = GUIUPDATE_SUB_ID(0) | GUICFLAG_VALUE_CHANGE;
							#if defined(DEBUG_CTL)
							printf("\tPUSH ctl's ID number changed to %u.\r\n", subCtlId);
							#endif
							goto change;
						}
					}

					// Set the new value if different from current value
					if (((GUICTL_PUSH *)ctl)->Select != subCtlId)
					{
						((GUICTL_PUSH *)ctl)->Select = subCtlId;

						flags = GUIUPDATE_SUB_ID(subCtlId) | GUICFLAG_SEL_CHANGE;

						#if defined(DEBUG_CTL)
						printf("\tPUSH ctl's selection changed to button %u.\r\n", subCtlId);
						#endif
						goto change;
					}

					goto same;
				}
/*
				// App wants to set a new label?
				if (operation & GUICVALUE_NEW_LABEL)
				{
					register const char *	label;

					if (!(label = app->Shared.Buffer)) goto ret0;
					if (!ctl->CmdFunc) ctl->Label = label;
					ctl->Width = get_pushbtn_width(app, ctl, draw_btn_text(app, 0, ctl->Flags));
				}
*/
				goto refresh;
			}

			case GUI_CHECK_TYPE:
			{
				register unsigned char  oldsel;

				// Caller wants to toggle the CHECK subctl whose index=subCtlId?
				if (operation & GUICVALUE_TOGGLE_CHECK)
				{
					flags = GUIUPDATE_SUB_ID(subCtlId) | GUICFLAG_VALUE_CHANGE;
					oldsel = ((GUICTL_CHECK *)ctl)->SelectMask;
					oldsel ^= (1 << subCtlId);
					goto check1;
				}

				if (operation & GUICVALUE_NEW_VALUE)
				{
					oldsel = subCtlId; // A mask of bits
					flags = ((uint32_t)(oldsel ^ ((GUICTL_CHECK *)ctl)->SelectMask) << 16) | GUICFLAG_VALUE_CHANGE;
					if (((GUICTL_CHECK *)ctl)->SelectMask == oldsel) goto same;
check1:			((GUICTL_CHECK *)ctl)->SelectMask = oldsel;

					#if defined(DEBUG_CTL)
					printf("\tCHECK ctl's value changed.\r\n");
					#endif

					goto change;
				}

				goto refresh;
			}

			case GUI_RADIO_TYPE:
			{
				register unsigned char  oldsel;

				oldsel = ((GUICTL_RADIO *)ctl)->Select;
				if (oldsel != subCtlId)
				{
					#if defined(DEBUG_CTL)
					printf("\tRADIO ctl's value changed.\r\n");
					#endif
					flags = (GUIUPDATE_SUB_MASK((1 << subCtlId) | (1 << oldsel))) | GUICFLAG_VALUE_CHANGE;
					((GUICTL_RADIO *)ctl)->Select = subCtlId;
					goto change;
				}
same:
				#if defined(DEBUG_CTL)
				printf("\tIgnored because ctl is already set to desired value.\r\n");
				#endif
				return GUIERR_SAME_VALUE;
			}

			case GUI_ARROWS_TYPE:
			{
				if (operation & (GUICVALUE_NEW_VALUE|GUICVALUE_CTL_CLICK))
				{
					if (!(flags = ctlArrowsInit((GUICTL_ARROWS *)ctl, app->Shared.ArrowsValue))) goto same;

					#if defined(DEBUG_CTL)
					printf("\tARROWS ctl value changed to %s.\r\n", app->Shared.ArrowsValue);
					#endif
					goto change;
				}

				goto refresh;
			}

			case GUI_LIST_TYPE:
			{
				if (operation & GUICVALUE_LIST_INIT)
				{
					ctl->Flags |= GUICFLAG_LIST_INIT;
					flags = GUICFLAG_VALUE_CHANGE;

					// Let the app know that the new value is different from the old value
change: 			app->Shared.Command |= GUIMSG_TYPE_VALUE_CHANGE;

					// Mark the ctl (or specific subctls) for redraw. It won't actually be redrawn
					// until a subsequent call to GuiAppGetMsg encounters an XWindows Expose
updctl:			GUICTLUPDATE(app, app->Shared.Window, ctl, flags, "GuiCtlSetValue");
ret0:				return 0;
				}

				if (operation & GUICVALUE_CTL_CLICK)
					return listUserAction(app);
				goto refresh;
			}

			case GUI_DOC_TYPE:
			{
				if (operation & GUICVALUE_NEW_VALUE)
				{
					ctl->Flags |= GUICFLAG_VALUE_CHANGE;
					((GUICTL_DOC *)ctl)->TopLineNum = 0;
					if ((ctl->Flags & (GUICFLAG_X_EXPAND|GUICFLAG_Y_EXPAND)))
						resize_ctls(app, ctl);
				}
				if (operation & GUICVALUE_CTL_CLICK)
					return doc_handler(app);
				goto refresh;
			}

			case GUI_AREA_TYPE:
			{
				#if defined(DEBUG_CTL)
				printf("\tConsumed by AREA.\r\n");
				#endif
				if (operation & GUICVALUE_CTL_CLICK)
				{
					app->Shared.Command |= GUIMSG_TYPE_VALUE_CHANGE;
					goto ret0;
				}

				goto refresh;
			}

			case GUI_NUMPAD_TYPE:
			{
				if (operation & GUICVALUE_CTL_CLICK)
					return numpadOperation(app);
				goto refresh;
			}

			case GUI_EDIT_TYPE:
			{
				if (operation & GUICVALUE_EDIT_KEY)
					return insertEditboxKey(app);
				if (operation & (GUICVALUE_EDIT_SYNC|GUICVALUE_NEW_VALUE))
				{
					initCtlVals(app, ctl);
					if (operation & GUICVALUE_EDIT_SYNC) goto ret0;
				}
				if (operation & GUICVALUE_CTL_CLICK)
				{
					#if defined(DEBUG_CTL)
					printf("\tConsumed by EDIT.\r\n");
					#endif
					goto ret0;
				}

refresh:		flags = GUICFLAG_VALUE_CHANGE;
				goto updctl;
			}

#ifdef DEBUG_CTL
			default:
			{
				const char *   str;

				switch (ctl->Flags & GUICTL_ENUM_MASK)
				{
					case GUI_GROUPBOX_TYPE:
						str = "GROUPBOX";
						break;
					default:
						str = "UNKNOWN";
				}
				if (str) printf("\tNo effect upon a %s. Ignored.\r\n", str);
			}
#endif
		}
	}

	return GUIERR_BADCTLTYPE;
}

/******************* trim_spaces() *******************
 * Trims leading/trailing spaces from the nul-term

 * buffer, in-place.
 */

static void trim_spaces(register char *from)
{
	register char  *to;
	register char  *prev;

	prev = to = from;
	while (*from == ' ') ++from;
	while ((*to = *from++))
	{
		if (*to != ' ') prev = to;
		++to;
	}

	prev[1] = 0;
}

/******************* get_clipboard() *******************
 * Copies the XWindows clipboard to the currently selected
 * EDIT GUICTL.
 */

static void get_clipboard(register GUIAPPHANDLE app, register GUIWINHANDLE win)
{
	register Window      txwin;
	Atom                 type;
	int                  format;
	unsigned long        len, bytes_left;
	unsigned char *      data;
	Atom                 XA_CLIPBOARD;

	// XA_CLIPBOARD is not an internal atom defined in Xatom.h
	XA_CLIPBOARD = XInternAtom(app->XDisplay, "CLIPBOARD", 0);

	// Get the xwindow that owns the specified selection (XA_CLIPBOARD)
	txwin = XGetSelectionOwner(app->XDisplay, XA_CLIPBOARD);
	if (txwin)
	{
		register GUICTL_EDIT *     ctl;

		// Get data from XA_CLIPBOARD and put in XA_PRIMARY property
		XConvertSelection(app->XDisplay, XA_CLIPBOARD, XA_STRING, XA_PRIMARY, txwin, CurrentTime);
		XGetWindowProperty(app->XDisplay, txwin, XA_PRIMARY, 0, 10000000L, 0, XA_STRING, &type, &format, &len, &bytes_left, &data);

		//data will have the string
		ctl = (GUICTL_EDIT *)win->CurrentCtl;
		if (len >= ctl->MaxChars) len = ctl->MaxChars - 1;
		memcpy(ctl->Buffer, data, len);
		ctl->CursorPos = len;
		ctl->Buffer[len] = 0;

		XFree(data);
		XFlush(app->XDisplay);
	}
}

/******************* insertEditboxKey() *******************
 * Handles user key input for a GUI_EDIT_TYPE GUICTL.
 */

static int32_t insertEditboxKey(GUIAPPHANDLE app)
{
	GUIWINHANDLE            win;
	register GUICTL_EDIT *  ctl;
	register char  *        from;

	#if defined(DEBUG_CTL)
	printf("Consumed by EDIT control.\r\n");
	#endif

	win = app->Shared.Window;
	ctl = (GUICTL_EDIT *)app->Shared.SelectedCtl;

	from = &ctl->Buffer[ctl->CursorPos];
	switch (GuiMsgAction(app->Shared.Command))
	{
		case GUIMSG_ACTION_BACK:
		{
			if (from > ctl->Buffer)
			{
				--ctl->CursorPos;

				// If we're at the last char, just delete it
				if (!from[0])
					from[-1] = 0;
				else
				{
					register char  *to;

					to = from - 1;
					while ((*to++ = *from++));
				}

move_left:	if (ctl->StartCursorPos > ctl->CursorPos)
					ctl->StartCursorPos = ctl->CursorPos;
				goto redraw;
			}
ret:     return GUIERR_IGNORE;
		}

		case GUIMSG_ACTION_DEL:
		{
			register char  *end;

			if (!from[0]) goto ret;

			end = from + 1;
			while ((*from++ = *end++));
			goto redraw;
		}

		case GUIMSG_ACTION_HOME:
		{
			ctl->StartCursorPos = ctl->CursorPos = 0;
			goto redraw;
		}

		case GUIMSG_ACTION_END:
		{
			ctl->CursorPos += strlen(from);
			goto redraw;
		}

		case GUIMSG_ACTION_RIGHT:
		{
			if (!from[0]) goto ret;
			++ctl->CursorPos;
			goto redraw;
		}

		case GUIMSG_ACTION_LEFT:
		{
			if (!ctl->CursorPos) goto ret;
			--ctl->CursorPos;
			goto move_left;
		}

		default:
		{
			register uint16_t keycode;

			keycode = app->Shared.Key.Key;

			// Ctrl-V pastes the clipboard
			if ((app->Shared.Qualifiers & GUIMSG_FLAG_CTRL) && keycode == 'V')
			{
				get_clipboard(app, win);
				goto redraw;
			}
			from += strlen(from);
			if (keycode >= ' ' && keycode <= 0x7F && from < ctl->Buffer + ctl->MaxChars - 1)
			{
				// If numeric only, then allow '0' to '9', decimal point, and +/-
				if (!(ctl->Ctl.Flags & (GUICFLAG_NUMERIC|GUICFLAG_U_NUMERIC|GUICFLAG_INTEGER)) || (keycode >= '1' && keycode <= '9')) goto store;
				if (keycode == '.' && !(ctl->Ctl.Flags & GUICFLAG_INTEGER))
				{
					register const char  *to;

					to = &ctl->Buffer[0];
					do
					{
						if (*to == '.') goto ret;
					} while (*to++);
					goto store;
				}
				if (!ctl->CursorPos)
				{
					if (!(ctl->Ctl.Flags & GUICFLAG_U_NUMERIC) && keycode == '-') goto store;
				}
				else if (keycode == '0')
				{
store:         from[1] = 0;
					while (from-- > &ctl->Buffer[ctl->CursorPos]) from[1] = from[0];
					*(ctl->Buffer + ctl->CursorPos++) = app->Shared.Key.Keycap;
redraw:        GUICTLUPDATE(app, win, (GUICTL *)ctl, GUICFLAG_VALUE_CHANGE, "insertEditboxKey");
				}
				return 0;
			}
		}
	}

	return GUIERR_BADCMD;
}

/******************* GuiTextHash() ********************
 * Gets a 32-bit hash for the nul-term string.
 */

uint32_t GuiTextHash(const char * str)
{
	register uint32_t hash;
	register uint32_t len;

	hash = 0;
	while ((len = *str++))
	{
		hash += len;
		hash += (hash<<10);
		hash ^= (hash>>6);
	}
	hash += (hash<<3);
	hash ^= (hash>>11);
	hash += (hash<<15);

	return hash;
}



/*********** check_text_changed() **********
 * Tests if an EDIT ctl's text has been altered.
 * If so, its HAS_CHANGED flag is set. Otherwise,
 * cleared.
 *
 * RETURN: New hash value.
 *
 * NOTE: Does not change the GUICTL_EDIT->Hash.
 */

static uint32_t check_text_changed(register GUICTL_EDIT * ctl)
{
	register uint32_t    hash, ctlflags;

	ctlflags = (ctl->Ctl.Flags & ~GUICFLAG_HAS_CHANGED);

	if (ctlflags & GUICFLAG_TRIM_SPACES) trim_spaces(ctl->Buffer);

	// To check if the text is changed, we do a hash of the new contents and compare to
	// previous hash. Set the ctl's HAS_CHANGED flag accordingly
	hash = GuiTextHash(ctl->Buffer);
	if (ctl->Hash != hash) ctlflags |= GUICFLAG_HAS_CHANGED;
	ctl->Ctl.Flags = ctlflags;

	return hash;
}



/************** set_edit_done() *************
 * Sets up the GUIAPP to return a GUIMSG_TYPE_KEY_ON /
 * GUIMSG_ACTION_EDIT_DONE event to the app.
 *
 * If hash=0, also calcs the new hash.
 *
 * NOTE: Caller must resync the EDIT ctl if desired. (ie, save the
 * new hash from GUIAPP->EditHash to the GUICTL_EDIT->Hash
 * field if he wants to mark the ctl as "no longer changed".
 * Otherwise, the edit ctl remains in changed state. So if
 * the user presses ENTER, it will again be reported as
 * changed (even if the user didn't make any additional
 * changes to the text).
 */

static void set_edit_done(GUIAPPHANDLE app, register GUICTL_EDIT * ctl, register uint32_t hash)
{
	if (!hash) hash = check_text_changed(ctl);

	// Return GUIMSG_TYPE_VALUE_CHANGE if changed
	app->Shared.Command = (hash == ctl->Hash) ? GUIMSG_TYPE_KEY_ON|GUIMSG_ACTION_EDIT_DONE : GUIMSG_TYPE_KEY_ON|GUIMSG_ACTION_EDIT_DONE|GUIMSG_TYPE_VALUE_CHANGE;
	app->Shared.SelectedSubCtl = 0;
	app->Shared.SelectedCtl = (GUICTL *)ctl;
	app->Shared.EditHash = hash;
	app->Shared.Key.Keycap = 0x0D;
	app->Shared.Key.RawKey = XK_Return;
	app->Shared.Key.Key = GUIMSG_ACTION_RETURN;

	if (app->BlockingWin)
	{
		app->Shared.Window->InternalFlags |= GUIWFLAG_EDIT_DONE;
		ctl->Hash = hash;
	}
}

/***************** handleEditFocusLoss() ****************
 * Handles an EDIT ctl's REPORT_DONE flag. If set, the
 * app wants a EDIT_DONE action event generated when the user
 * appears to be done entering new (ie, changed) text. This
 * could happen due to several things:
 *
 * 1) The user presses Enter at the end of typing in his text.
 * 2) The user presses the TAB key to switch to another ctl.
 * 3) The user clicks the left mouse button upon another ctl to
 *    select it for input.
 *
 * We generate a EDIT_DONE action for the edit ctl in the above
 * 3 scenarios. In all 3 cases, we have to postpone whatever
 * event we may be currently processing. See the comments below
 * for details.
 */

static GUICTL * handleEditFocusLoss(GUIAPPHANDLE app, GUIWINHANDLE win)
{
	register GUICTL_EDIT * ctl;

	// Is there currently a selected ctl?
	if ((ctl = (GUICTL_EDIT *)win->CurrentCtl) &&

		// Is it an EDIT?
		(ctl->Ctl.Flags & (GUICFLAG_HIDE|GUICFLAG_NO_FOCUS|GUICTL_ENUM_MASK)) == GUI_EDIT_TYPE)
	{
		register uint32_t		hash;

		// Check if the text is changed
		hash = check_text_changed(ctl);

		// Does the app want REPORT_CHANGE? If so, and the EDIT's text has
		// been changed since its last report, then return an EDIT DONE action
		// to the app
		if ((ctl->Ctl.Flags & (GUICFLAG_REPORT_CHANGE|GUICFLAG_HAS_CHANGED)) == (GUICFLAG_REPORT_CHANGE|GUICFLAG_HAS_CHANGED))
		{
			// We need to postpone the processing of whatever event we're currently working
			// on, and interject an EDIT DONE event. But we also need to save an indication
			// that, upon the app's next call to GuiAppGetMsg(), we must resume processing
			// the postponed event.
			//
			// What we do is copy the event we're about to postpone, into GUIAPP->Postpone for
			// temporary storage. Then we substitute (and return to the app) a KEY_ON / EDIT_DONE
			// event for the EDIT. When the app again calls GuiAppGetMsg(), we notice that
			// postponed event there, and immediately resume processing it.

			// NOTE: PRESETDLG_SAVEBUF and POSTPONE structs are a union. So the preset dialogs can't
			// save the data in POSTPONE. That's ok. We'll just write our internal handlers to
			// expect to receive 2 evts simultaneously upon EDIT_DONE. There will be the new evt
			// filled in as per usual in the GUIAPP. But we'll set the window's GUIWFLAG_EDIT_DONE
			// flag, and automatically resync the EDIT ctl to detect the next change.

			// NOTE: FileDlg is the only preset dialog that uses EDIT and it doesn't specify
			// REPORT_ON_CHANGE (nor REPORT_ON_DONE). So we don't actually require this workaround
			// (at this time)
			if (app->BlockingWin)
			{
				win->InternalFlags |= GUIWFLAG_EDIT_DONE;
				ctl->Hash = hash;	// Resync
				ctl = 0;
			}
			else
			{
				if ((GUICTL *)ctl != app->Shared.SelectedCtl)
				{
					register uint32_t    op;

					// Temporarily save whatever data GuiAppGetMsg needs to later resume
					app->Postpone.Action = op = app->Shared.Command;
					app->Postpone.Window = win;
					app->Postpone.Ctl = app->Shared.SelectedCtl;
					app->Postpone.SubCtl = app->Shared.SelectedSubCtl;
					app->Postpone.Qualifiers = app->Shared.Qualifiers;

					if (op & (GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_GRAB))
					{
						app->Postpone.Mouse.X = app->Shared.Mouse.X;
						app->Postpone.Mouse.Y = app->Shared.Mouse.Y;
						app->Postpone.Mouse.AbsX = app->Shared.Mouse.AbsX;
						app->Postpone.Mouse.AbsY = app->Shared.Mouse.AbsY;
					}
					else if (!(op & (GUIMSG_TYPE_FOCUS_ON|GUIMSG_TYPE_SUBFOCUS_ON)))
					{
						app->Postpone.Key.Key = app->Shared.Key.Key;
						app->Postpone.Key.RawKey = app->Shared.Key.RawKey;
						app->Postpone.Key.Keycap = app->Shared.Key.Keycap;
					}

					// Let GuiAppGetMsg() know that it needs to process this new evt
					// the next time it is called by the app. But first, the app needs
					// to handle an EDIT whose text the user changed
					app->InternalAppFlags |= GUIAPP_POSTPONED_EDIT;
				}

				// Swap in the EDIT ctl's fake DONE action
				set_edit_done(app, ctl, hash);
			}

			// Set the EDIT's draw flag
			ctl->Ctl.Flags |= GUICFLAG_VALUE_CHANGE;
			SUBMIT_UPDATE(app, win, GUIWFLAG_DRAW_CTLS, "handleEditFocusLoss");

			return (GUICTL *)ctl;
		}
	}

	// Tell caller to proceed with what he was doing. No EDIT DONE needed here
	return 0;
}


/*********************** GuiWinSignal() *******************
 * Called by secondary threads to signal main (GUI) thread.
 */

#ifdef DEBUG_GUIWINSIGNAL
void * GuiWinSignal(GUIAPPHANDLE app, void * sigHandle, uint32_t bits, const char * name)
#else
void * GuiWinSignal(GUIAPPHANDLE app, void * sigHandle, uint32_t bits)
#endif
{
	// If bits == 0, caller wants to obtain or release a signal handle
	if (bits)
	{
		// Wake up GuiAppGetMsg using a poll event instead of sending an
		// XWindows message. Faster. But not supported by LV2 plugins
		if (!(app->AppOptions & GUIAPP_OPT_PLUGIN))
		{
			uint64_t						data;
			register unsigned char	threadId;

#ifdef DEBUG_GUIWINSIGNAL
			printf("0x%08x from %s\r\n", bits, name);
#endif

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
			threadId = (unsigned char)sigHandle;
#pragma GCC diagnostic pop
			data = 0;
			if ((bits & app->ThreadSignal) != bits)
			{
				data = 1;
				app->ThreadSignal |= bits;
			}
			__atomic_and_fetch(&app->Lock, ~threadId, __ATOMIC_RELAXED);
			if (data) write(app->EventQueue, (uint64_t *)&data, sizeof(uint64_t));
		}
		else
		{
			XClientMessageEvent  xevent;

			// Signal main thread by sending it a
			// ClientMessage with 1000 as the message_type, and
			// the first data long == bits
			xevent.type = ClientMessage;
			xevent.message_type = 1000;
			xevent.window = app->MainWin.BaseWindow;
			xevent.format = 32;
			xevent.data.l[0] = bits;
			XSendEvent(sigHandle, xevent.window, 0, 0, (XEvent *)&xevent);
		}
	}
	else
	{
		if (app->AppOptions & GUIAPP_OPT_PLUGIN)
		{
			if (sigHandle)
				XCloseDisplay(sigHandle);
			else
				sigHandle = XOpenDisplay(0);
		}
		else
		{
			register unsigned char	sig;

			if (sigHandle)
			{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
				sig = (unsigned char)sigHandle;
#pragma GCC diagnostic pop
				app->UsedSignals &= ~sig;
			}
			else
			{
				sig = 0x01;
				do
				{
					if (!(app->UsedSignals & sig))
					{
						app->UsedSignals |= sig;
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
						return (void *)sig;
#pragma GCC diagnostic pop
					}
					sig <<= 1;
				} while (sig);
			}
		}
	}

	return sigHandle;
}
