#ifndef BUTT_H
#define BUTT_H

//#define DEBUG_GUIWINSIGNAL

#ifdef WIN32
#include "windows.h"
#ifndef uint32_t
typedef uint32_t DWORD
typedef uint16_t unsigned short
#endif
#else
#include <sys/param.h>
#include <stdint.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#ifndef I_AM_A_BUTT
// Fundamental structs that keep track of all resources for a given app
typedef struct GUIAPP * GUIAPPHANDLE;
typedef void * GUIWINHANDLE;
#endif

typedef int32_t GUICMDFUNC(void *, GUIAPPHANDLE);

#pragma pack(1)
typedef struct {
	uint16_t X, Y;
} GUIPOINT;

typedef struct {
	union {
	uint16_t X;
	uint16_t Left;
	};
	union {
	uint16_t Y;
	uint16_t Top;
	};
	union {
	uint16_t Width;
	uint16_t Right;
	};
	union {
	uint16_t Height;
	uint16_t Bottom;
	};
} GUIBOX;

typedef struct {
	GUIBOX 	Box;
	uint16_t ItemIndex;
	uint16_t XPos;
	uint16_t YPos;
	union {
	uint16_t Widest;
	uint16_t	NumOfCols;
	};
} GUIAREA;

typedef struct {
	uint16_t       CurrItemNum, TempItemNum, TopItemNum, NumOfItems, NumOfItemsInView, ColumnWidth, LineHeight;
} GUILIST;

typedef struct GUILIST_LINK2 {
	struct GUILIST_LINK2 *	Next;
	char							String[1];
} GUILIST_LINK;

// ========================= GUI Controls ==========================
// GUICTL Type
#define GUI_PUSH_TYPE        0
#define GUI_CHECK_TYPE       1
#define GUI_RADIO_TYPE       2
#define GUI_ARROWS_TYPE      3
#define GUI_EDIT_TYPE        4
#define GUI_LIST_TYPE        5
#define GUI_DOC_TYPE         6
#define GUI_AREA_TYPE        7
#define GUI_GROUPBOX_TYPE    8
#define GUI_NUMPAD_TYPE      9
#define GUICTL_ENUM_MASK   0x0F

// =================== PUSH
// NOTE: Ctl's text is limited to 1 or 2 lines of text. If GUICFLAG_SHORT, then only 1 line
#define GUICFLAG_LEFTTEXT			0x80000000     // Text oriented to the left
#define GUICFLAG_RIGHTTEXT			0x40000000     // Text oriented to the right
#define GUICFLAG_WRAPPED			0x00000000     // Text centered, and word-wrapped. Only if not LEFTTEXT nor RIGHTTEXT
#define GUICFLAG_VERTICAL			0x20000000     // Buttons are arranged vertically instead of horizontal
#define GUICFLAG_ON_ONLY			0x10000000     // Generates a MOUSE_ON event when user pushes the button, and a MOUSE_OFF when user releases.
																// No GRAB events (Overrides all GRAB flags). Without ON_ONLY, there is no event when user
																// presses, and one MOUSE_ON when released
#define GUICFLAG_GRABABLE			0x08000000		// The button can be grabbed. While grabbed it fires off a continuous stream of clicks until user
																// releases
#define GUICFLAG_WANT_GRAB			0x04000000 		// GRAB continue events are reported as GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_GRAB while user
																// is grabbing the ctl, instead of GUIMSG_TYPE_GRAB
#define GUICFLAG_GRAB_QUIET		0x02000000		// GRAB continue events aren't reported. Instead, one GUIMSG_TYPE_MOUSE_ON happens when user
																// pushes button, and one GUIMSG_TYPE_MOUSE_OFF happens when user releases button
#define GUICFLAG_GRAB_EXPLICIT	0x01000000
#define GUICFLAG_NOSTRINGS			0x00800000     // GUICTL_ARROW->Value is a literal numeric value, versus an index into Label[]

// =================== RADIO
// GUICFLAG_VERTICAL					0x20000000

// =================== CHECK
// GUICFLAG_VERTICAL					0x20000000
#define GUICFLAG_OFF_AS_ON			0x10000000     // Shows a check when "off", and no check when "on" (inverse logic displayed)

// =================== ARROWS
#define GUICFLAG_UP_ARROW			0x80000000		// Up arrow visible and functional
#define GUICFLAG_DOWN_ARROW		0x40000000		// Down arrow visible and functional
//	Reserved								0x08000000
// GUICFLAG_WANT_GRAB				0x04000000
// GUICFLAG_GRAB_QUIET				0x02000000
// GUICFLAG_GRAB_EXPLICIT			0x01000000
// GUICFLAG_NOSTRINGS				0x00800000     // GUICTL_ARROW->Value is a literal numeric value, versus an index into Label[]
// GUICFLAG_NO_AUTO_ERASE			0x00400000

// =================== LIST
// GUICFLAG_UP_ARROW					0x80000000
// GUICFLAG_DOWN_ARROW				0x40000000
#define GUICFLAG_X_EXPAND			0x20000000  // Set if ctl's width grows
#define GUICFLAG_Y_EXPAND			0x10000000  // Set if ctl's height grows
#define GUICFLAG_AUTO_EXPAND		0x08000000
#define GUICFLAG_ARROW_UPDATE		0x04000000	// Scroll arrows need to be redrawn
#define GUICFLAG_OK_BTN_CLICK		0x02000000	// Double-clicking an item reports as a ACTION_CLICK on the OK preset btn
															// (instead of ACTION_LIST_DONE)
#define GUICFLAG_LIST_INIT			0x01000000	// Initialize the list. Automatically cleared after list is initialized

// =================== DOC
// GUICFLAG_UP_ARROW					0x80000000
// GUICFLAG_DOWN_ARROW				0x40000000
// GUICFLAG_X_EXPAND					0x20000000
// GUICFLAG_Y_EXPAND					0x10000000
// GUICFLAG_AUTO_EXPAND				0x08000000
// GUICFLAG_ARROW_UPDATE			0x04000000
#define GUICFLAG_ALLOCATED       0x01000000  // Set by lib when GUICTL_DOC->Text is loaded by GuiHelpShow()
#define GUICFLAG_REPORTDOC			0x00800000	// Reports events to app

// =================== AREA
// GUICFLAG_UP_ARROW					0x80000000
// GUICFLAG_DOWN_ARROW				0x40000000
// GUICFLAG_X_EXPAND					0x20000000
// GUICFLAG_Y_EXPAND					0x10000000
// GUICFLAG_AUTO_EXPAND				0x08000000
// GUICFLAG_ARROW_UPDATE			0x04000000
#define GUICFLAG_HAS_ARROWS		0x02000000
#define GUICFLAG_APPUSE_AREA1		0x01000000	// May be used by app for any purpose
#define GUICFLAG_APPUSE_AREA2		0x00800000	// May be used by app for any purpose
#define GUICFLAG_NO_AUTO_ERASE	0x00400000	// Don't automatically blank out the background

// =================== EDIT
// GUICFLAG_LEFTTEXT					0x80000000	//  Label is left-aligned
// GUICFLAG_RIGHTTEXT				0x40000000
// GUICFLAG_WRAPPED					0x00000000
// GUICFLAG_X_EXPAND					0x20000000
#define GUICFLAG_NUMERIC			0x10000000
#define GUICFLAG_U_NUMERIC			0x08000000
#define GUICFLAG_INTEGER			0x04000000
#define GUICFLAG_TRIM_SPACES		0x02000000
#define GUICFLAG_HAS_CHANGED		0x01000000
#define GUICFLAG_REPORT_CHANGE	0x00800000
#define GUICFLAG_REPORT_DONE		0x00400000  // GuiAppGetMsg reports GUIMSG_TYPE_KEY_ON | ACTION_EDIT_DONE when user presses Enter

// =================== GROUPBOX
#define GUICFLAG_INVISIBLE  		0x80000000	// The groupbox's box frame and label are not drawn, but the ctls inside it are
															// displayed. Note: GUICFLAG_HIDE hides both the frame/label and the ctls
#define GUICFLAG_OVERLAY			0x40000000
// GUICFLAG_X_EXPAND					0x20000000
// GUICFLAG_Y_EXPAND					0x10000000
// GUICFLAG_AUTO_EXPAND				0x08000000
// GUICFLAG_ARROW_UPDATE			0x04000000
#define GUICFLAG_GROUP_RESERVED1	0x02000000
#define GUICFLAG_GROUP_USER1		0x01000000
#define GUICFLAG_GROUP_USER2		0x00800000
// GUICFLAG_NO_AUTO_ERASE			0x00400000

// =================== NUMPAD
// 0x80000000 same as GROUPBOX
#define GUICFLAG_NUMPAD_INPUT		0x40000000
#define GUICFLAG_NUMPAD_CANCEL	0x20000000 // Shows the Cancel button on the numeric pad
#define GUICFLAG_NUMPAD_ENTRY		0x10000000  // Set only by gui lib
// GUICFLAG_WANT_GRAB				0x04000000
// GUICFLAG_GRAB_QUIET				0x02000000
// GUICFLAG_GRAB_EXPLICIT			0x01000000

// For all ctls
#define GUICFLAG_NOPADDING		0x00000010  // Min X (horizontal) spacing between preceding ctl
#define GUICFLAG_SMALLTEXT		0x00000020  // Smaller font size used. PUSH/LABEL/ARROW are single (versus 2) line height. Label can't contain '\n'.
#define GUICFLAG_NO_FOCUS		0x00000040  // Ctl is displayed, but user can't interact with it
#define GUICFLAG_HIDE			0x00000080  // The ctl isn't displayed nor accessible to the user
#define GUICFLAG_VALUE_CHANGE	0x00000100  // A change only to the ctl's color of the active part
#define GUICFLAG_SEL_CHANGE	0x00000200  // A change that requires redrawing only the active part of the ctl, including erasing old contents
#define GUICFLAG_RESERVED		0x00000400  // Private use by the lib only
#define GUICFLAG_RESERVED2		0x00000800  // Private use by the lib only
#define GUICFLAG_NO_HIGHLIGHT	0x00001000	// Don't visually indicate when this ctl has the focus
#define GUICFLAG_DBLCLICK     0x00002000  // Ctl will generate GUIMSG_TYPE_MOUSE_DBLCLICK events when user double-clicks a mouse btn on it
#define GUICFLAG_CMD_FUNC		0x00004000  // App supplies a function that returns info for this ctl
#define GUICFLAG_SILENT			0x00008000	// Ctl doesn't generate any events, but is otherwise functional to the enduser
#define GUICFLAG_LABELBOX		0x00010000  // GROUPBOX automatically drawn around the group of btns
#define GUICFLAG_CENTER_ON		0x00020000	// First ctl of a centered group
#define GUICFLAG_CENTER_OFF	0x00040000	// Last ctl of a centered group
#define GUICFLAG_APPUSE_1		0x00080000	// May be used by app for any purpose
#define GUICFLAG_APPUSE_2		0x00100000	// May be used by app for any purpose
#define GUICFLAG_APPUSE_3		0x00200000	// May be used by app for any purpose

#define GUICTL_ALIGN			0x8000

// Info about one control in a window.
typedef struct _GUICTL {
	// A mask of GUICFLAG_xxx flag values. Low NIBBLE is GUI_xxx
	uint32_t				Flags;

	// For app's use. Should #define GUICTLDATATYPE before #including BUTT.h
	// to be some data type, such as:
	//
	// #define GUICTLDATATYPE struct MYSTRUCT;
	// #include "BUTT.h"
	union {
#ifdef GUICTLDATATYPE
	GUICTLDATATYPE *  AppData;
#endif
	const void *		Ptr;
	uint32_t				PresetUpdateMask;
	};

	// ID number for AlignIdX/AlignIdY/AlignIdWidth/AlignHeight match or finding ctls by ID
	unsigned char		IdNumber;

	// Low nibble is color for background, High nibble is text color
	union {
	unsigned char		Color;
	unsigned char		NumpadBtn;
	};

	union {
	uint16_t				X;
	int16_t				XOffset;    // not valid after GuiCtlScale
	uint16_t				AlignIdX;   // not valid after GuiCtlScale
	};
	union {
	uint16_t				Y;
	int16_t				LineNum;    // not valid after GuiCtlScale
	uint16_t				AlignIdY;   // not valid after GuiCtlScale
	};
	// Complete (outer) area of ctl
	union {
	uint16_t				Width;
	int16_t				XSpan;         // not valid after GuiCtlScale
	uint16_t				AlignIdWidth;  // not valid after GuiCtlScale
	};
	union {
	uint16_t				Height;
	int16_t				YSpan;			// not valid after GuiCtlScale
	uint16_t				AlignIdHeight; // not valid after GuiCtlScale
	};

	// Points to next ctl, or 0 if no more
	union {
	struct _GUICTL *	Next;
	uint32_t				PresetMask;
	};

	union {
	GUILIST_LINK *		ListLink;
	const char *		Label;
	const char *		Text;
	const char *		PresetStrs;

	GUICMDFUNC *		CmdFunc;
	};
} GUICTL;

typedef struct _GUICTL_PUSH {
	GUICTL			Ctl;

	// # of btns (labels)
	unsigned char	NumOfLabels;

	// Bitmask of which buttons (of 8) need to be redrawn
	unsigned char	UpdateMask;

	// Index of the button last selected
	unsigned char	Select;
} GUICTL_PUSH;

typedef struct _GUICTL_CHECK {
	GUICTL			Ctl;
	unsigned char	NumOfLabels;
	unsigned char	UpdateMask;
	unsigned char	SelectMask;		// Bitmask of which btns are checked
} GUICTL_CHECK;

typedef struct _GUICTL_RADIO {
	GUICTL			Ctl;
	unsigned char	NumOfLabels;
	unsigned char	UpdateMask;
	unsigned char	Select;	// Btn currently selected, where 0 is first btn, 1 = second, 2 = third, etc
} GUICTL_RADIO;

typedef struct {
	GUICTL				Ctl;
	char *            Buffer;			// Ptr to mem where user-entered text stored
	uint32_t          Hash;				// Set by lib
	uint16_t				LabelWidth;		// Set by lib
	unsigned char     MaxChars;		// Max chars that can be entered into text box
	unsigned char     CursorPos;		// 0-based cursor pos
	unsigned char		StartCursorPos;
	unsigned char		Unused;

} GUICTL_EDIT;

typedef struct {
	int32_t  Low;
	int32_t  High;
} GUICTL_MINMAX;

typedef struct {
	GUICTL_MINMAX  Range;
	int32_t        Value;
} GUINUMPAD;

typedef struct _GUICTL_ARROWS {
	GUICTL         Ctl;

	const char *   Heading;

	uint32_t       Value;
	GUICTL_MINMAX  Range;
} GUICTL_ARROWS;

typedef struct _GUICTL_AREA {
	GUICTL         Ctl;
} GUICTL_AREA;

typedef struct _GUICTL_LIST {
	GUICTL         Ctl;
	GUILIST        List;
} GUICTL_LIST;

typedef struct _GUICTL_DOC {
	GUICTL         Ctl;
	uint16_t       TopLineNum, VisibleLines;
} GUICTL_DOC;

typedef struct {
	GUICTL         Ctl;
	GUINUMPAD *    Numpad;
} GUICTL_NUMPAD;

typedef struct {
	GUICTL         Ctl;
	GUICTL *       Child;
} GUICTL_GROUPBOX;

#define GUI_DEF_PUSH_CMD(name,cmdfunc) GUICTL_PUSH name = {.Ctl.CmdFunc=cmdfunc, .Ctl.Flags=GUI_PUSH_TYPE|GUICFLAG_CMD_FUNC|
#define GUI_DEF_PUSH(name,items) GUICTL_PUSH name = {.Ctl.Label=items, .Ctl.Flags=GUI_PUSH_TYPE|
#define GUI_DEF_CHECK_CMD(name,cmdfunc) GUICTL_CHECK name = {.Ctl.CmdFunc=cmdfunc, .Ctl.Flags=GUI_CHECK_TYPE|GUICFLAG_CMD_FUNC|
#define GUI_DEF_CHECK(name,items) GUICTL_CHECK name = {.Ctl.Label=items, .Ctl.Flags=GUI_CHECK_TYPE|
#define GUI_DEF_RADIO_CMD(name,cmdfunc) GUICTL_RADIO name = {.Ctl.CmdFunc=cmdfunc, .Ctl.Flags=GUI_RADIO_TYPE|GUICFLAG_CMD_FUNC|
#define GUI_DEF_RADIO(name,items) GUICTL_RADIO name = {.Ctl.Label=items, .Ctl.Flags=GUI_RADIO_TYPE|
#define GUI_DEF_LABEL_CMD(name,cmdfunc) GUICTL_PUSH name = {.Ctl.CmdFunc=cmdfunc, .Ctl.Flags=GUI_PUSH_TYPE|GUICFLAG_CMD_FUNC|
#define GUI_DEF_LABEL(name,label) GUICTL_PUSH name = {.Ctl.Label=label, .Ctl.Flags=GUI_PUSH_TYPE|GUICFLAG_NO_FOCUS|
#define GUI_DEF_ARROWS_CMD(name,cmdfunc,heading) GUICTL_ARROWS name = {.Heading=heading, .Ctl.CmdFunc=cmdfunc, .Ctl.Flags=GUI_ARROWS_TYPE|GUICFLAG_CMD_FUNC|
#define GUI_DEF_ARROWS(name,items,heading) GUICTL_ARROWS name = {.Heading=heading, .Ctl.Label=items, .Ctl.Flags=GUI_ARROWS_TYPE|
#define GUI_DEF_ARROWS_NUM(name,lowRange,highRange,heading) GUICTL_ARROWS name = {.Heading=heading, .Range.Low=lowRange, .Range.High=highRange, .Ctl.Flags=GUI_ARROWS_TYPE|GUICFLAG_NOSTRINGS|

#define GUI_DEF_EDIT_CMD(name,cmdfunc,buffer) GUICTL_EDIT name = {.Ctl.CmdFunc=cmdfunc, .Buffer=buffer, .Ctl.Flags=GUI_EDIT_TYPE|
#define GUI_DEF_EDIT(name,label,buffer) GUICTL_EDIT name = {.Ctl.Label=label, .Buffer=buffer, .Ctl.Flags=GUI_EDIT_TYPE|
#define GUI_DEF_LIST(name,drawfunc) GUICTL_LIST name = {.Ctl.CmdFunc=drawfunc, .Ctl.Flags=GUI_LIST_TYPE|GUICFLAG_CMD_FUNC|
#define GUI_DEF_AREA(name,drawfunc) GUICTL_AREA name = {.Ctl.CmdFunc=drawfunc, .Ctl.Flags=GUI_AREA_TYPE|GUICFLAG_CMD_FUNC|
#define GUI_DEF_DOC(name,text) GUICTL_DOC name = {.Ctl.Text=text, .Ctl.Flags=GUI_DOC_TYPE|
#define GUI_DEF_GROUPBOX(name,label,child) GUICTL_GROUPBOX name = {.Ctl.Label=label, .Child=&child.Ctl, .Ctl.Flags=GUI_GROUPBOX_TYPE|
#define GUI_NEXT_CTL(name) .Ctl.Next=&name.Ctl};
#define GUI_NO_NEXT_CTL() };

#define GuiCtlType(ctl)             (((GUICTL *)ctl)->Flags & GUICTL_ENUM_MASK)
#define GuiCtlTypeF(flags)          (flags & GUICTL_ENUM_MASK)
#define GuiCtlTypeIs(ctl, type)     (GuiCtlType(ctl) == type) // type = GUI_PUSH_TYPE, GUI_LIST_TYPE, etc
#define GuiCtlTypeIsF(flags, type)  (GuiCtlTypeF(flags) == type)
#define GuiCtlTypeIsNot(ctl, type)     (GuiCtlType(ctl) != type)
#define GuiCtlTypeIsNotF(flags, type)  (GuiCtlTypeF(flags) != type)
#define GuiCtlIsVisible(ctl)        (!(((GUICTL *)ctl)->Flags & GUICFLAG_HIDE))
#define GuiCtlIsVisibleF(flags)     (!(flags & GUICFLAG_HIDE))
#define GuiCtlHasNumOfLabels(ctl)   (GuiCtlType(ctl) <= GUI_RADIO_TYPE)
#define GuiCtlHasNumOfLabelsF(flags) (GuiCtlTypeF(flags) <= GUI_RADIO_TYPE)
#define GuiCtlIsNumpad(ctl)         (GuiCtlType(ctl) == GUI_NUMPAD_TYPE)
#define GuiCtlIsNumpadF(flags)      (GuiCtlTypeF(flags) == GUI_NUMPAD_TYPE)
#define GuiCtlIsGroup(ctl)          (GuiCtlType(ctl) == GUI_GROUPBOX_TYPE)
#define GuiCtlIsGroupF(flags)       (GuiCtlTypeF(flags) == GUI_GROUPBOX_TYPE)
#define GuiCtlIsActiveEdit(ctl)     ((((GUICTL *)ctl)->Flags & (GUICFLAG_HIDE|GUICFLAG_NO_FOCUS|GUICTL_ENUM_MASK)) == GUI_EDIT_TYPE)

//=========== Passed to app's CmdFunc() in GUIAPP->Command ==========

#define GUICMD_GET_LABEL			0x00000001 // App passed String # in GUIAPP->SelectedSubCtl, and returns str in GUIAPP->Buffer
#define GUICMD_GET_STR_WIDTH		0x00000002 // App passed String # in GUIAPP->SelectedSubCtl, and returns str in GUIAPP->Buffer
														  // or length in GUIAPP->LongestWidth
#define GUICMD_GET_STR				0x00000004 // App passed String # in GUIAPP->SelectedSubCtl, and returns str in GUIAPP->Buffer

#define GUICMD_GET_COLOR			0x00000008 // App passed String # in GUIAPP->SelectedSubCtl, and sets GUICTL->Color
#define GUICMD_GET_OPTIONS			0x00000010 // App passed String # in GUIAPP->SelectedSubCtl

#define GUICMD_GET_STR_COUNT		0x00000020 // App returns number of strings in GUIAPP->StrCount
#define GUICMD_DRAW					0x00000040
#define GUICMD_RESIZE				0x00000080

#define GUICMD_GET_MIN_WIDTH		0x00000100	// App passed Ctl in GUIAPP->SelectedCtl, and sets GUICTL->Width
#define GUICMD_GET_MIN_HEIGHT		0x00000200	// App passed Ctl in GUIAPP->SelectedCtl, and sets GUICTL->Height

#define GUICMD_FILTER_STR			0x00000400

// ============================
// Preset buttons

#define GUIBTN_CANCEL   0
#define GUIBTN_NO       1
#define GUIBTN_YES      2
#define GUIBTN_OK       3
#define GUIBTN_SAVE     4
#define GUIBTN_LOAD     5
#define GUIBTN_HELP     6
#define GUIBTN_NEW      7
#define GUIBTN_DEL      8
#define GUIBTN_COPY     9
#define GUIBTN_ABORT    10
#define GUIBTN_IGNORE   11
#define GUIBTN_RETRY    12
#define GUIBTN_SKIP     13
#define GUIBTN_BACK     14
#define GUIBTN_NEXT     15
#define GUIBTN_NEW_FOLDER 16
#define GUIBTN_APP1     17
// Values GUIBTN_APP1 to GUIBTN_APP1 + 15 are for an app to use in conjunction with custom preset labels

// GUIAPP->BtnNum for GuiNumpadShow()
#define GUINUM_RESULT  	124
#define GUINUM_CLEAR    125
#define GUINUM_CANCEL   126

#define GUIBTN_CANCEL_SHOW (0x00000001 << GUIBTN_CANCEL)
#define GUIBTN_NO_SHOW     (0x00000001 << GUIBTN_NO)
#define GUIBTN_YES_SHOW    (0x00000001 << GUIBTN_YES)
#define GUIBTN_OK_SHOW     (0x00000001 << GUIBTN_OK)
#define GUIBTN_SAVE_SHOW   (0x00000001 << GUIBTN_SAVE)
#define GUIBTN_LOAD_SHOW   (0x00000001 << GUIBTN_LOAD)
#define GUIBTN_HELP_SHOW   (0x00000001 << GUIBTN_HELP)
#define GUIBTN_NEW_SHOW    (0x00000001 << GUIBTN_NEW)
#define GUIBTN_DEL_SHOW    (0x00000001 << GUIBTN_DEL)
#define GUIBTN_COPY_SHOW   (0x00000001 << GUIBTN_COPY)
#define GUIBTN_ABORT_SHOW  (0x00000001 << GUIBTN_ABORT)
#define GUIBTN_IGNORE_SHOW (0x00000001 << GUIBTN_IGNORE)
#define GUIBTN_RETRY_SHOW  (0x00000001 << GUIBTN_RETRY)
#define GUIBTN_SKIP_SHOW   (0x00000001 << GUIBTN_SKIP)
#define GUIBTN_BACK_SHOW   (0x00000001 << GUIBTN_BACK)
#define GUIBTN_NEXT_SHOW   (0x00000001 << GUIBTN_NEXT)
#define GUIBTN_NEW_FOLDER_SHOW    (0x00000001 << GUIBTN_NEW_FOLDER)
#define GUIBTN_SHOW(a)     (0x00000001 << (a))

// ========================================
// Windows Options (Set via GuiWinSetValue() GUI_WIN_SET_OPTIONS)
// ---------------------

// For app's use. Any purpose
#define GUIWIN_OPT_USER2					0x20000000
#define GUIWIN_OPT_USER1					0x10000000

// Report non-critical errors. By default, they are ignored
#define GUIWIN_OPT_REPORT_ERRORS			0x04000000

// If set, indicates the app will do some custom drawing (other than in an area GUICTL)
#define GUIWIN_OPT_CUSTOM_DRAWING		0x02000000

// Pressing F1, or clicking the Help preset btn, reports GUIAPP->Command of GUIMSG_TYPE_SERVICE | GUIMSG_ACTION_SHOW_HELP
#define GUIWIN_OPT_SHOW_HELP				0x01000000

//#define GUI_WIN_HAS_SIZEABLE				0x00800000
//#define GUI_WIN_HAS_CENTERED				0x00400000

// ======= Mouse related ==========
// Double-click (GUIMSG_TYPE_MOUSE_DBLCLICK) events are reported for background double clicks. Otherwise all clicks are single
#define GUIWIN_OPT_BACKGROUND_DBLCLICK	0x00200000

// By default, when a mouse button is released, that event is not reported. Setting the WANT_MOUSEUP option changes this behavior so that
// a button release generates a GUIMSG_TYPE_MOUSE_OFF event
#define GUIWIN_OPT_WANT_MOUSEUP			0x00100000

// If set, then GUIAPP->SelectedCtl is set to the ctl that the mouse is actually released over. Otherwise, SelectedCtl
// is the same as the ctl that the mouse was clicked upon. Ignored if GUIWIN_OPT_WANT_MOUSEUP not also specified, or GUIWIN_OPT_RAW_MOUSE is set.
#define GUIWIN_OPT_MOUSEUP_REPORT_CTL	0x00080000

// By default, only events from the left mouse button are reported. Setting the ALL_MOUSEBTN option changes this behavior so that all available
// buttons generate events
#define GUIWIN_OPT_ALL_MOUSEBTN			0x00040000

// Raw mouse with no extra processing. Only the following set: GUIAPP Command, Window, and Qualifiers, as well as GUIMOUSE's ButtonNum, X, and Y.
#define GUIWIN_OPT_RAW_MOUSE				0x00020000

// By default, background clicks (on an empty area of the window -- not on a control) aren't reported. Setting BACKGROUND_CLICK changes this
#define GUIWIN_OPT_BACKGROUND_CLICK		0x00010000

// ======= Key related ==========

// Arrow up/down, Page up/down. ESC keys get processed by the first DOC ctl found.
#define GUIWIN_OPT_DOC_KEYS				0x00002000

// The numeric keys always enter a value in any GUINUMPAD ctl. Enter key finalizes the value. ESC cancels
#define GUIWIN_OPT_NUMPAD_KEYS			0x00001000

// The ESC key produces a GUIMSG_TYPE_MOUSE_ON (and GUIMSG_TYPE_PRESET) event with GUIMSG_ACTION_CLICK action. The selected button
// (GUIAPP->SelectedCtl) is a preset GUICTL with IdNumber=GUIBTN_CANCEL
#define GUIWIN_OPT_ESC_KEY_CANCEL		0x00000800

// By default, key release events are not reported. Setting WANT_KEYUP changes this so when key is released,
// GUIAPP->Command is GUIMSG_TYPE_KEY_OFF
#define GUIWIN_OPT_WANT_KEYUP				0x00000400

// If no ctl has the focus (is selected) when a key is pressed/released, then you do not receive that event.
// GUIWIN_OPT_BACKGROUND_KEY changes this behavior so that you receive a GUIMSG_TYPE_KEY_ON (or GUIMSG_TYPE_KEY_OFF if GUIWIN_OPT_WANT_KEYUP
// is set for your window) even when no control is selected. In this case GUIAPP->SelectedCtl will be 0.
#define GUIWIN_OPT_BACKGROUND_KEY		0x00000200

// The space bar adopts the behavior of the Enter key
#define GUIWIN_OPT_SPACE_AS_ENTER		0x00000100

// Translates virtual to keycap, and sets GUIKEY->Keycap and Name[] fields
#define GUIWIN_OPT_KEYCAP					0x00000080

// RAW_KEY bypasses all the key options below
#define GUIWIN_OPT_RAW_KEY					0x00000040

// Pressing SHIFT+TAB changes the focus to the next panel bar item. GUIAPP->Command is GUIMSG_TYPE_FOCUS | ACTION_FOCUS_PANEL.
#define GUIWIN_OPT_TAB_NEXT_PANEL		0x00000010

// Pressing TAB changes the focus to the next ctl. GUIAPP->Command is GUIMSG_TYPE_FOCUS | ACTION_FOCUS_KEY.
#define GUIWIN_OPT_TAB_NEXT_CTL			0x00000008

// Holding Shift and pressing enter is treated like a mouse click on the currently selected panel bar item. GUIAPP->Command is
// GUIMSG_TYPE_PANEL | ACTION_PANEL_SELECT
#define GUIWIN_OPT_ENTER_AS_PANEL		0x00000004

// Pressing Enter key is treated like a double mouse click upon the currently selected ctl. GUIAPP->Command is
// GUIMSG_TYPE_MOUSE_ON | ACTION_CLICK (instead of GUIMSG_TYPE_KEY_ON | ACTION_RETURN). The exception is
// for an EDIT ctl with GUICFLAG_REPORT_DONE set. This always returns GUIMSG_TYPE_KEY_ON | ACTION_RETURN
#define GUIWIN_OPT_ENTER_AS_CLICK		0x00000002

// Arrow up/down, Page up/down. ESC, and Enter keys get processed by the first LIST ctl found.
#define GUIWIN_OPT_LIST_KEY_FOCUS		0x00000001

// ================================================
// GUIAPP->Command "type of event" (several can be set simultaneously)

/* ---------- Mouse events -----------
An event caused by the user pressing down (ie, clicking) a mouse button is reported as a GUIMSG_TYPE_MOUSE_ON type of event.
If the user doubleclicks a button, then that is (simultaneously) reported as both a GUIMSG_TYPE_MOUSE_ON, as well as a
GUIMSG_TYPE_MOUSE_DBLCLICK, event.

An event caused by the user releasing a button is reported as a GUIMSG_TYPE_MOUSE_OFF type of event. (Note: GUIMSG_TYPE_MOUSE_OFF
events do not occur for a window unless that window's GUIWIN_OPT_WANT_MOUSEUP option is enabled).

GUIAPP->Mouse.ButtonNum will contain the button's number. Number 1 is the first, or left, button. Number 2 is the right button.
Numbers 3, 4, and 5 typically are the mouse scroll wheel/button. Additional buttons start at number 6. A left button (#1) event
is reported as a GUIMSG_ACTION_CLICK. A right button (#2) event is reported as GUIMSG_ACTION_POPUPMENU. A scroll wheel (#3, #4, or
#5) event is reported as either a GUIMSG_ACTION_WHEEL_CLICK, GUIMSG_ACTION_WHEEL_UP, or GUIMSG_ACTION_WHEEL_DOWN, depending upon
whether the user pressed/released the wheel, rotated it upward, or rotated it downward, respectively. Any additional mouse button
(beyond the above 3 standard buttons) is reported as a GUIMSG_ACTION_EXTRABUTTON. Note: Only the left mouse button (GUIMSG_ACTION_CLICK)
is reported for a window unless that window's GUIWIN_OPT_ALL_MOUSEBTN option is enabled.

GUIAPP->Mouse.X and GUIAPP->Mouse.Y will be the XY pixel position of the mouse pointer within the window. This is referenced
from the upper left corner of the window (which is AbsX=0 and AbsY=0). If the mouse pointer is over some GUICTL, then GUIAPP->Mouse.X
and GUIAPP->Mouse.Y are the pixel offset referenced from the upper left corner of the GUICTL (which is X=0 and Y=0). Also,
GUIAPP->SelectedCtl contains a pointer to the GUICTL clicked on. If the GUICTL is a group of sub-controls, then GUIAPP->SelectedSubCtl
is set to which sub-control is selected, where 0 is the first sub-control. If the mouse pointer was instead over an empty area of the window, then
the event is flagged as GUIMSG_TYPE_BACKGROUND (in addition to GUIMSG_TYPE_MOUSE_ON, GUIMSG_TYPE_MOUSE_OFF, and GUIMSG_TYPE_MOUSE_DBLCLICK),
and GUIAPP->SelectedCtl = 0. Note: Background clicks aren't reported at all for a window unless that window's GUIWIN_OPT_BACKGROUND_CLICK
option is enabled.
*/
#define GUIMSG_TYPE_MOUSE_ON			0x80000000
#define GUIMSG_TYPE_MOUSE_OFF			0x40000000
#define GUIMSG_TYPE_MOUSE_DBLCLICK	0x20000000
#define GUIMSG_TYPE_PRESET				0x10000000
#define GUIMSG_TYPE_VALUE_CHANGE		0x08000000
#define GuiMsgIsMouse(cmd)					(cmd & (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_MOUSE_OFF))
#define GuiMsgIsMouseOn(cmd)				(cmd & GUIMSG_TYPE_MOUSE_ON)
#define GuiMsgIsMouseOff(cmd)				(cmd & GUIMSG_TYPE_MOUSE_OFF)
#define GuiMsgIsGrabStart(cmd)			((cmd & (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_GRAB)) == (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_GRAB))
#define GuiMsgIsGrabEnd(cmd)				((cmd & (GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_GRAB)) == (GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_GRAB))
#define GuiMsgIsGrabContinue(cmd)		((cmd & (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_GRAB)) == GUIMSG_TYPE_GRAB)

/* ---------- Mouse/key events -----------
 */
#define GUIMSG_TYPE_BACKGROUND		0x04000000
#define GuiMsgIsBackground(cmd)			(cmd & GUIMSG_TYPE_BACKGROUND)
#define GuiMsgIsValueChange(cmd)			(cmd & GUIMSG_TYPE_VALUE_CHANGE)
#define GuiMsgIsPreset(cmd)				(cmd & GUIMSG_TYPE_PRESET)
#define GuiMsgIsPresetId(app,id)			((app->Command & GUIMSG_TYPE_PRESET) && app->SelectedSubCtl == id)

#define GuiMsgIsMouseOrKey(cmd)			(cmd & (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_KEY_ON|GUIMSG_TYPE_KEY_OFF))
#define GuiMsgIsMouseOrKeyOn(cmd)		(cmd & (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_KEY_ON))
#define GuiMsgIsMouseOrKeyOff(cmd)		(cmd & (GUIMSG_TYPE_MOUSE_OFF|GUIMSG_TYPE_KEY_OFF))

/* ---------- Keyboard events -----------
 */
#define GUIMSG_TYPE_KEY_ON				0x02000000
#define GUIMSG_TYPE_KEY_OFF			0x01000000
#define GuiMsgIsKey(cmd)	 			  	(cmd & (GUIMSG_TYPE_KEY_ON|GUIMSG_TYPE_KEY_OFF))
#define GuiMsgIsKeyOn(cmd)					(cmd & GUIMSG_TYPE_KEY_ON)
#define GuiMsgIsKeyOff(cmd)				(cmd & GUIMSG_TYPE_KEY_OFF)

/* ---------- Other events -----------
 */
#define GUIMSG_TYPE_PANEL				0x00800000
#define GUIMSG_TYPE_WINDOW				0x00400000
#define GUIMSG_TYPE_SERVICE			0x00200000
#define GUIMSG_TYPE_GRAB				0x00100000
#define GUIMSG_TYPE_FOCUS_ON			0x00080000
#define GUIMSG_TYPE_SUBFOCUS_ON		0x00040000
#define GUIMSG_TYPE_FOCUS_OFF			0x00020000
#define GUIMSG_TYPE_MSGBOX				0x00010000

#define GuiMsgIsTypes(cmd,types)			(cmd & (types))
#define GuiMsgIsOnlyType(cmd,type)		((cmd & ~GUIMSG_ACTION_MASK) == type)
#define GuiMsgIsCloseWin(cmd)				(cmd == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_CLOSE))
#define GuiMsgIsDrawWin(cmd)				(cmd == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_DRAW))

// GUIAPP->Command's actions. Only 1 action per event
typedef unsigned char	GUIACTION;
#define GUIMSG_ACTION_MASK						0x000000ff
#define GuiMsgAction(cmd)						(cmd & GUIMSG_ACTION_MASK)
#define GuiMsgActionIs(cmd,action)			((cmd & GUIMSG_ACTION_MASK) == action)
#define GuiMsgIsMouseLeftClick(cmd)			((cmd & (GUIMSG_TYPE_MOUSE_ON|GUIMSG_ACTION_MASK)) == (GUIMSG_TYPE_MOUSE_ON|GUIMSG_ACTION_CLICK))
#define GuiMsgIsMouseLeftDblClick(cmd)		((cmd & (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_MOUSE_DBLCLICK|GUIMSG_ACTION_MASK)) == (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_MOUSE_DBLCLICK|GUIMSG_ACTION_CLICK))
#define GuiMsgIsPresetClick(cmd)				((cmd & (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_PRESET|GUIMSG_ACTION_MASK)) == (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_PRESET|GUIMSG_ACTION_CLICK))
#define GuiMsgIsPresetClickId(app,id)		(GuiMsgIsPresetClick(app->Command) && app->SelectedCtl && app->SelectedSubCtl == id)

// ================================
// GUIAPP->Command actions
// ================================

// -----------------------
// PC Key (For GUIMSG_TYPE_KEY_ON/OFF. GUIMSG contains a GUIKEY)
#define GUIMSG_ACTION_LEFT			1
#define GUIMSG_ACTION_RIGHT		2
#define GUIMSG_ACTION_UP			3
#define GUIMSG_ACTION_DOWN			4
#define GUIMSG_ACTION_PAGE_UP		5
#define GUIMSG_ACTION_PAGE_DOWN	6
#define GUIMSG_ACTION_HOME			7
#define GUIMSG_ACTION_END			8
#define GUIMSG_ACTION_BACK			9
#define GUIMSG_ACTION_TAB			10
#define GUIMSG_ACTION_RETURN		11
#define GUIMSG_ACTION_ESC			12
#define GUIMSG_ACTION_INSERT		13
#define GUIMSG_ACTION_DEL			14
#define GUIMSG_ACTION_EDIT_DONE	15
#define GUIMSG_ACTION_LIST_DONE	16
#define GUIMSG_ACTION_SPACE      32
#define GUIMSG_ACTION_OTHER		128
// Function keys
#define GUIMSG_ACTION_F1			129
#define GUIMSG_ACTION_F_LAST		(129 + 35)

// GUIMSG_TYPE_MOUSE ON/OFF. GUIMSG contains a GUIMOUSE
#define GUIMSG_ACTION_CLICK         35    // Left button press/release
#define GUIMSG_ACTION_POPUPMENU     36    // Right button press/release
#define GUIMSG_ACTION_WHEEL_CLICK   37    // Wheel button press/release
#define GUIMSG_ACTION_WHEEL_UP      38    // Wheel button scrolled up
#define GUIMSG_ACTION_WHEEL_DOWN    39    // Wheel button scrolled down
#define GUIMSG_ACTION_EXTRABUTTON   40    // Other button press/release (not the above 3 standard buttons)

// ----------------------
// Panel Actions (for GUIMSG_TYPE_PANEL).
// GUIMSG contains SelectedPanel and PanelNum

#define GUIMSG_ACTION_PANEL_SELECT     50    // User has clicked on a PANEL item, or pressed the Shift+Enter key if GUIWIN_OPT_ENTER_AS_PANEL set.
#define GUIMSG_ACTION_PANEL_CUSTOM     51    // User has clicked on the custom area of a PANEL
#define GUIMSG_ACTION_PANEL_HOVER_ON   52    // User has pressed the MENU key
#define GUIMSG_ACTION_PANEL_HOVER_OFF  53    // User has released the MENU key

// ----------------------
// Window Actions (for GUIMSG_TYPE_WINDOW).
#define GUIMSG_ACTION_WINDOW_CLOSE		60
#define GUIMSG_ACTION_WINDOW_DRAW		61

// ----------------------
// Signal/Help (for GUIMSG_TYPE_SERVICE)
#define GUIMSG_ACTION_SIGNAL				70
#define GUIMSG_ACTION_SHOW_HELP			80		// User presses the F1 key, or clicks the Help preset btn. Only when GUIWIN_OPT_SHOW_HELP window option set
#define GUIMSG_ACTION_HELP_DONE			81
#define GUIMSG_ACTION_TIMER_TICK			82

// ----------------------
// GUIMSG_TYPE_FOCUS. GUIMSG contains a GUIPANEL or GUIFOCUS
#define GUIMSG_ACTION_FOCUS_PANEL		90	// User has pressed the SHIFT+TAB key to change the selected panel.
#define GUIMSG_ACTION_FOCUS_CTL			91	// User has pressed the TAB key to change the selected ctl.

#define GUIMSG_ERROR	0

// =====================
// GUIAPP->Qualifiers (For MOUSE/KEY TYPE)
#define GUIMSG_IS_QUALIFIERS(msg,bits) (msg->Qualifiers & (bits))
#define GUIMSG_FLAG_SHIFT  0x01
#define GUIMSG_FLAG_LOCK   0x02
#define GUIMSG_FLAG_CTRL   0x04
#define GUIMSG_FLAG_ALT    0x08
#define GUIMSG_FLAG_MENUKEY 0x10
#define GUIMSG_FLAG_NUMPAD  0x20
#define GUIMSG_FLAG_WINKEY  0x80

// GuiAppGetMsg() return values. Also what an app's CmdFunc returns
#define GUIERR_NONE			0
#define GUIERR_IGNORE		32
#define GUIERR_SAME_VALUE	33		// you try to set a ctl to the same value
#define GUIERR_VAL_LIMIT	34		// you try to set a ctl to a value beyond its range
#define GUIERR_BADCTLTYPE	35
#define GUIERR_BADCMD		36		// you pass an unrecognized command/operation
#define GUIERR_WINDOW		37		// you reference a window that isn't open/created
#define GUIERR_GRAB			38
#define GUIERR_MEM			39		// out of memory
#define GUIERR_WINDOW_SYS	40		// the window manager failed to open/create a window
#define GUIERR_SYSTEM		41		// Some OS function call failed
#define GUIERR_BADPTR		42
#define GUIERR_NOCTL			43		// you referenced a GUICTL that isn't currently in the window
#define GUIERR_MSGBOXBLOCK	44		// you tried to call a GUI function while GuiMsgBox is displaying a msg
#define GUIERR_NO_STRWIDTH 45		// your GUICTL's CmdFunc failed to return the length of the longest str
#define GUIERR_NOT_ON_DRAW	46
#define GUIERR_TOOMANY_GRPS 47

#define GUIERR_ERROR   		-6		// Returned if a programming failure
#define GUIERR_QUIT			-5		// Returned if user clicks closebox
#define GUIERR_NO_MSG		-4		// Returned by GuiAppGetMsg for a Plugin only. Means "no more msgs"
#define GUIERR_CANCEL		-3
#define GUIERR_TIMEOUT		-2
#define GUIERR_DONE			-1

// The app declares/initializes a linked list of GUI_PANEL_ITEM structs to
// create a PanelBar. Then the app hands this off to the lib to manage it,
// by passing a GUIPANEL struct to GuiPanelOperation()
typedef struct _GUI_PANEL_ITEM {
	const char *               Label;
	struct _GUI_PANEL_ITEM *   Next;
	void *                     UserData;   // For app use
	unsigned short             Width;      // Set by lib
	unsigned char              IdNumber;
	unsigned char              Color;
} GUI_PANEL_ITEM;

typedef struct {
	GUI_PANEL_ITEM *	List;
	// Reserve.Width is the width (in pixels) of the area you wish to reserve on the
	// righthand side of the panelbar. You can choose how much space to allocate
	// and you draw the contents yourself, for any purpose
	GUIBOX				Reserve;
	unsigned char		PanelNum;
} GUIPANEL;

// Possible "panel numbers" for GUIAPP->PanelNum in a ACTION_PANEL_SELECT event.
#define GUIPANEL_NONE         0xff     // User did not do anything with the panel
#define GUIPANEL_WINDOWCLOSE  0xfe
#define GUIPANEL_RESERVE      0xfd     // User interacted with your optional "reserved area"

typedef struct {
	uint16_t       X, Y;
	uint16_t       AbsX, AbsY;
	unsigned char  ButtonNum;
} GUIMOUSE;

typedef struct {
	uint16_t			Key;			// Translated value for the key
	uint16_t			RawKey;		// XK_ virtual code for the key
	char				Keycap;		// Ascii value for the key, or 0 if no ascii equivalent. For
										// example 0x0D for the Enter key. Set only for GUIWIN_OPT_KEYCAP window option.
	char				Name[1];		// Ascii nul-term string describing the key such as "Caps lock". Only for GUIWIN_OPT_KEYCAP window option
} GUIKEY;

typedef struct {
	uint32_t       LowerMask;
	uint32_t       UpperMask;  // GUIBTN_xxx or'ed together for all visible btns
	const char *   LowerStrs;  // Lower btns' labels
	const char *   UpperStrs;  // Ptr to buffer containing all the upper btns' nul-terminated labels
} GUIPRESETS;

typedef struct {
	const char *   Text;
	uint32_t       Options;
	unsigned char  Color;
	unsigned char  Reserved;
} GUIBANNER;

typedef struct {
	uint16_t  		Width, Height;
} GUISCREENINFO;

typedef struct {
	GUISCREENINFO		Minimum;			// GUI_WIN_SET_MINSIZE. Must be first to match GUIAPP_INFO Screen
	GUICTL *				ControlsList;	// GUI_WIN_SET_CONTROLS
	uint32_t				Options;			// GUI_WIN_SET_OPTIONS
	GUIBOX				Area;				// GUI_WIN_SET_SIZE, GUI_WIN_SET_MOVE
	union {
	GUIBANNER			Banner;			// GUI_WIN_SET_BANNER_xxx
	const char *		Message;			// App passes to GuiMsgBox
	const char *		Heading;			// App passes to GuiNumpadShow/GuiFileDlg
	};
	union {
	GUIPRESETS			Presets;				// GUI_WIN_SET_LOWER/UPPER/LOWERSTRS/UPPERSTRS
	uint32_t				MsgBoxBtns;			// App passes to GuiMsgBox
	uint32_t				FileDlgBtns;		// App passes to GuiFileDlg
	};
	union {
	void *            ParentHandle;	// GUI_WIN_SET_PARENT_WINDOW
	int               ParentInt;
	void *            WindowHandle;	// GUI_WIN_GET_BASE_WINDOW
	int               WindowInt;
	};
	union {
	const char *      TitleBar;		// GUI_WIN_SET_TITLEBAR
	void *				DrawHandle;		// GUI_WIN_GET_DRAW_HANDLE
	};
	GUIPANEL				Panel;			// GUI_SET_PANEL_xxx
	union {
	unsigned char		MessageWait;	// GuiMsgBox()
	};
} GUIWIN_INFO;

typedef struct {
	GUISCREENINFO     Screen;
	uint32_t          ClockTime;
	uint32_t          TimeOut;
	unsigned char     OneShot;
	unsigned char     PollState;
	unsigned char     Bell;
	unsigned char     MsgBoxTimeOut;
} GUIAPP_INFO;

typedef struct {
	GUIBOX				FreeArea;			// Free area of window
	GUIBOX				CustomPanelArea;	// Custom panel area
} GUIDRAW_PARAMS;

struct GUIAPP {
	GUIWINHANDLE      Window;				// Window currently selected
	union {
	GUI_PANEL_ITEM *  SelectedPanelItem;	// GuiAppGetMsg() returns when COMMAND is PANEL type
	GUICTL *          SelectedCtl;			// GuiAppGetMsg() returns when Command is MOUSE_ON/OFF, KEY_ON/OFF,
														// FOCUS_CTL. App passes to GuiWinSetValue() for GUI_WIN_SET_FOCUS.
														// Lib passes to App's CmdFunc()
	int32_t				ErrorNumber;			// GuiAppGetMsg() returns when Command = GUIMSG_ERROR and GUIWIN_OPT_REPORT_ERRORS set
	};
	uint32_t				Command;				// GuiAppGetMsg() returns to app or passes to App's CmdFunc()
	union {
	unsigned char     PanelNum;			// GuiAppGetMsg() returns for GUIMSG_TYPE_PANEL evts
	unsigned char     SelectedSubCtl;	// GuiAppGetMsg() returns for KEY/MOUSE ON/OFF. Also, app passes for
													// GuiWinSetValue's GUI_WIN_SET_FOCUS, or GuiNumpadShow/GuiMsgbox/GuiFileDlg
													// btn selection
	unsigned char     HelpColor;			// For GuiHelpShow()
	unsigned char		StrCount;			// Passed to App's CmdFunc for GUICMD_GET_STR/COLOR/OPTIONS. App's CmdFunc returns for GUICMD_GET_STR_COUNT
	};
	union {
	unsigned char     Qualifiers;    // GuiAppGetMsg() SHIFT, ALT, CTRL, NUMLOCK key state for MOUSE/KEY events
	unsigned char     HelpFlags;		// For GuiHelpShow()
	unsigned char		CreateFlags;	// For GuiWinSetValue's GUI_WIN_SET_MODAL and GUI_WIN_SET_CONTROLS, GuiCtlScale()'s ScaleFlags
	unsigned char		BufferSize;		// GuiAppGetMsg() or GuiCtlScale pass to app's CmdFunc for querying labels/items
	};
	union {
	unsigned short		QueueTypes;		// GuiWinSetValue's GUI_WIN_EMPTY_QUEUE
	unsigned short		DrawFlags;		// Passed to app's CmdFunc for GUICMD_DRAW/GUICMD_RESIZE, or GuiAppGetMsg() returns for GUIMSG_ACTION_WINDOW_DRAW
	unsigned short		LongestWidth;	// App's CmdFunc returns for GUICMD_GET_STR_WIDTH
	unsigned short		FilterStrLen;
	};
	union {
	void *				AppData;			// App passes to GuiWinSetValue() for GUI_WIN_SET_APPDATA. Gets from GuiWinGetValue() GUI_WIN_GET_APPDATA.
												// Also for GuiAppSetValue/GetValue GUI_APP_SET_APPDATA/GET_APPDATA
	GUIAREA *			Area;				// Passed to app's LIST/DOC/AREA's CmdFunc for GUICMD_DRAW/GUICMD_RESIZE, and used by GuiListDrawItem()
	const char *      Buffer;			// GuiAppGetMsg() or GuiCtlScale pass to a GUICTL's CmdFunc callback for GUICMD_GET_STR/GUICMD_GET_LABEL
	uint32_t				EditHash;		// GuiSetValue() EDIT ctl
	uint32_t     		ArrowsValue;	// GuiSetValue() ARROWS ctl
	int32_t           NumpadValue;	// GuiSetValue() NUMPAD ctl
	uint16_t		 		ListValue;		// GuiSetValue() LIST ctl
	char *				PathBuffer;		// GuiFileDlg()
	const char *		HelpText;		// GuiHelpShow()
	GUINUMPAD * 		NumpadResult;	// GuiNumpadShow()
	uint32_t				Signal;			// When GuiAppGetMsg returns COMMAND = GUIMSG ACTION_SIGNAL
	};
	union {
	GUIBOX *				TextBox;			// Where GuiDrawTextMsg returns the used area
	char *				FilterStr;		// GuiFileDlg()'s list_dir
	int32_t				SystemErrno;	// When GuiHelpShow returns GUIERR_SYSTEM
	char					String[PATH_MAX];
	unsigned char		BinaryData[PATH_MAX];
	GUIDRAW_PARAMS		DrawParams;		// When GuiAppGetMsg returns GUIMSG_ACTION_WINDOW_DRAW
	GUIKEY				Key;				// When GuiAppGetMsg returns GUIMSG ACTION_OTHER to ACTION_DEL, ACTION_F1 to ACTION_F_LAST
	GUIMOUSE				Mouse;			// When GuiAppGetMsg returns GUIMSG ACTION_CLICK to ACTION_EXTRABUTTON
	GUIWIN_INFO			WinInfo;			// For GuiWinSetValue/GetValue()
	GUIAPP_INFO			AppInfo;			// For GuiAppSetValue()/GetValue()
	};
	unsigned char 		FontSize;
	unsigned char		ClickDelay;    // Each inc = +16 msec
};

// GUIAPP->CreateFlags
#define GUICREATE_CALC_SIZE 0x01				// GUI_WIN_SCALE
#define GUICREATE_MODAL_ON				0x80	// GUI_WIN_SET_MODAL

uint32_t			GuiInit(GUIAPPHANDLE *, uint32_t);
void				GuiDone(GUIAPPHANDLE);

#define GUIDRAW_SMALLTEXT		0x80000000
#define GUIDRAW_HAS_BTNS		0x40000000
#define GUIDRAW_Y_CENTER 		0x20000000
//#define GUIDRAW_Y_UPPER     0x00000000
#define GUIDRAW_NO_DRAW			0x00800000
#define GUIDRAW_UPDATE_BOX		0x00400000
#define GUIDRAW_FULL_WINDOW	0x00200000
int32_t			GuiTextDrawMsg(GUIAPPHANDLE, const char *, GUIBOX *, uint32_t);

// For GuiTextSetColor()
#define GUICOLOR_BACKGROUND   0
#define GUICOLOR_BLACK        1
#define GUICOLOR_GRAY         2
#define GUICOLOR_RED          3
#define GUICOLOR_ORANGE       4
#define GUICOLOR_GREEN        5
#define GUICOLOR_LIGHTBLUE    6
#define GUICOLOR_PINK         7
#define GUICOLOR_GOLD         8
#define GUICOLOR_DARKGREEN    9
#define GUICOLOR_PURPLE       10
#define GUICOLOR_VIOLET       11
#define GUICOLOR_BLUE         12
#define GUICOLOR_DARKGRAY     13
#define GUICOLOR_LIGHTGOLD    14
#define GUICOLOR_PANEL        15
void				GuiTextSetColor(GUIAPPHANDLE, unsigned char);

void				GuiTextSetLarge(GUIAPPHANDLE, GUIWINHANDLE);
void				GuiTextSetSmall(GUIAPPHANDLE, GUIWINHANDLE);
uint16_t			GuiTextWidth(GUIAPPHANDLE, GUIWINHANDLE, const char *);
void				GuiTextDraw(GUIAPPHANDLE, uint16_t, uint16_t, const char *);

#define GUICTL_NO_LABEL_WIDTH	0x80
#define GUICTL_NO_EXTRA_WIDTH	0x01
#define GUICTL_CALCWIDTH_RESERVED 0x40
uint16_t			GuiCtlCalcWidth(GUIAPPHANDLE, uint32_t);

int32_t			GuiCtlScale(GUIAPPHANDLE);

#define GUICVALUE_NEW_VALUE	0x01
#define GUICVALUE_CTL_CLICK	0x02
#define GUICVALUE_TOGGLE_CHECK GUICVALUE_CTL_CLICK
#define GUICVALUE_EDIT_KEY	 	0x04
#define GUICVALUE_LIST_INIT	0x04
#define GUICVALUE_EDIT_SYNC	 0x08
#define GUICVALUE_NEW_LABEL	 0x10
unsigned char	GuiCtlSetValue(GUIAPPHANDLE, uint32_t);

// GuiCtlUpdate() Flags
#define GUIUPDATE_HIDE				GUICFLAG_HIDE			// Hide the ctl
#define GUIUPDATE_SHOW				0							// Show the ctl
#define GUIUPDATE_ALL_SUBCTLS		0xFF000000				// Mark all sub-controls (in PUSH/RADIO/CHECK and preset btns) for redraw
#define GUIUPDATE_NO_SUBCTLS		0xFE000000				// Unmark all sub-controls
#define GUIUPDATE_SELECTION		GUICFLAG_SEL_CHANGE			// Update only the ctl's highlighting (colors)
#define GUIUPDATE_VALUE				GUICFLAG_VALUE_CHANGE		// Full update of ctl
#define GUIUPDATE_SUB_ID(index) (((uint32_t)index)<<24)  // For ctls with subctls, this identifies the particular subctl by 0-based index
#define GUIUPDATE_SUB_MASK(bits) (((uint32_t)bits)<<16)  // For ctls with subctls, this identifies several btns by their bits

int32_t			GuiCtlUpdate(GUIAPPHANDLE, GUIWINHANDLE, GUICTL *, uint32_t);

int32_t			GuiCtlNext(GUIAPPHANDLE);
GUICTL *			GuiCtlSelectXY(GUIAPPHANDLE);
int32_t			GuiCtlGetPlacement(GUIAPPHANDLE, GUIBOX *);

typedef struct {
	uint16_t       X, Y, Width, Height;
	// If XColor = GUICOLOR_BACKGROUND then no X is drawn
	unsigned char  ShadowColor, BoxColor, XColor;
	unsigned char  HollowShadow, HollowBox;
} GUICHECKBOX;

void				GuiCtlDrawCheck(GUIAPPHANDLE, GUICHECKBOX *);

int32_t			GuiWinClose(GUIAPPHANDLE, GUIWINHANDLE);
void				GuiWinAreaUpdate(GUIAPPHANDLE, GUIBOX *);

#define GUIRECT_USE_RIGHT_BOTTOM	0x40000000
#define GUIRECT_COLOR_BLANK		0x80000000
#define GUIBORDERCOLOR(color)		(color << 4)
void				GuiWinRect(GUIAPPHANDLE, GUIBOX *, uint32_t);
#ifdef DEBUG_GUIWINSIGNAL
void *			GuiWinSignal(GUIAPPHANDLE, void *, uint32_t, const char *);
#else
void *			GuiWinSignal(GUIAPPHANDLE, void *, uint32_t);
#endif
uint32_t			GuiExeGetPath(char *);

// GuiWinUpdate() flags
#define GUIWFLAG_AS_NEEDED				0
#define GUIWFLAG_DRAW_UPPER			0x00000001
#define GUIWFLAG_DRAW_LOWER			0x00000002
#define GUIWFLAG_DRAW_CLOSEBOX		0x00000004
#define GUIWFLAG_DRAW_PANEL			0x00000008
#define GUIWFLAG_DRAW_CTLS				0x00000010
#define GUIWFLAG_DRAW_BANNER			0x00000020
#define GUIWFLAG_DRAW_BACKGROUND		0x00000040
#define GUIWFLAG_DRAW_PANEL_CUSTOM	0x00000080
#define GUIWFLAG_DRAW_CUSTOM			0x00000100
#define GUIWFLAG_DRAW_RESIZE			0x00000200
// Draw everything but the background and custom drawing
#define GUIWFLAG_DRAW_FOREGROUND	(GUIWFLAG_DRAW_UPPER|GUIWFLAG_DRAW_LOWER|GUIWFLAG_DRAW_CLOSEBOX|GUIWFLAG_DRAW_PANEL| \
		GUIWFLAG_DRAW_PANEL_CUSTOM|GUIWFLAG_DRAW_CTLS|GUIWFLAG_DRAW_BANNER)
// Draw everything, INCLUDING the background, except custom
#define GUIWFLAG_DRAW_ALL				(GUIWFLAG_DRAW_FOREGROUND|GUIWFLAG_DRAW_BACKGROUND)
// Draw all (including custom)
#define GUIWFLAG_DRAW_ALL_CUSTOM		  (GUIWFLAG_DRAW_ALL|GUIWFLAG_DRAW_CUSTOM)

uint32_t			GuiWinUpdate(GUIAPPHANDLE, GUIWINHANDLE, uint32_t);

#define GUIDRAW_ARROWDOWN  0
#define GUIDRAW_ARROWUP    1
void				GuiCtlDrawArrow(GUIAPPHANDLE, GUIBOX *, uint32_t);

// Operation passed to GuiWinSetValue
#define GUI_WIN_SET_BANNER_TEXT 				0x00000001
#define GUI_WIN_SET_BANNER_COLOR				0x00000002
#define GUI_WIN_SET_BANNER_OPTIONS			0x00000004
#define GUI_WIN_SCALE_CONTROLS				0x00000008
#define GUI_WIN_SET_PRESET_LOWER				0x00000010
#define GUI_WIN_SET_PRESET_UPPER				0x00000020
#define GUI_WIN_SET_PRESET_LOWER_STRS		0x00000040
#define GUI_WIN_SET_PRESET_UPPER_STRS		0x00000080
#define GUI_WIN_SET_PANEL_ITEMS 				0x00000100
#define GUI_WIN_SET_PANEL_RESERVE 			0x00000200
#define GUI_WIN_SET_PANEL_NUM					0x00000400
#define GUI_WIN_SET_FOCUS						0x00000800
#define GUI_WIN_SET_CONTROLS					0x00001000
#define GUI_WIN_SET_OPTIONS					0x00002000
#define GUI_WIN_SET_APPDATA					0x00004000
#define GUI_WIN_SET_MINSIZE    				0x00008000
#define GUI_WIN_SET_TITLEBAR					0x00010000
#define GUI_WIN_SET_PARENT_WINDOW			0x00020000
#define GUI_WIN_OPEN								0x00040000
#define GUI_WIN_MOVE								0x00080000
#define GUI_WIN_CREATE    				      0x00100000
#define GUI_WIN_SET_MODAL						0x00200000
#define GUI_WIN_EMPTY_QUEUE					0x00400000
#define GUI_WIN_SIZE_ON_OPEN					0x00800000
#define GUI_WIN_HIDE								0x01000000
#define GUI_WIN_SIZE								0x40000000
#define GUI_WIN_SHOW								0x80000000

// Operation passed to GuiWinGetValue
#define GUI_WIN_GET_BANNER_TEXT 				0x00000001
#define GUI_WIN_GET_BANNER_COLOR				0x00000002
#define GUI_WIN_GET_BANNER_OPTIONS			0x00000004
#define GUI_WIN_GET_PRESET_UPPER				0x00000008
#define GUI_WIN_GET_PRESET_UPPER_STRS		0x00000010
#define GUI_WIN_GET_PRESET_LOWER				0x00000020
#define GUI_WIN_GET_PRESET_LOWER_STRS		0x00000040
#define GUI_WIN_GET_PANEL_ITEMS 				0x00000080
#define GUI_WIN_GET_PANEL_RESERVE 			0x00000100
#define GUI_WIN_GET_PANEL_NUM					0x00000200
#define GUI_WIN_GET_FOCUS						0x00000400
#define GUI_WIN_GET_CONTROLS					0x00000800
#define GUI_WIN_GET_OPTIONS					0x00001000
#define GUI_WIN_GET_APPDATA					0x00002000
#define GUI_WIN_GET_MINSIZE    				0x00004000
#define GUI_WIN_GET_DRAWHANDLE				0x00008000
#define GUI_WIN_GET_RAWWINDOW					0x00010000
#define GUI_WIN_CLOSE							0x00020000
#define GUI_WIN_GET_AREA						0x00040000
#define GUI_WIN_ENUMERATE        			0x00080000

// For GUI_WIN_SET_FOCUS
#define GUISELECT_LOWERBTN (GUICTL *)((intptr_t)1)		// GUIAPP->SelectedCtl when setting the focus to a Lower btn
#define GUISELECT_UPPERBTN (GUICTL *)((intptr_t)2)		// GUIAPP->SelectedCtl when setting the focus to a Upper btn

int32_t GuiWinSetValue(GUIAPPHANDLE, uint32_t);
int32_t GuiWinGetValue(GUIAPPHANDLE, uint32_t);

#define GUIMETRIC_LINEHEIGHT		0x00000001
#define GUIMETRIC_XBETWEEN			0x00000002
#define GUIMETRIC_ARROW				0x00000004
#define GUIMETRIC_BUTTON			0x00000008
#define GUIMETRIC_BUTTONSMALL		0x00000010
#define GUIMETRIC_CHECKBOX			0x00000020
#define GUIMETRIC_PANELHEIGHT		0x00000040
#define GUIMETRIC_ARROWSMALL		0x00000080
#define GUIMETRIC_SMLINEHEIGHT	0x00000100
#define GUIMETRIC_Y_UPPER			0x00000200
#define GUIMETRIC_Y_LOWER			0x00000400
#define GUIMETRIC_GRPTEXT			0x00000800
#define GUIMETRIC_XBORDER			0x00001000
#define GUIMETRIC_2XBORDER			0x00002000
#define GUIMETRIC_YBORDER			0x00004000
#define GUIMETRIC_2YBORDER			0x00008000
#define GUIMETRIC_XSPACE			0x00010000
#define GUIMETRIC_YSPACE			0x00020000
#define GUIMETRIC_IS_HEADSTR		0x00040000
#define GUIMETRIC_IS_PANEL			0x00080000
#define GUIMETRIC_CHECKBETWEEN	0x00100000
#define GUIMETRIC_CHARWIDTH		0x00200000
#define GUIMETRIC_WINDOWCLOSE		0x00400000
#define GUIMETRIC_PRESET_YSPACE	(GUIMETRIC_BUTTON|GUIMETRIC_2YBORDER)
uint16_t GuiGetMetric(GUIAPPHANDLE, uint32_t);

int32_t			GuiAppGetMsg(GUIAPPHANDLE);

#define GUIHELP_LOADFILE	0x01
#define GUIHELP_REUSE_WIN	0x02
int32_t			GuiHelpShow(GUIAPPHANDLE, GUIWINHANDLE);

int32_t			GuiMsgBox(GUIAPPHANDLE, GUIWINHANDLE);

#define GUI_CLICKDELAY  (688/16)
#define GUI_APP_GET_SCREENSIZE	0x00000001
#define GUI_APP_GET_TIMEOUT		0x00000002
#define GUI_APP_GET_ONESHOT		0x00000004
#define GUI_APP_GET_CLOCK			0x00000008
#define GUI_APP_GET_POLL			0x00000010
uint32_t GuiAppGetValue(GUIAPPHANDLE, uint32_t);
//========
#define GUI_APP_SET_FONTSIZE		0x00000001
#define GUI_APP_SET_TIMEOUT		0x00000002
#define GUI_APP_SET_ONESHOT		0x00000004
#define GUI_APP_SET_POLL			0x00000008
#define GUI_APP_SET_BELL			0x00000010
#define GUI_APP_SET_MSGTIMEOUT	0x00000020
uint32_t GuiAppSetValue(GUIAPPHANDLE, uint32_t);

#define GUIFILE_DIR				0x00000001
#define GUIFILE_SAVE				0x00000002
#define GUIFILE_NO_NAME			0x00000004
#define GUIFILE_FILTER_FUNC	0x00000010
#define GUIFILE_FILTER_OUT		0x00000020
#define GUIFILE_NO_HEADING		0x02000000
#define GUIFILE_DEF_CURRENTDIR 0x04000000
#define GUIFILE_DEF_ROOTDIR	0x08000000
#define GUIFILE_DEF_EXEDIR		0x10000000
#define GUIFILE_DEF_HOMEDIR	0x20000000
#define GUIFILE_DEF_BUTTONS 	0x40000000
#define GUIFILE_DEF_TITLE		0x80000000
int32_t GuiFileDlg(GUIAPPHANDLE, GUIWINHANDLE, const void *, uint32_t);

void			GuiListInit(GUIAPPHANDLE, const char *);
char			GuiListDrawItem(GUIAPPHANDLE, const char *);

int32_t		GuiNumpadShow(GUIAPPHANDLE, GUIWINHANDLE);

uint32_t		GuiTextHash(const char *);

#pragma pack()

#ifdef __cplusplus
}
#endif
#endif
