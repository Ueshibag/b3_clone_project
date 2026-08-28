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
#include "Setup.h"
#include "MidiIn.h"
#include "MidiOut.h"
#include "AccompSeq.h"
#include "StyleData.h"
#include "AudioPlay.h"
#include "Prefs.h"
#include "FileLoad.h"
#include "SongSheet.h"
#ifndef BB_NO_GUI
#include "Editor.h"
#endif


#pragma pack(1)

#ifndef BB_NO_GUI
typedef struct
{
	GUICTLFUNCS		Funcs;
	union {
	const void *	Label;
	int32_t		 	(*CmdFunc)(void *, GUIAPPHANDLE);
	};
	uint32_t			GuiCtlType;
	uint32_t			TypeStringCrc;
	unsigned char	IdNumber;
	unsigned char	LayoutFlags;
	unsigned char	DrawFlags;
	unsigned char	PlayerNeeded;
} GUICTLFUNCS_EX;
#endif

#pragma pack()


//============== CONST DATA ===============
const char			WindowTitle[] = "Backup Band";

#ifndef BB_NO_GUI

static const char PresetStrs[] = {'A','b','o','r','t',0,
GUICOLOR_LIGHTGOLD, 'E','x','i','t', '\n', 'S','e','t','u','p', 0,
0};

static const char PanicStr[] = "Panic";
static const char AccelStr[] = "Accel.";
static const char RitardStr[] = "Ritard";
static const char CycleStr[] = "Cycle";
const char			BassStr[] = "Bass";
const char			GuitarStr[] = "Guitar";
const char			DrumsStr[] = "Drums";
const char			AutoStartStr[] = "AutoStart";
const char			ReverbStr[] = "Reverb";
const char			VolStr[] = "Volume";
static const char	PlayStr[] = "****";
static const char	PadStr[] = "None\0Strings\0Brass\0Organ\0Background Pad";
const char			TransStr[] = {'T','r','a','n','s','p','o','s','e',0,'-','5',0,'-','4',0,'-','3',0,'-','2',0,'-','1',0,'0',0,'1',0,'2',0,'3',0,'4',0,'5',0};
static const char AccompStr[] = "Accomp";
static const char VariationStr[] = "Intro\0Verse\0Chorus\0Bridge";
static const char VolBoostStr[] = "Vol Boost";
static const char OffStr[] = "Off";
#ifndef NO_SONGSHEET_SUPPORT
static const char SongSheetStr[] = "Song\nSheet";
#endif
static const char TapStr[] = "Tempo\nTap";

static const unsigned char ChordMap[] = {0,5,1,0x80,0x82,0x81,0x40,0x42,0x41,0xc0,0xc2,0xc1,3,4,6,0x83,0x84,7,0x85,0x45,0xc5};








//============== DATA ===============
GUIAPPHANDLE				GuiApp;
GUIWINHANDLE				MainWin;
GUIMSGFUNC *				GuiMsgFunc;
char *						GuiBuffer;
GUIBOX						MainWinArea;
static GUICTL *			CurrentControlsList;
static uint32_t			UpdateCtlsMask;
static uint32_t			ShownCtlsMask;

GUI_DEF_LIST(ListGuiCtls, 0) GUICFLAG_X_EXPAND|GUICFLAG_Y_EXPAND|GUICFLAG_OK_BTN_CLICK, GUI_NO_NEXT_CTL()

static uint16_t	PatchBoxWidth, PatchMinBoxWidth;

// Set to non-zero if user wants us to continue posting popup messages for
// errors that could be continuous, such as a stream of underruns. With
// ReportErrors != 0, the user can be faced with a barrage of popup
// error messages
unsigned char				ReportErrors;
unsigned char				ErrorNoteNum;

static unsigned char		UpdateSigMask;

#define SIZEOFBANNERBUFFER	120
static char					BannerBuffer[SIZEOFBANNERBUFFER];

static unsigned char VariationColor;
static unsigned char VariationSelColor;
static unsigned char VariationNormColor;
static unsigned char VariationBlink = 0;
static unsigned char PlaySelColor;
static unsigned char PlayNormColor;

static void updateShownMask(void);
static void set_mainwin_opts(void);
static void updateAllSigs();
static void positionPickItem(void);
static int32_t draw_patches(void *, GUIAPPHANDLE);
static int32_t draw_gui_piano(void *, GUIAPPHANDLE);
static int32_t draw_styles(void *, GUIAPPHANDLE);
static void gui_piano_click(void);
static void panel_msg_handler(void);
static void init_main_panel(void);


#ifndef NO_SONGSHEET_SUPPORT
static uint32_t ctl_update_songsheet(register GUICTL *);
static uint32_t ctl_set_songsheet(register GUICTL *);
static uint32_t ctl_set_songsheet_list(register GUICTL *);
#endif

static int32_t time_label(void *, GUIAPPHANDLE);
static int32_t patchbtn_label(void *, GUIAPPHANDLE);
static int32_t variation_label(void *, GUIAPPHANDLE);
static int32_t tempo_label(void *, GUIAPPHANDLE);
static void draw_xrun(void);

static uint32_t ctl_update_vol(register GUICTL *);
static uint32_t ctl_set_vol(register GUICTL *);

static uint32_t ctl_update_accompmute(register GUICTL *);
static uint32_t ctl_set_accompmute(register GUICTL *);
static uint32_t ctl_update_master_vol(register GUICTL *);
static uint32_t ctl_set_master_vol(register GUICTL *);

static uint32_t ctl_set_patch_btn(register GUICTL *);
static uint32_t ctl_update_gui_piano(register GUICTL *);
static uint32_t ctl_update_volboost(register GUICTL *);
static uint32_t ctl_set_volboost(register GUICTL *);
static uint32_t ctl_set_panic(register GUICTL *);
static uint32_t ctl_update_pad(register GUICTL *);
static uint32_t ctl_set_pad(register GUICTL *);
static uint32_t ctl_update_variation(register GUICTL *);
static uint32_t ctl_set_variation(register GUICTL *);
static uint32_t ctl_update_transpose(register GUICTL *);
static uint32_t ctl_set_transpose(register GUICTL *);
static uint32_t ctl_update_autostart(register GUICTL *);
static uint32_t ctl_set_autostart(register GUICTL *);
#if !defined(NO_ALSA_AUDIO_SUPPORT) || !defined(NO_JACK_SUPPORT)
static uint32_t ctl_update_reverb_sw(register GUICTL *);
static uint32_t ctl_set_reverb_sw(register GUICTL *);
static uint32_t ctl_update_rev_vol(register GUICTL *);
static uint32_t ctl_set_rev_vol(register GUICTL *);
#endif
static uint32_t ctl_update_robot_mute(register GUICTL *);
static uint32_t ctl_set_robot_mute(register GUICTL *);
static uint32_t ctl_set_robot_list(register GUICTL *);

static uint32_t ctl_update_cycle(register GUICTL *);
static uint32_t ctl_set_cycle(register GUICTL *);
static uint32_t ctl_set_tempo(register GUICTL *);
static uint32_t ctl_set_tapTempo(register GUICTL *);
static uint32_t ctl_set_play(register GUICTL *);
static uint32_t ctl_set_ritard(register GUICTL *);
static uint32_t ctl_set_style(register GUICTL *);

#define LAYOUT_USES_OPTION	0x0001
#define LAYOUT_USES_LABEL	0x0002
#define LAYOUT_USES_COLOR	0x0004
#define LAYOUT_USES_FONT	0x0008
#define LAYOUT_USES_WIDTH	0x0010
#define LAYOUT_USES_HEIGHT	0x0020
//#define LAYOUT_USES_BUTTON	0x0040
//0x80
#define LAYOUT_USES_X		0x0100
#define LAYOUT_USES_Y		0x0200
#define LAYOUT_USES_LINE	0x0400

#define DRAWFLAG_TEMPO_COLOR	0x00
#define DRAWFLAG_VARIA_COLOR	0x01
#define DRAWFLAG_DEF_COLOR		0x02
#define DRAWFLAG_PGM_COLOR		0x04
#define DRAWFLAG_COLOR_MASK	0x07
#define DRAWFLAG_DRAW_ON_UPD	0x08
#define DRAWFLAG_GET_LABEL		0x10
#define DRAWFLAG_HAS_HEADING	0x20
#define DRAWFLAG_NEEDS_NAME_WIDTH	0x40
#define DRAWFLAG_HAS_LIMITS	0x80

static const GUICTLFUNCS_EX	UserGui[] = {
{	.TypeStringCrc=CTLSTR_DRUMVOL, .GuiCtlType=GUI_ARROWS_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_NOSTRINGS|GUICFLAG_DBLCLICK,
	.Funcs.UpdateFunc=ctl_update_vol,	.Funcs.SetFunc=ctl_set_vol,	.Label=VolStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_HAS_HEADING|DRAWFLAG_HAS_LIMITS,
	.PlayerNeeded=MUSICIAN_DRUMS+1},
{	.TypeStringCrc=CTLSTR_BASSVOL, .GuiCtlType=GUI_ARROWS_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_NOSTRINGS|GUICFLAG_DBLCLICK,
	.Funcs.UpdateFunc=ctl_update_vol,	.Funcs.SetFunc=ctl_set_vol,	.Label=VolStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_HAS_HEADING|DRAWFLAG_HAS_LIMITS,
	.PlayerNeeded=MUSICIAN_BASS+1},
{	.TypeStringCrc=CTLSTR_GTRVOL,	.GuiCtlType=GUI_ARROWS_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_NOSTRINGS|GUICFLAG_DBLCLICK,
	.Funcs.UpdateFunc=ctl_update_vol,	.Funcs.SetFunc=ctl_set_vol,	.Label=VolStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_HAS_HEADING|DRAWFLAG_HAS_LIMITS,
	.PlayerNeeded=MUSICIAN_GTR+1},
{	.TypeStringCrc=CTLSTR_PADVOL,	.GuiCtlType=GUI_ARROWS_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_NOSTRINGS|GUICFLAG_DBLCLICK,
	.Funcs.UpdateFunc=ctl_update_vol,	.Funcs.SetFunc=ctl_set_vol,	.Label=VolStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_HAS_HEADING|DRAWFLAG_HAS_LIMITS,
	.PlayerNeeded=MUSICIAN_PAD+1},
{	.TypeStringCrc=CTLSTR_PATCHVOL, .GuiCtlType=GUI_ARROWS_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_NOSTRINGS|GUICFLAG_DBLCLICK,
	.Funcs.UpdateFunc=ctl_update_vol,	.Funcs.SetFunc=ctl_set_vol,	.Label=VolStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_HAS_HEADING|DRAWFLAG_HAS_LIMITS,
	.PlayerNeeded=MUSICIAN_SOLO+1},

{	.TypeStringCrc=CTLSTR_DRUMLIST,	.GuiCtlType=GUI_AREA_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_robot_list, .CmdFunc=draw_patches,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_HEIGHT|LAYOUT_USES_OPTION,
	.PlayerNeeded=MUSICIAN_DRUMS+1},
{	.TypeStringCrc=CTLSTR_BASSLIST,	.GuiCtlType=GUI_AREA_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_robot_list, .CmdFunc=draw_patches,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_HEIGHT|LAYOUT_USES_OPTION,
	.PlayerNeeded=MUSICIAN_BASS+1},
{	.TypeStringCrc=CTLSTR_GTRLIST,	.GuiCtlType=GUI_AREA_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_robot_list, .CmdFunc=draw_patches,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_HEIGHT|LAYOUT_USES_OPTION,
	.PlayerNeeded=MUSICIAN_GTR+1},
{	.TypeStringCrc=CTLSTR_PADLIST, .GuiCtlType=GUI_AREA_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl,.Funcs.SetFunc=ctl_set_robot_list, .CmdFunc=draw_patches,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_HEIGHT|LAYOUT_USES_OPTION,
	.PlayerNeeded=MUSICIAN_PAD+1},
{	.TypeStringCrc=CTLSTR_PATCHLIST, .GuiCtlType=GUI_AREA_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_robot_list, .CmdFunc=draw_patches,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_HEIGHT|LAYOUT_USES_OPTION,
	.PlayerNeeded=MUSICIAN_SOLO+1},

{	.TypeStringCrc=CTLSTR_DRUMMUTE, .GuiCtlType=GUI_CHECK_TYPE|GUICFLAG_NO_HIGHLIGHT,
	.Funcs.UpdateFunc=ctl_update_robot_mute, .Funcs.SetFunc=ctl_set_robot_mute, .Label=DrumsStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_PGM_COLOR,
	.PlayerNeeded=MUSICIAN_DRUMS+1},
{	.TypeStringCrc=CTLSTR_BASSMUTE, .GuiCtlType=GUI_CHECK_TYPE|GUICFLAG_NO_HIGHLIGHT,
	.Funcs.UpdateFunc=ctl_update_robot_mute, .Funcs.SetFunc=ctl_set_robot_mute, .Label=BassStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_PGM_COLOR,
	.PlayerNeeded=MUSICIAN_BASS+1},
{	.TypeStringCrc=CTLSTR_GTRMUTE, .GuiCtlType=GUI_CHECK_TYPE|GUICFLAG_NO_HIGHLIGHT,
	.Funcs.UpdateFunc=ctl_update_robot_mute, .Funcs.SetFunc=ctl_set_robot_mute, .Label=GuitarStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_PGM_COLOR,
	.PlayerNeeded=MUSICIAN_GTR+1},
{	.TypeStringCrc=CTLSTR_ACCOMPMUTE, .GuiCtlType=GUI_CHECK_TYPE|GUICFLAG_NO_HIGHLIGHT,
	.Funcs.UpdateFunc=ctl_update_accompmute, .Funcs.SetFunc=ctl_set_accompmute, .Label=AccompStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_PGM_COLOR},
{	.TypeStringCrc=CTLSTR_MASTERVOL, .GuiCtlType=GUI_ARROWS_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_NOSTRINGS|GUICFLAG_DBLCLICK,
	.Funcs.UpdateFunc=ctl_update_master_vol, .Funcs.SetFunc=ctl_set_master_vol, .Label=VolStr,
	.DrawFlags=DRAWFLAG_HAS_HEADING|DRAWFLAG_HAS_LIMITS|DRAWFLAG_PGM_COLOR},

{	.TypeStringCrc=CTLSTR_TEMPO, .GuiCtlType=GUI_PUSH_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_tempo, .CmdFunc=tempo_label,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_TEMPO_COLOR},
{	.TypeStringCrc=CTLSTR_TAPTEMPO, .GuiCtlType=GUI_PUSH_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC|GUICFLAG_ON_ONLY,
	.Funcs.UpdateFunc=0,		.Funcs.SetFunc=ctl_set_tapTempo,		.CmdFunc=tempo_label,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_TEMPO_COLOR},
{	.TypeStringCrc=CTLSTR_VARIATION, .GuiCtlType=GUI_PUSH_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC|GUICFLAG_ON_ONLY,
	.Funcs.UpdateFunc=ctl_update_variation,	.Funcs.SetFunc=ctl_set_variation,	.CmdFunc=variation_label,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_VARIA_COLOR},
{	.TypeStringCrc=CTLSTR_VOLBOOST, .GuiCtlType=GUI_CHECK_TYPE|GUICFLAG_NO_HIGHLIGHT,
	.Funcs.UpdateFunc=ctl_update_volboost,	.Funcs.SetFunc=ctl_set_volboost,		.Label=VolBoostStr,
	.PlayerNeeded=MUSICIAN_SOLO+1},
{	.TypeStringCrc=CTLSTR_PLAY, .GuiCtlType=GUI_PUSH_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC|GUICFLAG_ON_ONLY,
	.Funcs.UpdateFunc=ctl_update_full_ctl,	.Funcs.SetFunc=ctl_set_play,	.CmdFunc=play_button_label,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_DRAW_ON_UPD},
{	.TypeStringCrc=CTLSTR_STYLES, .GuiCtlType=GUI_AREA_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_NO_AUTO_ERASE|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_style, .CmdFunc=draw_styles,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_HEIGHT|LAYOUT_USES_OPTION},
	// Note: Gui piano doesn't need a "set" function because panel_msg_handler processes its user
	// interaction specifically
{	.TypeStringCrc=CTLSTR_CHORDS, .GuiCtlType=GUI_AREA_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_gui_piano,		.CmdFunc=draw_gui_piano,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_HEIGHT},
{	.TypeStringCrc=CTLSTR_TRANSPOSE, .GuiCtlType=GUI_ARROWS_TYPE|GUICFLAG_NO_HIGHLIGHT,
	.Funcs.UpdateFunc=ctl_update_transpose,	.Funcs.SetFunc=ctl_set_transpose,	.Label=TransStr,
	.DrawFlags=DRAWFLAG_HAS_HEADING},
{	.TypeStringCrc=CTLSTR_AUTOSTART, .GuiCtlType=GUI_CHECK_TYPE|GUICFLAG_NO_HIGHLIGHT,
	.Funcs.UpdateFunc=ctl_update_autostart,	.Funcs.SetFunc=ctl_set_autostart,	.Label=AutoStartStr},
{	.TypeStringCrc=CTLSTR_CYCLEVARIATION, 	.GuiCtlType=GUI_CHECK_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_OFF_AS_ON,
	.Funcs.UpdateFunc=ctl_update_cycle,		.Funcs.SetFunc=ctl_set_cycle,			.Label=CycleStr,
//	.DrawFlags=DRAWFLAG_HAS_LABEL,
	},
{	.TypeStringCrc=CTLSTR_BACKINGPAD, .GuiCtlType=GUI_RADIO_TYPE|GUICFLAG_NO_HIGHLIGHT|GUICFLAG_LABELBOX,
	.Funcs.UpdateFunc=ctl_update_pad,.Funcs.SetFunc=ctl_set_pad,	.Label=PadStr,
	.PlayerNeeded=MUSICIAN_PAD+1},

#ifndef NO_REVERB_SUPPORT
{	.TypeStringCrc=CTLSTR_REVERBMUTE,	.GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_CHECK_TYPE,
	.Funcs.UpdateFunc=ctl_update_reverb_sw,	.Funcs.SetFunc=ctl_set_reverb_sw,	.Label=ReverbStr},
{	.TypeStringCrc=CTLSTR_REVERBVOL,		.GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_ARROWS_TYPE|GUICFLAG_NOSTRINGS|GUICFLAG_DBLCLICK,
	.Funcs.UpdateFunc=ctl_update_rev_vol,		.Funcs.SetFunc=ctl_set_rev_vol,		.Label=VolStr,
	.DrawFlags=DRAWFLAG_HAS_HEADING|DRAWFLAG_HAS_LIMITS},
#endif
#ifndef NO_SONGSHEET_SUPPORT
{	.TypeStringCrc=CTLSTR_SONGSHEET,
	.Funcs.UpdateFunc=ctl_update_songsheet,	.Funcs.SetFunc=ctl_set_songsheet,	.Label=SongSheetStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_PUSH_TYPE,
	.DrawFlags=DRAWFLAG_DEF_COLOR},
{	.TypeStringCrc=CTLSTR_SONGSHEETLIST, .GuiCtlType=GUI_LIST_TYPE|GUICFLAG_CMD_FUNC|GUICFLAG_DBLCLICK,
	.Funcs.UpdateFunc=ctl_update_songsheet, .Funcs.SetFunc=ctl_set_songsheet_list, .CmdFunc=draw_songsheets,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_HEIGHT|LAYOUT_USES_OPTION},
#endif
{	.TypeStringCrc=CTLSTR_RITARD,
	.Funcs.UpdateFunc=0,		.Funcs.SetFunc=ctl_set_ritard,		.Label=RitardStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_PUSH_TYPE,
	.DrawFlags=DRAWFLAG_TEMPO_COLOR},
{	.TypeStringCrc=CTLSTR_ACCELERANDO,
	.Funcs.UpdateFunc=0,		.Funcs.SetFunc=ctl_set_ritard,		.Label=AccelStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_PUSH_TYPE,
	.DrawFlags=DRAWFLAG_TEMPO_COLOR},
{	.TypeStringCrc=CTLSTR_PANIC,
	.Funcs.UpdateFunc=0,		.Funcs.SetFunc=ctl_set_panic,			.Label=PanicStr,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_PUSH_TYPE,
	.DrawFlags=DRAWFLAG_DEF_COLOR},
{	.TypeStringCrc=CTLSTR_CLOCK,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .CmdFunc=time_label,
	.LayoutFlags=LAYOUT_USES_COLOR,
	.DrawFlags=DRAWFLAG_DRAW_ON_UPD,
	.GuiCtlType=GUI_PUSH_TYPE|GUICFLAG_NO_FOCUS|GUICFLAG_CMD_FUNC},
{	.TypeStringCrc=CTLSTR_DRUMBTN,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_patch_btn,	.CmdFunc=patchbtn_label,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_COLOR,
	.GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_PUSH_TYPE|GUICFLAG_CMD_FUNC,
	.DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_NEEDS_NAME_WIDTH|DRAWFLAG_DRAW_ON_UPD, .PlayerNeeded=MUSICIAN_DRUMS+1},
{	.TypeStringCrc=CTLSTR_BASSBTN, .GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_PUSH_TYPE|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_patch_btn,	.CmdFunc=patchbtn_label,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_COLOR, .DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_NEEDS_NAME_WIDTH|DRAWFLAG_DRAW_ON_UPD, .PlayerNeeded=MUSICIAN_BASS+1},
{	.TypeStringCrc=CTLSTR_GTRBTN, .GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_PUSH_TYPE|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_patch_btn, 	.CmdFunc=patchbtn_label,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_COLOR, .DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_NEEDS_NAME_WIDTH|DRAWFLAG_DRAW_ON_UPD, .PlayerNeeded=MUSICIAN_GTR+1},
{	.TypeStringCrc=CTLSTR_PADBTN, .GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_PUSH_TYPE|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl, .Funcs.SetFunc=ctl_set_patch_btn,	.CmdFunc=patchbtn_label,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_COLOR, .DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_NEEDS_NAME_WIDTH|DRAWFLAG_DRAW_ON_UPD, .PlayerNeeded=MUSICIAN_PAD+1},
{	.TypeStringCrc=CTLSTR_PATCHBTN, .GuiCtlType=GUICFLAG_NO_HIGHLIGHT|GUI_PUSH_TYPE|GUICFLAG_CMD_FUNC,
	.Funcs.UpdateFunc=ctl_update_full_ctl,		.Funcs.SetFunc=ctl_set_patch_btn,	.CmdFunc=patchbtn_label,
	.LayoutFlags=LAYOUT_USES_WIDTH|LAYOUT_USES_COLOR, .DrawFlags=DRAWFLAG_PGM_COLOR|DRAWFLAG_NEEDS_NAME_WIDTH|DRAWFLAG_DRAW_ON_UPD, .PlayerNeeded=MUSICIAN_SOLO+1},
};

#define CTLID_COUNT			(sizeof(UserGui) / sizeof(GUICTLFUNCS_EX))
// The following ctls don't need visual updating
// after a secondary thread changes their target
// value
#define CTLID_RITARD				(CTLID_COUNT - 9)
#define CTLID_ACCELERANDO		(CTLID_COUNT - 8)
#define CTLID_PANIC				(CTLID_COUNT - 7)
#define CTLID_CLOCK				(CTLID_COUNT - 6)
#define CTLID_DRUMBTN			(CTLID_COUNT - 5)


static GUICTL *	CurrentPanelCtls[CTLID_COUNT];
static GUI_DEF_AREA(DrawPatchCtl, draw_patches) 0, GUI_NO_NEXT_CTL()

#ifndef NO_SONGSHEET_SUPPORT
static GUI_DEF_AREA(SongStyleSelCtls, draw_styles) 0 };
#endif

//  Panel bar
static unsigned char MainPanelSelect = 1;

static const char			SetupStr[] = "Setup";
static GUI_PANEL_ITEM MainPanel = {.Label=SetupStr};

#ifndef NO_MIDI_IN_SUPPORT
static const char			CmdModeInfoBarStr[] = "Command Note Mode";

static GUI_PANEL_ITEM	CmdModeInfoBar = {.Label=CmdModeInfoBarStr,
	.Color = (GUICOLOR_ORANGE << 4) | GUICOLOR_LIGHTBLUE
};
#endif

static void *				DrawnStyle = 0;
static void *				DrawnCategory = 0;

// Pixel Width/Height of a box into which we display a style/patch name
static uint32_t			StylesBoxWidth;
static uint32_t			StylesMinBoxWidth;
static uint32_t			CatBoxWidth;
static uint32_t			CatMinBoxWidth;
static uint32_t			BoxHeight;
static unsigned char		NumCatLines;
static unsigned char		MostStyles;

//#define WINFLAGS_RELATIVEXY	0x01
#define WINFLAGS_NOTITLE		0x02
#define WINFLAGS_MENUHIDE		0x04
#define WINFLAGS_LAYOUT_ACTIVE 0x08	// User-configured panel is focus (instead of some Setup screen)
#define WINFLAGS_BROWSEMENU	0x10
#define WINFLAGS_WIDTHSET		0x20
#define WINFLAGS_HEIGHTSET		0x40
#define WINFLAGS_POSITION		0x80
unsigned char		WindowFlags;

static unsigned char SignalLock = 0;
static void unlockSignal(register unsigned char);

#endif // NO_GUI

// Drum beat countoff
static unsigned char		CountOff, TotalCountOff;

// Flags when to abort Gui loop
char							GuiLoop;

// Various flag bits for app settings
unsigned char				AppFlags = 0;
unsigned char				AppFlags2 = 0;
unsigned char				AppFlags3 = 0;
unsigned char				AppFlags4 = 0;
unsigned char				TempFlags = TEMPFLAG_AUTOSTART;











#ifndef BB_NO_GUI

// =============================================================
// Window Layout
// =============================================================

#define NUM_OF_EXTRA_CTLIDS	4

#define CTLID_MAIN_TEXT		60
#define CTLID_MAIN_GROUP	61
#define CTLID_MAIN_PANEL	62
#define CTLID_MAIN_WINDOW	63

static const uint32_t ExtraCtlIds[] = {
0x9E524EA8,		// TEXT
0x00000000,		// '{' (GROUP start)
0x6CA6D5EE,		// PANEL
0x58F325B1};	// WINDOW

// Must be in the same order as ExtraCtlIds[]
static const unsigned char ExtraLayoutFlags[] = {
LAYOUT_USES_LABEL|LAYOUT_USES_COLOR,		// TEXT
LAYOUT_USES_LABEL|LAYOUT_USES_OPTION,		// GROUP
LAYOUT_USES_LABEL,								// PANEL
LAYOUT_USES_WIDTH|LAYOUT_USES_HEIGHT|LAYOUT_USES_OPTION|LAYOUT_USES_COLOR|LAYOUT_USES_FONT};	// WINDOW

#define NUM_OF_LAYOUT_PARAMS	11

#define LAYOUT_OPTION	0
#define LAYOUT_LABEL		1
#define LAYOUT_COLOR		2
// Numeric params below here
#define LAYOUT_NUMERICS	3
#define LAYOUT_FONT		3
#define LAYOUT_WIDTH		4
#define LAYOUT_HEIGHT	5
#define LAYOUT_X			8
#define LAYOUT_Y			9
#define LAYOUT_LINE		10
static const uint32_t LayoutParams[] = {
0x90ABF090,		// OPTION
0xCDE39663,		// LABEL
0x33325920,		// COLOR
// Numeric params below here
0x0BCB6C95,		// FONT
0x7D91F192,		// WIDTH
0xA9AD3220,		// HEIGHT
0,					// unused
0,					// unused
0x4AA61533,		// X
0x38CF7186,		// Y
0x6B6FBCEF};	// LINE

#define NUM_OF_LAYOUT_OPTS	2
static const uint32_t LayoutCtlOpts[] = {
0x65036BD3,			// NOPADDING
0x0AB4F1B2,			// SMALLTEXT
};
#define NUM_OF_WINLAYOUT_OPTS 3
static const uint32_t LayoutWinOpts[] = {
0x2A30698D,			// RELATIVE
0x5706581B,			// NOTITLE
0xA66C5A9E};		// MENUHIDE

#define NUM_OF_GUICOLOR_PARAMS	16
static const uint32_t LayoutColors[] = {
0x1BFC86A9, // BACKGROUND
0x4EB3A4BF, // BLACK
0x13D07E39, // GRAY
0x3748D12F,	// RED
0x38B5595F, // ORANGE
0x4AF9D272, // GREEN
0x4949CA67, // LIGHTBLUE
0x11C9FD78,	// PINK
0x1444525A, // GOLD
0x70577958, // DARKGREEN
0x4503C42C, // PURPLE
0x6D590ECE, // VIOLET
0x070A1EE7, // BLUE
0xB5AB5DED, // DARKGRAY
0x41DC0A2C, // LIGHTGOLD
0x6727D0EE, // MENU
};

/*
static const uint32_t Obsolete[] = {0x819FBCE4,	// GUITARPATCH
#ifdef NO_SONGSHEET_SUPPORT
CTLSTR_SONGSHEET,
CTLSTR_SONGSHEETLIST,
#endif
#ifdef NO_REVERB_SUPPORT
CTLSTR_REVERBMUTE,
CTLSTR_REVERBVOL,
#endif
};
*/

#pragma pack(1)

struct BOXSIZE {
	int16_t			X;
	union {
	int16_t			Y;
	int16_t			LineNum;
	};
	unsigned short	Width;
	unsigned short	Height;
};

struct LOADGUICTL {
	union {
	struct BOXSIZE	Box;
	GUICTL *			Ptr;
	};
	uint32_t			LabelOffset;
	unsigned char	Flags;
	unsigned char	GroupEnd;
	unsigned char	Color;
	unsigned char	Type;
	unsigned char	RefId;
	unsigned char	XAlign;
};
#pragma pack()

static const unsigned char GuictlSizes[] = {sizeof(GUICTL_PUSH),
sizeof(GUICTL_CHECK),
sizeof(GUICTL_RADIO),
sizeof(GUICTL_ARROWS),
sizeof(GUICTL_EDIT),
sizeof(GUICTL_LIST),
sizeof(GUICTL_DOC),
sizeof(GUICTL_AREA),
sizeof(GUICTL_GROUPBOX),
sizeof(GUICTL_NUMPAD),
};
static const char	WinLayoutDir[] = "Window/";
static const char	WinDefLayout[] = "default.layout";
//static const char	GroupBadStr[] = "A group label is";

void fixup_setup_ctls(register GUICTL * ctls)
{
	do
	{
		if ((ctls->Flags & GUICFLAG_RESERVED) && ctls->Ptr)
		{
			register const GUICTLFUNCS_EX *	ptr;

			ctls->Flags &= ~GUICFLAG_RESERVED;
			ptr = &UserGui[0];
			do
			{
				if (((intptr_t)(ctls->Ptr)) == ptr->TypeStringCrc)
				{
					ctls->Ptr = ptr;
					if (GuiCtlType(ctls) >= GUI_LIST_TYPE) ctls->CmdFunc = ptr->CmdFunc;
					else if (GuiCtlType(ctls) == GUI_ARROWS_TYPE)
					{
						if (!((GUICTL_ARROWS *)ctls)->Heading) ((GUICTL_ARROWS *)ctls)->Heading = ptr->Label;
						if (ptr->Label == VolStr) ((GUICTL_ARROWS *)ctls)->Range.High = 100;
					}
					else if (!ctls->Label) ctls->Label = ptr->Label;

					goto found;
				}

			} while (++ptr < &UserGui[CTLID_COUNT]);

			ctls->Ptr = 0;
		}
found:
		if (GuiCtlIsGroup(ctls))
			fixup_setup_ctls(((GUICTL_GROUPBOX *)ctls)->Child);

	} while ((ctls = ctls->Next));
}

static void loadWindowLayout(void);

static uint32_t create_main_window(void)
{
	// Load the window layout file. If an error, we'll go
	// ahead and use the internal default layout of just the
	// Setup panel
	loadWindowLayout();

	VariationNormColor = PlayNormColor = 0;
	memset(&MainWinArea, 0, sizeof(GUIBOX));

	// Set custom "Abort" and "Exit Setup" preset buttons
	GuiApp->WinInfo.Presets.LowerStrs = PresetStrs;

	// Create the app window
	if (!GuiWinSetValue(GuiApp, GUI_WIN_CREATE|GUI_WIN_OPEN|GUI_WIN_SET_PRESET_LOWER_STRS))
	{
		// Scale GUI ctls
//		GuiApp->Window = MainWin;
		GuiApp->CreateFlags = 0;
		positionSetupGui();
		positionCmdAsnGui();
		positionEditorGui();
		positionPickItem();
		positionPickDevGui();
#ifndef NO_SONGSHEET_SUPPORT
		GuiApp->SelectedCtl = &SongStyleSelCtls.Ctl;
		GuiCtlScale(GuiApp);
		GuiApp->SelectedCtl = &DrawPatchCtl.Ctl;
		GuiCtlScale(GuiApp);
		positionSongGui();
#endif

		// Scale the PanelBars and set window width to accomodate
		GuiMsgFunc = 0;
		init_setup_panel(0);
		init_main_panel();

		// Position/size/show the window
		GuiWinGetValue(GuiApp, GUI_WIN_GET_AREA|GUI_WIN_GET_MINSIZE);
		if (MainWinArea.X) GuiApp->WinInfo.Area.X = MainWinArea.X;
		if (MainWinArea.Y) GuiApp->WinInfo.Area.Y = MainWinArea.Y;
		if (MainWinArea.Width) GuiApp->WinInfo.Minimum.Width = MainWinArea.Width;
		if (MainWinArea.Height) GuiApp->WinInfo.Minimum.Height = MainWinArea.Height;
		MainWinArea.Width = GuiApp->WinInfo.Area.Width = GuiApp->WinInfo.Minimum.Width;
		MainWinArea.Height = GuiApp->WinInfo.Area.Height = GuiApp->WinInfo.Minimum.Height;
		GuiApp->WinInfo.TitleBar = (WindowFlags & WINFLAGS_NOTITLE) ? 0 : &WindowTitle[0];
		GuiWinSetValue(GuiApp, (MainWinArea.Width|MainWinArea.Height) == 0 ? GUI_WIN_SHOW|GUI_WIN_SET_TITLEBAR : GUI_WIN_SHOW|GUI_WIN_SET_TITLEBAR|GUI_WIN_SIZE);

		// Get Play and Variation btn colors
		if (!VariationNormColor) VariationNormColor = GUICOLOR_GREEN | (GUICOLOR_BLACK << 4);
		if (!VariationSelColor) VariationSelColor = GUICOLOR_RED;
		VariationSelColor |= (VariationNormColor & 0xf0);
		VariationColor = VariationSelColor;

		if (!PlayNormColor)
		{
			PlaySelColor = VariationSelColor;
			PlayNormColor = VariationNormColor;
		}
		if (!PlaySelColor) PlaySelColor = GUICOLOR_RED;
		PlaySelColor |= (PlayNormColor & 0xf0);

		// If an error msg. display it
		if (getErrorStr()) show_msgbox(getErrorStr());

		// Indicate we have a window open, so the program can proceed
		return 1;
	}

	printf("Can't create window\r\n");
	return 0;
}





static void free_panels(void)
{
	register GUI_PANEL_ITEM *	panelList;
	register GUI_PANEL_ITEM *	temp;

	if ((temp = MainPanel.Next))
	{
		while ((panelList = temp))
		{
			temp = panelList->Next;
			free(panelList);
		}
	}
}





static void loadWindowLayout(void)
{
	unsigned char *				ptr;
	register uint32_t				size;
	uint16_t							panelByteSize;

	WindowFlags = WINFLAGS_LAYOUT_ACTIVE;

	// Try loading "default.layout" from BackupBand/Styles/Window in /opt dir first,
	// then user's Home dir, and finally in exe dir
	NamePtr = &WinDefLayout[0];
	if (!(size = load_config_file(&WinDefLayout[0], 2|FILEFLAG_NOEXIST|FILEFLAG_LOAD_AT_BUFEND)))
	{
		// Can't find "default.layout", so try for [fontsize].layout file in /opt/BackupBand/Styles/Window
		// first, then user's Home dir, then exe dir
		NamePtr = BannerBuffer;
		sprintf(BannerBuffer, "%u%s", GuiApp->FontSize, &WinDefLayout[7]);

		for (;;)
		{
			ptr = TempBuffer;
			size = get_style_datapath((char *)ptr);
			strcpy((char *)&ptr[size], WinLayoutDir);
			size += sizeof(WinLayoutDir) - 1;
			strcpy((char *)&ptr[size], NamePtr);
			if ((size = load_text_file((char *)ptr, DataPathFlag == 2 ? 3|FILEFLAG_LOAD_AT_BUFEND : 3|FILEFLAG_NOEXIST|FILEFLAG_LOAD_AT_BUFEND))) break;
			if (DataPathFlag >= 2) return;
			DataPathFlag++;
		}
	}

	{
		uint32_t								lineNum, quietTypes;
		register uint32_t					includedTypes;
		register struct LOADGUICTL *	dest;
		char *								labels;
		unsigned char						openGroups;
		unsigned char						xAlign, groupEndFlag;

		ptr = TempBuffer;		// Must reget TempBuffer after load_text_file()
		dest = (struct LOADGUICTL *)ptr;
		ptr += (TempBufferSize - (size + 1));
		lineNum = 1;
		labels = 0;
		openGroups = includedTypes = panelByteSize = groupEndFlag = NumCatLines = xAlign = 0;

		for (;;)
		{
			register unsigned char	*field;
			unsigned char				id;
nextline:
			// Skip to start of next line
			lineNum += skip_lines(&ptr);
			if (!*ptr) goto final;

			// Get the line "Type ID", such as WINDOW, PANEL, TEMPO, STYLES, etc
			field = ptr;
			if (*ptr == '{')	// A GROUP start?
			{
				++openGroups;
				id = CTLID_MAIN_GROUP;
				goto group;
			}
			if (*ptr == '}')	// A GROUP end?
			{
				if (!openGroups)
				{
					format_text_err("extraneous } bracket", lineNum, 0);
					goto bad;
				}
				--openGroups;
				groupEndFlag = 1;

				// Group must have a label
group:		if (!labels) goto missp;
				ptr++;
				if (groupEndFlag) goto nextline;
			}
			else
			{
				id = 0x80 | CTLID_COUNT;
				ptr = get_field_id(field, &UserGui[0].TypeStringCrc, &id, sizeof(GUICTLFUNCS_EX));
				if (id >= CTLID_COUNT)
				{
					id = 0x80 | NUM_OF_EXTRA_CTLIDS;
					get_field_id(field, &ExtraCtlIds[0], &id, 0);
					if (id >= NUM_OF_EXTRA_CTLIDS)
					{
/*
						id = 0x80 | (sizeof(Obsolete) / sizeof(uint32_t));
						get_field_id(field, &Obsolete[0], &id, 0);
						if (id < (sizeof(Obsolete) / sizeof(uint32_t)))
						{
							while (ptr[0] && ptr[0] != '\r' && ptr[0] != '\n') ptr++;
							while (ptr[0] && (ptr[0] == '\r' || ptr[0] == '\n')) ptr++;
							goto nextline;
						}
*/
						*ptr = 0;
badtype:				format_text_err("unknown control ", lineNum, field);
bad:					return;
					}

					id += CTLID_MAIN_TEXT;
				}
			}

			// If this is a PANEL, we must finish processing the current panel before
			// starting a new one
			if (id == CTLID_MAIN_PANEL)
			{
				// Do we have a PANEL to process?
final:		if (labels)
				{
					GUICTL *					prevCtl;
					uint32_t					count;
					register GUICTL *		ctls;
					GUICTL **				stackPtr;

					// Make sure all groups are closed
					if (openGroups)
					{
						format_text_err("missing } bracket", lineNum, 0);
						goto bad;
					}

					// How many GUICTLS do we have? (Did user put any ctls in this panel?)
					if (!panelByteSize)
					{
						*ptr = 0;
						format_text_err("%s panel has no controls", lineNum, (unsigned char *)labels);
						goto bad;
					}

					count = ((unsigned char *)dest - TempBuffer) / sizeof(struct LOADGUICTL);

					// Get a GUI_PANEL_ITEM, plus room for the PANEL label and labels of any GROUPBOX and STATIC
					field = (unsigned char *)malloc(sizeof(GUI_PANEL_ITEM) + panelByteSize + ((char *)labels - GuiBuffer));

					// Link it into the list
					((GUI_PANEL_ITEM *)field)->Next = MainPanel.Next;
					MainPanel.Next = (GUI_PANEL_ITEM *)field;
					MainPanel.Next->UserData = ctls = (GUICTL *)((char *)field + sizeof(GUI_PANEL_ITEM));

					// Store the panel name and ctl labels
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpointer-sign"
					MainPanel.Next->Label = field = (unsigned char *)((char *)ctls + panelByteSize);
#pragma GCC diagnostic pop
					memcpy(field, GuiBuffer, (char *)labels - GuiBuffer);

					MainPanel.Next->Color = 0;

					memset(ctls, 0, panelByteSize);

					// Fill it in
					dest = (struct LOADGUICTL *)TempBuffer;
					stackPtr = (GUICTL **)dest;
					prevCtl = 0;
					do
					{
						// Copy any GUICTL params not configured by layout
						if (dest->Type < CTLID_MAIN_TEXT)
						{
							register const GUICTLFUNCS_EX *	appdata;

							ctls->Ptr = appdata = &UserGui[dest->Type];
							ctls->Flags = appdata->GuiCtlType;
							if (appdata->DrawFlags & DRAWFLAG_HAS_HEADING) ((GUICTL_ARROWS *)ctls)->Heading = appdata->Label;
							else if (ctls->Flags & GUICFLAG_CMD_FUNC) ctls->CmdFunc = appdata->CmdFunc;
							else ctls->Label = appdata->Label;

							if (GuiCtlHasNumOfLabels(ctls)) ((GUICTL_PUSH *)ctls)->NumOfLabels = (appdata->TypeStringCrc == CTLSTR_VARIATION ||
									appdata->TypeStringCrc == CTLSTR_BACKINGPAD) ? 4 : 1;

							if (appdata->TypeStringCrc == CTLSTR_TRANSPOSE)
							{
								ctls->Label = &TransStr[10];
								((GUICTL_ARROWS *)ctls)->Range.High = 9;
							}

							// Volume range is 0 to 100
							if (appdata->DrawFlags & DRAWFLAG_HAS_LIMITS)
							{
								if (appdata->Label == VolStr) ((GUICTL_ARROWS *)ctls)->Range.High = 100;
							}

							// Store back/fore colors in a single byte
							if (!(ctls->Color = dest->Color))
							{
								if ((appdata->DrawFlags & DRAWFLAG_COLOR_MASK) == DRAWFLAG_TEMPO_COLOR) ctls->Color = GUICOLOR_VIOLET | (GUICOLOR_BLACK << 4);
								if (appdata->DrawFlags & DRAWFLAG_PGM_COLOR) ctls->Color = GUICOLOR_LIGHTBLUE | (GUICOLOR_BLACK << 4);
							}
							if (dest->Type == CTLID_VARIATION) VariationNormColor = dest->Color;
							if (dest->Type == CTLID_PLAY)	PlayNormColor = dest->Color;

							includedTypes = appdata->LayoutFlags;
						}

						// GUI_GROUP or LABEL
						else
						{
							includedTypes = ExtraLayoutFlags[dest->Type - CTLID_MAIN_TEXT];

							if (dest->Type == CTLID_MAIN_GROUP)
							{
								includedTypes |= (LAYOUT_USES_X|LAYOUT_USES_Y|LAYOUT_USES_LINE);
								ctls->Flags = GUI_GROUPBOX_TYPE;
							}
							else
							{
								ctls->Flags = GUI_PUSH_TYPE|GUICFLAG_NO_FOCUS;
								((GUICTL_PUSH *)ctls)->NumOfLabels = 1;
							}

							ctls->Label = (char *)(field + dest->LabelOffset);
							ctls->Color = dest->Color;
						}

						ctls->X = dest->Box.X;
						ctls->Y = dest->Box.Y;	// LineNum
						ctls->IdNumber = dest->RefId;
						if (dest->XAlign)
							ctls->AlignIdX = dest->XAlign | GUICTL_ALIGN;

						if (includedTypes & LAYOUT_USES_WIDTH)
						{
							ctls->Height = dest->Box.Height;
							ctls->Width = dest->Box.Width;
						}

						ctls->Flags |= ((uint32_t)dest->Flags << 4);

						// Is this GUICTL the first one after a group end? Also link into the list
						if (dest->GroupEnd && (unsigned char *)stackPtr > TempBuffer)
						{
							// Close out the last GUICTL in the group
							prevCtl->Next = 0;

							// Pop the head of the finished group and link this new guictl level as that group's Next
							prevCtl = *(--stackPtr);
							prevCtl->Next = ctls;
							if (((GUICTL_GROUPBOX *)prevCtl)->Child == ctls) ((GUICTL_GROUPBOX *)prevCtl)->Child = 0;
						}
						else
							if (prevCtl) prevCtl->Next = ctls;
						prevCtl = ctls;

						// Start of a new group? Link the next GUICTL as the GROUPBOX->Child, and push this GROUPBOX on the stack
						if (GuiCtlIsGroup(ctls))
						{
							*stackPtr++ = ctls;
							((GUICTL_GROUPBOX *)ctls)->Child = (GUICTL *)((char *)ctls + sizeof(GUICTL_GROUPBOX));
							prevCtl = 0;
						}
						ctls->Next = 0;

						// Next GUICTL
						ctls = (GUICTL *)((char *)ctls + GuictlSizes[ctls->Flags & GUICTL_ENUM_MASK]);
						dest++;

					} while (--count);
				}

				// End of layout file?
				if (!*ptr) break;

				// Reset to overwrite at buffer head
				dest = (struct LOADGUICTL *)TempBuffer;

				// Start a new panel
				labels = 0;
				quietTypes = includedTypes = panelByteSize = groupEndFlag = 0;
			}

			// If a WINDOW, make sure there wasn't another one
			else if (id == CTLID_MAIN_WINDOW)
			{
				if (NumCatLines)
				{
					*ptr = 0;
					format_text_err("can't have more than 1 %s", lineNum, field);
					goto bad;
				}
				NumCatLines = 1;
			}

			else
			{
				// Make sure we had a preceding PANEL line
				if (!labels)
				{
missp:			format_text_err("missing PANEL line", lineNum, 0);
					goto bad;
				}

				// Only TEXT and GROUP can appear more than 1 per panel
//				if (id < CTLID_MAIN_TEXT)
				if (id < CTLID_COUNT)
				{
					if (id > 31)
					{
						if ((1 << (id - 32)) & quietTypes) goto dupetype;
						quietTypes |= (1 << id);
					}
					else
					{
						if ((1 << id) & includedTypes)
						{
dupetype:				*ptr = 0;
							format_text_err("can't have more than 1 %s per panel", lineNum, field);
							goto bad;
						}

						includedTypes |= (1 << id);
					}
				}
			}

			{
			register uint32_t		allow, includedParams;
			struct LOADGUICTL		temp;

			// Set default values
			memset(&temp, 0, sizeof(struct LOADGUICTL));
			if ((temp.GroupEnd = groupEndFlag)) groupEndFlag = 0;

			temp.Type = id;
			if (id < CTLID_MAIN_TEXT)
			{
				if (id == CTLID_CHORDS) temp.Box.Height = GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT) * 3;

				// Get what params are valid for this type, such as X, LINE, FONT, etc
				allow = UserGui[id].LayoutFlags | LAYOUT_USES_OPTION;	// All except PANEL support at least one OPTION
			}
			else
			{
				allow = ExtraLayoutFlags[id - CTLID_MAIN_TEXT];
				if (id == CTLID_MAIN_WINDOW) allow |= (LAYOUT_USES_X|LAYOUT_USES_Y);
				if (id != CTLID_MAIN_PANEL) allow |= LAYOUT_USES_OPTION;
			}
			if (id <= CTLID_MAIN_GROUP) allow |= (LAYOUT_USES_X|LAYOUT_USES_Y|LAYOUT_USES_LINE);

			// Parse each param until the eol
			includedParams = 0;
			ptr = skip_spaces(ptr);
			while (ptr[0] && ptr[0] != '\n')
			{
				// panel has only label
				if (temp.Type == CTLID_MAIN_PANEL) goto label;

				if (!includedParams && temp.Type == CTLID_MAIN_GROUP)
					id = LAYOUT_LABEL;
				else
				{
					field = ptr;
					id = NUM_OF_LAYOUT_PARAMS;
					ptr = get_field_id(field, &LayoutParams[0], &id, 0);
					if (id >= NUM_OF_LAYOUT_PARAMS)
					{
						*ptr = 0;
unk:					format_text_err("unknown parameter %s", lineNum, field);
						goto bad;
					}
					if (!((1 << id) & allow))
					{
						*ptr = 0;
						format_text_err("%s not allowed for this control", lineNum, field);
						goto bad;
					}
					if (id != LAYOUT_OPTION && ((1 << id) & includedParams))
					{
						*ptr = 0;
						format_text_err("%s specified twice on this line", lineNum, field);
						goto bad;
					}
				}

				includedParams |= (1 << id);

				if (id >= LAYOUT_NUMERICS)
				{
					register int32_t		val;

					ptr[-1] = 0;

					// X can be a reference to some preceding ctl
					if (id == LAYOUT_X && (*ptr < '0' || *ptr > '9'))
					{
						register struct LOADGUICTL *	tmp;
						unsigned char					ref;

						ref = 0x80 | CTLID_COUNT;
						ptr = get_field_id((field = ptr), &UserGui[0].TypeStringCrc, &ref, sizeof(GUICTLFUNCS_EX));
						if (id >= CTLID_COUNT)
						{
							ref = 0x80 | 2;
//							get_field_id(field, &ExtraCtlIds[0], &ref, 0);
							if (id >= 2) goto badtype;
							id += CTLID_MAIN_TEXT;
						}

						tmp = (struct LOADGUICTL *)TempBuffer;
						while (tmp->Type != ref && ++tmp < dest)
						{
						}
						if (tmp >= dest) goto badval;

//						if (WindowFlags & WINFLAGS_RELATIVEXY)
							temp.Box.X = ((struct LOADGUICTL *)tmp)->Box.X;
//						else
//						{
//							if (!tmp->RefId) tmp->RefId = ++xAlign;
//							temp.XAlign = tmp->RefId;
//						}
					}
					else
					{
						val = asciiToNum(&ptr);
						if (val > (id == LAYOUT_FONT ? 255 : 0xffff) || !ptr)
						{
badval:					format_text_err("bad %s value", lineNum, field);
							goto bad;
						}

						switch (id)
						{
							case LAYOUT_HEIGHT:
								temp.Box.Height = (unsigned short)val;
								if (temp.Type == CTLID_MAIN_WINDOW) WindowFlags |= WINFLAGS_HEIGHTSET;
								break;

							case LAYOUT_WIDTH:
								temp.Box.Width = (unsigned short)val;
								if (temp.Type == CTLID_MAIN_WINDOW) WindowFlags |= WINFLAGS_WIDTHSET;
								break;

							case LAYOUT_X:
								temp.Box.X = val;
								if (temp.Type == CTLID_MAIN_WINDOW) WindowFlags |= WINFLAGS_POSITION;
								break;

							case LAYOUT_FONT:
								GuiApp->FontSize = (unsigned char)val;
								break;

							case LAYOUT_LINE:
							{
								temp.Box.Y = val;

//								if (temp.Type == CTLID_MAIN_WINDOW)
//									WindowFlags |= WINFLAGS_POSITION;

								// Line number can be 0, positive, or neg
							}
//							case LAYOUT_Y:
							default:
								temp.Box.Y = (int16_t)val;

								if (temp.Type == CTLID_MAIN_WINDOW) WindowFlags |= WINFLAGS_POSITION;

								// Line numbers are referenced from 1 if expressed as Y= (not LINE=)
//								else if (temp.Box.Y && id != LAYOUT_LINE) temp.Box.Y--;
						}
					}

					goto skip;
				}

				switch (id)
				{
					case LAYOUT_LABEL:
					{
						register uint32_t		len;

						// Isolate the string
label:				if (*ptr == '"')
						{
							ptr++;
							field = ptr;
							while (*ptr != '"' && *ptr) ptr++;
						}
						else
						{
							field = ptr;
							while (*ptr > ' ') ptr++;
						}

						// A panel?
						if (!labels) labels = GuiBuffer;

						temp.LabelOffset = (labels - GuiBuffer);

						// Copy to GuiBuffer[]
						len = ptr - field;
						memcpy(labels, field, len);
						labels += len;
						*labels++ = 0;
						if (*ptr == '"') ptr++;
skip:					ptr = skip_spaces(ptr);
						break;
					}

					case LAYOUT_OPTION:
					{
						register unsigned char		cnt;
						unsigned char					ref;

						for (;;)
						{
							field = ptr;
							if (temp.Type > CTLID_MAIN_GROUP)
							{
								cnt = NUM_OF_WINLAYOUT_OPTS;
								goto winopt;
							}

							if (temp.Type > CTLID_COUNT) goto two;

							// All ctls support NOPADDING option
							cnt = 1;

							// These also support the SMALL option, except CTLID_BACKINGPAD which supports the BOX option
							if (temp.Type == CTLID_VARIATION || temp.Type == CTLID_PANIC || temp.Type == CTLID_PLAY || temp.Type == CTLID_BACKINGPAD ||
								(temp.Type >= CTLID_RITARD && temp.Type <= CTLID_ACCELERANDO))
							{
two:							cnt = NUM_OF_LAYOUT_OPTS;
							}
winopt:
							ref = cnt | 0x40;
							ptr = get_field_id(field, (temp.Type > CTLID_MAIN_GROUP ? &LayoutWinOpts[0] : &LayoutCtlOpts[0]), &ref, 0);
							if (ref >= cnt)
							{
								*ptr = 0;
								goto unk;
							}
							ref = (0x01 << ref);
							if (temp.Type > CTLID_MAIN_GROUP)
								WindowFlags |= ref;
							else
								temp.Flags |= ref;
							if (*ptr != ',') break;
							ptr = skip_spaces(++ptr);
						}
						break;
					}

					case LAYOUT_COLOR:
					{
						unsigned char		ref, cnt;

						cnt = 0;
						if (*ptr == ',') goto skipc;
						for (;;)
						{
							field = ptr;
							ref = NUM_OF_GUICOLOR_PARAMS | 0x40;
							ptr = get_field_id(field, &LayoutColors[0], &ref, 0);
							if (ref >= NUM_OF_GUICOLOR_PARAMS) goto unk;
							if (!cnt) temp.Color = ref ? ref << 4 : 0x10;
							else if (temp.Type == CTLID_MAIN_TEXT || cnt > 2)
							{
too_many:					format_text_err("Too many colors", lineNum, 0);
								goto bad;
							}
							if (cnt == 1)
								temp.Color |= ref;
							if (cnt == 2)
							{
								if (temp.Type != CTLID_VARIATION) goto too_many;
								VariationSelColor = ref;
							}
							if (*ptr != ',') break;
							do
							{
skipc:						cnt++;
								ptr = skip_spaces(++ptr);
							} while (*ptr == ',');
						}

						break;
					}
				}
			}

			// A type that allows LABEL= requires it
			if (temp.Type >= CTLID_MAIN_TEXT && ExtraLayoutFlags[temp.Type - CTLID_MAIN_TEXT] & LAYOUT_USES_LABEL)
			{
				if (!temp.LabelOffset && temp.Type != CTLID_MAIN_PANEL)
				{
					format_text_err("requires a LABEL", lineNum, 0);
					goto bad;
				}
			}

			if (temp.Type > CTLID_MAIN_GROUP)
			{
				if (temp.Type == CTLID_MAIN_WINDOW)
				{
					// For a WINDOW line, temp store the win size/position
					if (WindowFlags & WINFLAGS_POSITION)
					{
						MainWinArea.X = temp.Box.X;
						MainWinArea.Y = temp.Box.Y;
					}
					if (WindowFlags & WINFLAGS_WIDTHSET)
						MainWinArea.Width = temp.Box.Width;
					if (WindowFlags & WINFLAGS_HEIGHTSET)
						MainWinArea.Height = temp.Box.Height;
				}
			}
			else
			{
				register unsigned char	flags;

				// Copy to temp buffer and move to next array element
				memcpy(dest, &temp, sizeof(struct LOADGUICTL));

				if (temp.Type < CTLID_MAIN_TEXT)
				{
					register const GUICTLFUNCS_EX *	appdata;

					appdata = &UserGui[temp.Type];
					flags = appdata->GuiCtlType & GUICTL_ENUM_MASK;
				}
				else
					flags = (temp.Type == CTLID_MAIN_TEXT ? GUI_PUSH_TYPE : GUI_GROUPBOX_TYPE);

				panelByteSize += GuictlSizes[flags];

				dest++;
			}
			}
		}
	}
}




static void init_main_panel(void)
{
	register GUIPANEL *		panel;

	panel = (GUIPANEL *)&GuiApp->WinInfo.Panel;
	panel->List = &MainPanel;
	panel->PanelNum = MainPanelSelect;
	panel->Reserve.Width = 4 * GuiGetMetric(GuiApp, GUIMETRIC_XSPACE);
	GuiApp->Window = MainWin;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_PANEL_ITEMS|GUI_WIN_SET_PANEL_RESERVE|GUI_WIN_SET_PANEL_NUM);
}

static void init_cmdmode_infobar(void)
{
	register GUIPANEL *		panel;

	panel = (GUIPANEL *)&GuiApp->WinInfo.Panel;
	panel->List = &CmdModeInfoBar;
	panel->PanelNum = 0;
	panel->Reserve.Width = 4 * GuiGetMetric(GuiApp, GUIMETRIC_XSPACE);
	GuiApp->Window = MainWin;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_PANEL_ITEMS|GUI_WIN_SET_PANEL_RESERVE|GUI_WIN_SET_PANEL_NUM);
}


// ============================================


char * bannerCopyTo(register const char * msg, register char * bannerPtr)
{
	register char * endptr;

	if (!bannerPtr) bannerPtr = &BannerBuffer[0];
	endptr = &BannerBuffer[SIZEOFBANNERBUFFER - 1];
	if (bannerPtr < &BannerBuffer[0] || bannerPtr > endptr)
	{
		bannerPtr = &BannerBuffer[0];
		while (bannerPtr < endptr && *bannerPtr++);
		--bannerPtr;
	}
	while (bannerPtr < endptr && (*bannerPtr++ = *msg++));
	*(--bannerPtr) = 0;
	return bannerPtr;
}

void bannerShow(register unsigned char color)
{
	register GUIBANNER *	hdr;

	hdr = (GUIBANNER *)&GuiApp->WinInfo.Banner;
	hdr->Text = color ? BannerBuffer : 0;
	hdr->Color = color;
	hdr->Options = 0;
	GuiApp->Window = MainWin;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_BANNER_TEXT|GUI_WIN_SET_BANNER_COLOR|GUI_WIN_SET_BANNER_OPTIONS);
}





// ===========================================
// The "Loading data..." screen.

static const char LoadingStr[] = "Loading ";
static GUIBOX LoadBox;
static const char LoadStageStrs[] = "\0\0Pad\0Guitar\0Bass\0Drumkit\0Command assignments\0Songs\0Styles\0preferences\0";
static const char AbortingStr[] = "Aborting...";
static const char WaitStr[] = "Please wait.";
unsigned short WhatToLoadFlagCopy;

void clearMainWindowNoSize(void)
{
	GuiWinUpdate(GuiApp, MainWin, GUIWFLAG_DRAW_ALL);
}

static void draw_loadmsg(register const char * str)
{
	// Erase any previous text
	if (LoadBox.Bottom) GuiWinRect(GuiApp, &LoadBox, GUIRECT_USE_RIGHT_BOTTOM);

	// Tell GuiTextDrawMsg to use full window space
	GuiTextDrawMsg(GuiApp, str, &LoadBox, GUICOLOR_PURPLE | GUIDRAW_FULL_WINDOW | GUIDRAW_UPDATE_BOX | GUIDRAW_Y_CENTER);
}

static char * copy_load_str(register char * buffer)
{
	strcpy(buffer, &LoadingStr[0]);
	buffer += sizeof(LoadingStr) - 1;
	return buffer;
}

static void loadSounds_handler(void)
{
	if (GuiApp->Command == (GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_SIGNAL))
	{
		register uint32_t		sig;

		sig = GuiApp->Signal;

		// The load thread signaling to display the name of the file being loaded
		if (sig & SIGNALMAIN_LOADMSG)
		{
#ifdef DEBUG_GUIWINSIGNAL
			printf("loadSounds_handler() got SIGNALMAIN_LOADMSG\r\n");
#endif
			GuiWinUpdate(GuiApp, MainWin, GUIWFLAG_DRAW_CUSTOM);
		}

		if (sig & SIGNALMAIN_LOADERR)
		{
			if (!serviceLoadThread())
				sig = SIGNALMAIN_LOAD;
		}

		if (sig & SIGNALMAIN_LOAD)
		{
			showMainScreen();
			GuiLoop = GUIERR_ERROR;
		}
	}

	else if (GuiApp->Command == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_DRAW))
	{
		register uint32_t			lines;
		register const char *	from;
		register char *			buffer;
		char							temp[120];

		if (!WhatToLoadFlag)
			draw_loadmsg(&AbortingStr[0]);

		else if (GuiApp->DrawFlags & GUIWFLAG_DRAW_CUSTOM)
		{
			buffer = copy_load_str(temp);

			// Use lockChord() to arbitrate access with the load thread. The beat
			// play, and midi in, threads aren't active right now. So they
			// aren't currently using this signal for its true, intended purpose
			if (lockChord(GUITHREADID) == GUITHREADID && WhatToLoadFlagCopy != LOADFLAG_INPROGRESS)
			{
				from = BannerBuffer;
				while ((*buffer++ = *from++));
				buffer[-1] = ' ';

				lines = LOADFLAG_CONFIG;
				from = &LoadStageStrs[0];
				while (*from && !(lines & WhatToLoadFlagCopy))
				{
					while (*from++);
					lines >>= 1;
				}
				strcpy(buffer, from);
			}
			unlockChord(GUITHREADID);

			draw_loadmsg(temp);
		}
	}
	else if (GuiMsgIsPreset(GuiApp->Command))
	{
		// Tell load thread to terminate
		abort_load();
	}
}



void returnToLoadScreen(void)
{
	register GUIAPPHANDLE		app;

	LoadBox.Bottom = 0;
	GuiMsgFunc = &loadSounds_handler;

	app = GuiApp;
	app->WinInfo.Options = GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL|GUIWIN_OPT_CUSTOM_DRAWING;
	app->WinInfo.ControlsList = 0;
	app->WinInfo.Panel.List = 0;
	app->WinInfo.Presets.LowerMask = GUIBTN_ABORT_SHOW;
	app->SelectedCtl = GUISELECT_LOWERBTN;
	app->SelectedSubCtl = GUIBTN_ABORT;
	app->WinInfo.Banner.Text = &WaitStr[0];
	app->Window = MainWin;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_BANNER_TEXT|GUI_WIN_SET_CONTROLS|GUI_WIN_SET_FOCUS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_PANEL_ITEMS|GUI_WIN_SET_BANNER_TEXT);
}

/******************** initLoadScreen() *******************
 * Displays the load screen, which flashes progress messages
 * to the enduser while data is loaded in a background thread.
 * The screen contains an "Abort" button the user can click
 * to interrupt the load.
 */

void initLoadScreen(void)
{
	WhatToLoadFlagCopy = LOADFLAG_INPROGRESS;
	LoadBox.Width = 0;
	returnToLoadScreen();
}

/****************** copyLoadProgressMsg() *******************
 * Called by load thread to copy a filename to
 * BannerBuffer[] (for the GUI thread to display).
 */

void copyLoadProgressMsg(register const char * str)
{
	if (WhatToLoadFlagCopy)
	{
		register char *		buffer;

		buffer = &BannerBuffer[0];
		if (lockChord(LOADTHREADID) == LOADTHREADID)
		{
			while (buffer < &BannerBuffer[SIZEOFBANNERBUFFER - 2] && (*buffer++ = *str++));
			BannerBuffer[SIZEOFBANNERBUFFER - 1] = 0;
		}

		unlockChord(LOADTHREADID);

		// Let GUI thread know there's something to display
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#ifdef DEBUG_GUIWINSIGNAL
		GuiWinSignal(GuiApp, (void *)LOADTHREADID, SIGNALMAIN_LOADMSG, "copyLoadProgressMsg");
#else
		GuiWinSignal(GuiApp, (void *)LOADTHREADID, SIGNALMAIN_LOADMSG);
#endif
#pragma GCC diagnostic pop
	}
}


void clearFilename(void)
{
	BannerBuffer[0] = 0;
}


/******************* show_msgbox() ********************
 * Displays text message, and waits for user response.
 *
 * Sets "GuiLoop" to user's GUIBTN_xxx response.
 */

void show_msgbox(register const char * msg)
{
	register GUIAPPHANDLE		app;

	app = GuiApp;
	app->WinInfo.MsgBoxBtns = GUIBTN_OK_SHOW;
	app->SelectedSubCtl = GUIBTN_OK;
	app->WinInfo.MessageWait = (AppFlags2 & APPFLAG2_TIMED_ERR) ? 5 : 0;
	app->WinInfo.Message = msg;
	do_msgbox_loop();
}

void do_msgbox_loop(void)
{
	register uint32_t		temp;
	register int32_t		response;

	// Show msg and wait for user response
	GuiLoop = GuiApp->SelectedSubCtl;
	if (!GuiMsgBox(GuiApp, MainWin))
	{
		// Temp disable handling GUI updates from secondary threads
		temp = ShownCtlsMask;
		ShownCtlsMask = 0;

		while ((response = GuiAppGetMsg(GuiApp)) >= 0)
		{
		}
		if (response == GUIERR_DONE) GuiLoop = GuiApp->SelectedSubCtl;
		else GuiLoop = response;

		UpdateCtlsMask = UpdateSigMask = 0;
		ShownCtlsMask = temp;
	}
}

#else

void initLoadScreen(void)
{
	printf("Loading...\r\n");
}

void show_msgbox(register const char * msg)
{
	printf("%s\r\n", msg);
}

#endif // NO_GUI

/******************* display_syserr() ********************
 * Display system API error message.
 */

void display_syserr(register int errNum)
{
	show_msgbox(strerror(errNum));
}




#if 0
void move_window(void)
{
	memcpy(&GuiApp->WinInfo.Area, &MainWinArea, sizeof(GUIBOX));
	GuiApp->Window = MainWin;
	GuiWinSetValue(GuiApp, GUI_WIN_MOVE|GUI_WIN_SIZE);
}
#endif



#ifndef BB_NO_GUI

void redraw_area(register uint32_t x, register uint32_t y, register uint32_t width, register uint32_t height)
{
	GUIBOX	box;

	box.X = x;
	box.Y = y;
	box.Width = width;
	box.Height = height;
	GuiApp->Window = MainWin;
	GuiWinAreaUpdate(GuiApp, &box);
}





/******************** setMainTitle() *********************
 * Sets the Main window title.
 */

void setMainTitle(register uint32_t reopen)
{
	GuiApp->WinInfo.TitleBar = (WindowFlags & WINFLAGS_NOTITLE) ? 0 : &WindowTitle[0];
	GuiApp->Window = MainWin;
	GuiWinSetValue(GuiApp, reopen ? GUI_WIN_SET_TITLEBAR|GUI_WIN_SHOW : GUI_WIN_SET_TITLEBAR);
}





void set_color_black(void)
{
	GuiTextSetColor(GuiApp, GUICOLOR_BLACK);
}

void set_color_red(void)
{
	GuiTextSetColor(GuiApp, GUICOLOR_RED);
}





/********************* clearMainWindow() ********************
 * Invalidates area of main window, thereby causing a Expose
 * message to be sent to it. Does not do actual drawing here.
 */

void clearMainWindow(void)
{
	GuiWinUpdate(GuiApp, MainWin, GUIWFLAG_DRAW_ALL);
}







/************** getVariationName() ************
 * Returns a nul-terminated string of the
 * specified variation (Intro, Verse, Chorus, or
 * Bridge).
 */

const char * getVariationName(register unsigned char varNum)
{
	register const char * str;

	str = &VariationStr[0];
	while (varNum--)
	{
		while (*str++);
	}

	return str;
}

#endif

/******************** setCountOff() *******************
 * Sets/decrements/Queries the current countoff. Called
 * by beat play and GUI threads.
 *
 * Positive value sets the countoff to that value - 1. So
 * 1 = no CountOff, and 5 = 4 quarter notes.
 *
 * 0 queries CountOff without changing it.
 *
 * -1 incs CountOff. Done only by beat play thread.
 */

unsigned char setCountOff(register char dec)
{
	if (dec < 0)
	{
		if (TotalCountOff)
		{
			CountOff += -dec;
		}
		if (CountOff > TotalCountOff) CountOff = 0;
	}

	else if (dec > 0)
	{
		TotalCountOff = dec - 1;
		CountOff = 0;
	}
	return CountOff;
}





#ifndef BB_NO_GUI

// Chord chart
static uint32_t CurrentChord = 0xFF;

static unsigned char	PitchesW[] = {36, 38, 28, 29, 31, 33, 35, 0};
static unsigned char	PitchesUp[] = {1,  1,  0,  1,  1,  1,  0};
static unsigned char	PitchesDn[] = {0,  1,  1,  0,  1,  1,  1};

static const char ScaleNames[] = {'M','a','j','o','r',0,'M','i','n','o','r',0,'7','t','h',0,'A','u','g',0,'D','i','m',0,'S','u','s',0,0,0};

uint32_t lightPianoKey(register uint32_t chord)
{
	return (CurrentPanelCtls[CTLID_CHORDS] && CurrentChord != chord ? CTLMASK_CHORDS : CTLMASK_NONE);
}

static uint32_t ctl_update_gui_piano(register GUICTL * ctl)
{
	if (CurrentChord != getCurrChord())
		GuiCtlUpdate(GuiApp, MainWin, CurrentPanelCtls[CTLID_CHORDS], GUIUPDATE_SELECTION);
	return 0;
}

/******************* draw_gui_piano() ******************
 * Draws the chord chart screen.
 */

static int32_t draw_gui_piano(void * appdata, GUIAPPHANDLE app)
{
	register unsigned short	y, x, lineHeight;
	GUIBOX						box;
	register uint32_t			width, tempwidth;
	char							buf[22];
	unsigned char				currentPianoKey;
	unsigned short				updateMask;
	register GUICTL *		ctl;
	register GUIAREA *	area;

	ctl = GuiApp->SelectedCtl;
	area = GuiApp->Area;

	if (GuiApp->Command & GUICMD_RESIZE)
		ctl->Height = (4 * BoxHeight) + GuiGetMetric(GuiApp, GUIMETRIC_YBORDER);

	if (!(GuiApp->Command & GUICMD_DRAW)) return 0;

	// Get the currently sounding chord, and update "CurrentChord"
//	while (lockChord(GUITHREADID) != GUITHREADID)
//	{
//		unlockChord(GUITHREADID);
//		usleep(500);
//	}
	width = getCurrChord();
//	unlockChord(GUITHREADID);
	tempwidth = CurrentChord;
	CurrentChord = width;

	updateMask = 0x0fff;
	if ((ctl->Flags & (GUICFLAG_SEL_CHANGE|GUICFLAG_VALUE_CHANGE)) != GUICFLAG_SEL_CHANGE) goto do_all;
	if	(tempwidth != width)
	{
		updateMask = 0;
		if ((currentPianoKey = tempwidth & 0xff) < 12)
			updateMask = (0x0001 << currentPianoKey);
do_all:
		lineHeight = GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT);

		// Format the string (Ascii) name of the current chord (unless 0xff
		// for blank name)
		buf[3] = buf[2] = buf[4] = 0;
		if ((currentPianoKey = width & 0xff) < 12)
		{
			register const char *	str;
			register unsigned char 	scale;

			updateMask |= (0x0001 << currentPianoKey);
			str = &ScaleNames[0];
			scale = (width >> 8) & 0x0f;
			while (scale--) str += strlen(str) + 1;
			strcpy(&buf[4], str);
			if (width & (1 << 16))
			{
				if (buf[4] == '7') buf[4] = '9';
				else strcat(&buf[4], "9");
			}
			else if (width & (2 << 16) && buf[4] != '7')
				strcat(&buf[4], "7");
		}
		else
			currentPianoKey = 0xff;

	//	GuiTextSetLarge(GuiApp, MainWin);
	//	set_color_black();
		y = area->Box.Top;
		x = area->Box.Left;
		width = (area->Box.Right - x) / 7;
		box.Width = width;
		box.Height = BoxHeight * 2;
		buf[0] = 'C';
		goto scale;
		do
		{
			box.X = x - (width / 2);
			box.Y = y;

			// Draw the black (flat) key, except between E and F. (If F, skip the
			// black key)
			if (buf[0] != 'F')
			{
				if (updateMask & 0x0001)
				{
					buf[1] = 'b';

					GuiWinRect(GuiApp, &box, !currentPianoKey ? GUICOLOR_RED | GUIBORDERCOLOR(GUICOLOR_BLACK) : GUICOLOR_DARKGRAY | GUIBORDERCOLOR(GUICOLOR_BLACK));
					GuiTextSetColor(GuiApp, GUICOLOR_GREEN);
					box.Y += 1 + lineHeight;
					tempwidth = (width - GuiTextWidth(GuiApp, MainWin, &buf[0])) / 2;
					GuiTextDraw(GuiApp, x + tempwidth - (width / 2), box.Y, &buf[0]);
					if (!currentPianoKey)
					{
						box.Y += 1 + lineHeight;
						tempwidth = (width - GuiTextWidth(GuiApp, MainWin, &buf[4])) / 2;
						GuiTextDraw(GuiApp, x + tempwidth - (width / 2), box.Y, &buf[4]);
					}

					set_color_black();
				}

				updateMask >>= 1;
				currentPianoKey--;
			}

			else if (!(ctl->Flags & GUICFLAG_SEL_CHANGE))
				GuiTextDrawMsg(GuiApp, "Click here to mute", &box, GUICOLOR_GRAY | GUIDRAW_Y_CENTER | GUIDRAW_SMALLTEXT);

			// Draw the white key
scale:	if (updateMask & 0x0001)
			{
			   buf[1] = buf[0];
				box.X = x;
				box.Y = y + (BoxHeight * 2);

				GuiWinRect(GuiApp, &box, !currentPianoKey ? GUICOLOR_RED | GUIBORDERCOLOR(GUICOLOR_BLACK) : GUIRECT_COLOR_BLANK | GUIBORDERCOLOR(GUICOLOR_BLACK));
				GuiTextSetColor(GuiApp, GUICOLOR_GREEN);
				box.Y += 1 + lineHeight;
				tempwidth = (width - GuiTextWidth(GuiApp, MainWin, &buf[1])) / 2;
				GuiTextDraw(GuiApp, x + tempwidth, box.Y, &buf[1]);
				if (!currentPianoKey)
				{
					box.Y += 1 + lineHeight;
					tempwidth = (width - GuiTextWidth(GuiApp, MainWin, &buf[4])) / 2;
					GuiTextDraw(GuiApp, x + tempwidth, box.Y, &buf[4]);
				}
			}
			if (++buf[0] > 'G') buf[0] = 'A';
			x += width;

			updateMask >>= 1;
			currentPianoKey--;
		} while (updateMask);
	}

	return 0;
}










// =================================
// Patch (Instruments) display

static int32_t patchbtn_label(void * appdata, GUIAPPHANDLE app)
{
	register ROBOT_INFO *	robot;

	robot = &RobotInfo[(((GUICTLFUNCS_EX *)(GuiApp->SelectedCtl->Ptr))->PlayerNeeded) - 1];

	if (GuiApp->Command & GUICMD_GET_STR)
	{
		register const void *	ptr;
		register char *			to;

		to = (char *)GuiApp->Buffer;
		if ((ptr = robot->CurrentInstrument))
		{
			register const char *	from;
			register char				chr;

			from = getInstrumentName(ptr);
			do
			{
				chr = *from++;
				if (chr == '_') chr = '\n';
			} while (to < &GuiApp->Buffer[GuiApp->BufferSize] && (*to++ = chr));
		}

		*to = 0;

ret0:	return 0;
	}

	if (GuiApp->Command & GUICMD_GET_STR_WIDTH)
	{
		GuiApp->LongestWidth = PatchMinBoxWidth;
		goto ret0;
	}

	return 0;
}

static void patchbtn_msg_handler(void)
{
	if (GuiMsgIsMouseOn(GuiApp->Command))
	{
		if (GuiApp->SelectedCtl != &DrawPatchCtl.Ctl) GuiApp->SelectedCtl = 0;
		else
			GuiApp->ListValue = (((DrawPatchCtl.Ctl.Width / PatchBoxWidth) * (GuiApp->Mouse.Y / BoxHeight)) + (GuiApp->Mouse.X / PatchBoxWidth));
		ReturnFunc();
	}
}

/**************** present_patches() ****************
 * Displays the instruments (for the specified robot
 * musician) in grid layout, and waits for user to
 * click on a grid box, or abort/cancel.
 */

void present_patches(register unsigned char roboNum)
{
	register GUIAPPHANDLE		app;

	DrawPatchCtl.Ctl.IdNumber = roboNum;
	bannerCopyTo(getMusicianName(roboNum), bannerCopyTo("Choose instrument for ", 0));
	GuiMsgFunc = &patchbtn_msg_handler;

	app = GuiApp;
	app->WinInfo.Options = GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;
	app->WinInfo.ControlsList = &DrawPatchCtl.Ctl;
	app->WinInfo.Panel.List = 0;
	app->WinInfo.Presets.LowerMask = GUIBTN_ABORT_SHOW;
	app->SelectedCtl = GUISELECT_LOWERBTN;
	app->SelectedSubCtl = GUIBTN_ABORT;
	app->WinInfo.Banner.Text = BannerBuffer;
	app->Window = MainWin;
	GuiWinSetValue(app, GUI_WIN_SET_CONTROLS|GUI_WIN_SET_FOCUS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_PANEL_ITEMS|GUI_WIN_SET_BANNER_TEXT);
}

static void set_current_patch(void)
{
	if (GuiApp->SelectedCtl)
	{
		register unsigned char roboNum;

		roboNum = DrawPatchCtl.Ctl.IdNumber;
		setInstrumentByNum(&RobotInfo[roboNum], ((!roboNum || roboNum > MUSICIAN_PAD) ?
		 (SETINS_BYINDEX|(GUITHREADID<<24)) : (SETINS_BYINDEX|SETINS_SHOWHIDDEN|(GUITHREADID<<24))) | GuiApp->ListValue);
	}

	showMainScreen();
}

/***************** ctl_set_patch_btn() ****************
 * Glue function to present_patches().
 */

static uint32_t ctl_set_patch_btn(register GUICTL * ctl)
{
	ReturnFunc = &set_current_patch;

	present_patches(((GUICTLFUNCS_EX *)(ctl->Ptr))->PlayerNeeded - 1);

	// showMainScreen() will do redraw later
	return CTLMASK_NONE;
}

/********************* drawGridName() *********************
 * Called by GUI thread to draw a Patch/Style name.
 */

static void drawGridName(GUIBOX * box, const char * name)
{
	register char *			bufferPtr;
	register const char *	name2;
	register uint16_t			width;
	uint16_t						lineHeight;
	register char				chr;

	lineHeight = GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT);

	// Display the name on 1 or 2 lines. An underscore is a line break
	name2 = name;
second:
	bufferPtr = GuiBuffer;
	while ((chr = *name2++) && chr != '_') *bufferPtr++ = chr;
	*bufferPtr = 0;
	width = (box->Width - (uint16_t)GuiTextWidth(GuiApp, MainWin, GuiBuffer)) / 2;
	GuiTextDraw(GuiApp, box->X + width, box->Y + 1 + (chr ? 0: lineHeight >> 1), GuiBuffer);
	lineHeight <<= 1;
	if (chr) goto second;
}

/********************* draw_patches() *********************
 * Called by GUI thread to draw the instruments (patches) for
 * the Drums, Bass, Guitar, Pad, Human Soloist. This is used
 * when a LIST GUICTL is used, rather than a PUSH (BUTTON).
 */

static void * DisplayedPatch[NUM_OF_MUSICIANS];

static int32_t draw_patches(void * appdata, GUIAPPHANDLE app)
{
	GUIBOX						box;
	register unsigned char	roboNum;
	void *						currentIns;
	register GUICTL *			ctl;
	register GUIAREA *		area;

	if (!(GuiApp->Command & (GUICMD_RESIZE|GUICMD_DRAW))) return 0;

	ctl = GuiApp->SelectedCtl;
	area = GuiApp->Area;

	roboNum = ctl == &DrawPatchCtl.Ctl ? DrawPatchCtl.Ctl.IdNumber : ((GUICTLFUNCS_EX *)(ctl->Ptr))->PlayerNeeded - 1;
	box.Y = area->Box.Top;
	currentIns = RobotInfo[roboNum].CurrentInstrument;
	{
	register uint16_t		numBoxes, width;

	width = ctl->Width;
	if (width < PatchMinBoxWidth)
	{
		ctl->Width = 0;
		ctl->Height = 0;
		goto out;
	}
	numBoxes = (width / PatchMinBoxWidth);
	PatchBoxWidth = ((width - (numBoxes * PatchMinBoxWidth)) / numBoxes) + PatchMinBoxWidth;
	}

	{
	register const void *	ptr;
	register const char *	name;
	uint32_t						color;

	box.Width = PatchBoxWidth;
	box.Height = BoxHeight;
	ptr = 0;
	name = (roboNum == MUSICIAN_PAD ? &OffStr[0] : 0);

	color = GUIBORDERCOLOR(GUICOLOR_BLACK);
	if (ctl->Flags & GUICFLAG_VALUE_CHANGE) color = GUIBORDERCOLOR(GUICOLOR_BLACK)|GUIRECT_COLOR_BLANK;
	if (ctl->Flags & GUICFLAG_SEL_CHANGE) color = 0;

	goto start;
	do
	{
		name = (!roboNum || roboNum > MUSICIAN_PAD) ? isHiddenPatch(ptr, roboNum) : getInstrumentName(ptr);
		if (name)
		{
off:		if (GuiApp->Command & GUICMD_DRAW)
			{
				if (color || ptr == currentIns || ptr == DisplayedPatch[roboNum])
				{
					GuiWinRect(GuiApp, &box, (ptr != currentIns ? color : (GUIBORDERCOLOR(GUICOLOR_BLACK) | (GUICOLOR_GOLD - roboNum))));

					// Display the patch name
					set_color_black();
					drawGridName(&box, name);
				}
			}
			name = 0;

			box.X += PatchBoxWidth;
			if (box.X + PatchBoxWidth > area->Box.Right)
			{
				box.Y += BoxHeight;
start:		box.X = area->Box.Left;
				if (box.Y + BoxHeight > area->Box.Bottom) goto done;
			}
		}

		if (name == &OffStr[0]) goto off;
	} while ((ptr = getNextInstrument(ptr, roboNum)));

done:
	if (box.X != area->Box.Left && box.X < area->Box.Right) box.Y += BoxHeight;
	}

	ctl->Height = box.Y - area->Box.Top;
out:
	DisplayedPatch[roboNum] = currentIns;

	return 0;
}










uint32_t ctl_update_full_ctl(register GUICTL * ctl)
{
	GuiCtlUpdate(GuiApp, MainWin, ctl, GUIUPDATE_VALUE);
	return 0;
}







// =================================
// Styles display

static void calc_styles_width(register uint32_t width)
{
	register uint32_t		numBoxes;

	if (width < StylesMinBoxWidth) width = StylesMinBoxWidth;
	numBoxes = (width / StylesMinBoxWidth);
	StylesBoxWidth = ((width - (numBoxes * StylesMinBoxWidth)) / numBoxes) + StylesMinBoxWidth;
	numBoxes = (width / CatMinBoxWidth);
	CatBoxWidth = ((width - (numBoxes * CatMinBoxWidth)) / numBoxes) + CatMinBoxWidth;
	if (CatBoxWidth < CatMinBoxWidth) CatBoxWidth = CatMinBoxWidth;
}

/********************* draw_styles() *********************
 * Called by GUI thread to draw Styles grid.
 */

#define BOX_ONLY_STYLES 1
#define BOX_NEW_CAT		2
#define BOX_CLEAR_BKGD	4

static int32_t draw_styles(void * appdata, GUIAPPHANDLE app)
{
	void *					currentCat;
	void *					currentStyle;
	register GUICTL *		ctl;
	register GUIAREA *	area;

	if (!(GuiApp->Command & (GUICMD_RESIZE|GUICMD_DRAW))) goto ignore;

	area = GuiApp->Area;
	ctl = GuiApp->SelectedCtl;
	if (!getNumOfStyles())
	{
		ctl->Height = 0;
ignore:
		return 0;
	}

	currentCat = getCurrentStyleCategory();
	currentStyle = getCurrentStyle();

	// Calc size of a grid box
	if (GuiApp->Command == GUICMD_RESIZE)
		calc_styles_width(ctl->Width);

	{
	register void *		ptr;
	register uint32_t		y, x;
	GUIBOX					box;
	uint32_t					flags;

	// =========================== Draw the style Category names
	flags = ctl->Flags & (GUICFLAG_VALUE_CHANGE|GUICFLAG_SEL_CHANGE);

	if (DrawnCategory != currentCat || !flags)
	{
		register const char *	name;

		ptr = 0;
		x = area->Box.Left;
		y = area->Box.Top;
		NumCatLines = 1;
		box.Width = CatBoxWidth;
		GuiTextSetSmall(GuiApp, MainWin);

		while ((ptr = getStyleCategory(ptr)))
		{
			if (y + BoxHeight > area->Box.Bottom) break;
			if (x + CatBoxWidth > area->Box.Right)
			{
				x = area->Box.Left;
				y += BoxHeight;
				NumCatLines++;
			}

			if (!(flags & GUICFLAG_VALUE_CHANGE) || ptr == currentCat || ptr == DrawnCategory)
			{
				name = getStyleCategoryName(ptr);

				// Highlight if the currently selected style Category
				box.X = x + 1;
				box.Y = y + 1;
				box.Width = CatBoxWidth - 1;
				box.Height = BoxHeight - 1;
				GuiWinRect(GuiApp, &box, currentCat == ptr ? GUICOLOR_RED | GUIBORDERCOLOR(GUICOLOR_BLACK) : GUICOLOR_PINK | GUIBORDERCOLOR(GUICOLOR_BLACK));
				set_color_black();

				// Display the style Category name
				box.X++;
				box.Y++;
				drawGridName(&box, name);
			}

			// Next box position
			x += CatBoxWidth;
		}

		if (flags) flags = GUICFLAG_VALUE_CHANGE;
	}

	// ======================= Draw the style names in the current Category
	GuiTextSetLarge(GuiApp, MainWin);
	ptr = 0;
	y = (NumCatLines * BoxHeight) + area->Box.Top;
	x = area->Box.Left;
	if (flags & GUICFLAG_VALUE_CHANGE)
	{
		box.X = x;
		box.Y = y;
		box.Width = area->Box.Right - x;
		box.Height = (area->Box.Bottom - box.Y) + 1;
		GuiWinRect(app, &box, 0);
		box.Width = StylesBoxWidth;
	}

	while ((ptr = getStyle(ptr)))
	{
		uint32_t		color;

		if (!(flags & GUICFLAG_SEL_CHANGE) || currentStyle == ptr || DrawnStyle == ptr)
		{
			// Highlight if the currently selected style
			color = GUIBORDERCOLOR(GUICOLOR_BLACK)|GUIRECT_COLOR_BLANK;
			if (currentStyle == ptr) color = GUIBORDERCOLOR(GUICOLOR_BLACK)|GUICOLOR_GOLD;

			box.X = x + 1;
			box.Y = y + 1;
			box.Width = StylesBoxWidth - 1;
			box.Height = BoxHeight - 1;
			GuiWinRect(app, &box, color);

			// Display the style name
			set_color_black();
			box.X = x;
			drawGridName(&box, getStyleName(ptr));
		}

		// Next box position
		x += StylesBoxWidth;

		// Go to next row if we're at the right area edge
		if (x + StylesBoxWidth > area->Box.Right)
		{
			y += BoxHeight;
			if (y + BoxHeight > area->Box.Bottom) goto out;
			x = area->Box.Left;
		}
	}

out:
	if (GuiApp->Command == GUICMD_RESIZE)
	{
		if (!(x = (area->Box.Right - area->Box.Left) / StylesBoxWidth)) x = 1;
		ctl->Height = (BoxHeight * (
			(MostStyles / x) +
			((MostStyles % x) ? 1 : 0) +
			NumCatLines));
	}
	}

	DrawnCategory = currentCat;
	DrawnStyle = currentStyle;
	return 0;
}

static uint32_t ctl_set_style(register GUICTL * ctl)
{
	register GUIAPPHANDLE	app;
	register unsigned char	boxNum, line;
	uint32_t						mask;

	app = GuiApp;
	line = app->Mouse.Y / BoxHeight;
	mask = CTLMASK_NONE;

	// First row(s) is the style Categories
	if (line < NumCatLines)
	{
		boxNum = ((ctl->Width / CatBoxWidth) * line) + (app->Mouse.X / CatBoxWidth);
		mask = selectStyleCategory(boxNum);
	}
	// User clicked on a style name
	else
	{
		// Figure out which box user clicked upon
		boxNum = ((ctl->Width / StylesBoxWidth) * (line - NumCatLines)) + (app->Mouse.X / StylesBoxWidth);
		mask = selectStyle(boxNum, GUITHREADID);
	}

	GuiCtlUpdate(GuiApp, MainWin, ctl, GUIUPDATE_SELECTION);

	return mask;
}

/********************* calcMinBox() ********************
 * Calculates the width required to display the longest
 * style name.
 */

static uint32_t cmpStyleNameLen(const char * name, uint32_t width)
{
	register char *	name2;
	register int32_t	tempwidth;
	register char		chr;

	name2 = (char *)name;
	while ((chr = *name2) && chr != '_') ++name2;
	*name2 = 0;
again:
	tempwidth = GuiTextWidth(GuiApp, MainWin, name);
	if (tempwidth > width) width = tempwidth;
	if (chr)
	{
		*name2++ = '_';
		name = name2;
		chr = 0;
		goto again;
	}

	return width;
}

void calcMinBox(register unsigned char allFlag)
{
	register uint32_t			boxWidth;

	if (allFlag)
	{
		register void *			catptr;
		register uint32_t			catboxWidth;

		boxWidth = catboxWidth = MostStyles = 0;
		catptr = 0;
		while ((catptr = getStyleCategory(catptr)))
		{
			register void *		styleptr;

			GuiTextSetSmall(GuiApp, MainWin);
			catboxWidth = cmpStyleNameLen(getStyleCategoryName(catptr), catboxWidth);

			if ((styleptr = getFirstStyle(catptr)))
			{
				register unsigned char	mostStyles;

				mostStyles = 0;
				do
				{
					catboxWidth = cmpStyleNameLen(getStyleName(styleptr), catboxWidth);
				} while ((styleptr = getStyle(styleptr)));

				GuiTextSetLarge(GuiApp, MainWin);
				styleptr = getFirstStyle(catptr);
				do
				{
					mostStyles++;

					boxWidth = cmpStyleNameLen(getStyleName(styleptr), boxWidth);
				} while ((styleptr = getStyle(styleptr)));
				if (MostStyles < mostStyles) MostStyles = mostStyles;
			}
		}

		CatMinBoxWidth = catboxWidth + (GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH) / 2);
		StylesMinBoxWidth = boxWidth + (GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH) / 2);

		BoxHeight = (GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT) * 2) + 2;
	}

	{
	register const void *	pgmPtr;
	register uint32_t			boxWidth;

	GuiTextSetLarge(GuiApp, MainWin);

	pgmPtr = 0;
	boxWidth = 0;
	while ((pgmPtr = getNextInstrument(pgmPtr, MUSICIAN_SOLO)))
		boxWidth = cmpStyleNameLen(getInstrumentName(pgmPtr), boxWidth);

	PatchMinBoxWidth = boxWidth + (GuiGetMetric(GuiApp, GUIMETRIC_CHARWIDTH) / 2);
	}
}
















// ==================================
// SongSheet

#ifndef NO_SONGSHEET_SUPPORT

static void songstyle_msg_handler(void)
{
	register GUICTL *		ctl;

	ctl = GuiApp->SelectedCtl;
	if (GuiMsgIsPreset(GuiApp->Command))
	{
		if (GuiApp->SelectedSubCtl != GUIBTN_OK) SelStyle = 0;
		else
		{
			// Force any patch btn/list control to be completedly resynced/redrawn
			DrawnCategory = DrawnStyle = 0;
			SelStyle = getCurrentStyle();
			ctl_update_full_ctl(ctl);
		}
		ReturnFunc();
	}

	else if (GuiMsgIsMouseLeftClick(GuiApp->Command))
	{
		// Convert Mouse X/Y to the styles grid box # clicked upon. Then select the
		// style for that box
		ctl_set_style(ctl);
	}
}

void present_styles(void)
{
	GuiApp->WinInfo.Options = GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;
	GuiApp->WinInfo.ControlsList = &SongStyleSelCtls.Ctl;
	GuiApp->WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW|GUIBTN_CANCEL_SHOW;
	GuiApp->WinInfo.Banner.Text = "Choose style";
	GuiApp->WinInfo.Banner.Color = GUICOLOR_PURPLE;
	GuiMsgFunc = &songstyle_msg_handler;
	init_setup_panel(GUI_WIN_SET_BANNER_COLOR|GUI_WIN_SET_BANNER_TEXT|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_CONTROLS);

	DrawnCategory = DrawnStyle = 0;
}

#endif










// ==================================
// Tempo display

/******************* ctl_set_tapTempo() ******************
 * Operates the "Tempo tap" button.
 */

static uint32_t ctl_set_tapTempo(register GUICTL * ctl)
{
	register GUICTL *			tempoCtl;
	register uint32_t			tapTempo;
	uint32_t						tempMask;
	GUIBOX						box;

	GuiApp->Window = MainWin;

	if ((ctl = CurrentPanelCtls[CTLID_TAPTEMPO]))
	{
		GuiApp->SelectedCtl = ctl;
		GuiCtlGetPlacement(GuiApp, &box);
//		tempMask = GUIWIN_OPT_RAW_MOUSE|GUIWIN_OPT_RAW_KEY;
	}

	// Get current time
	tapTempo = GuiAppGetValue(GuiApp, GUI_APP_GET_CLOCK);

	if (!(tempoCtl = CurrentPanelCtls[CTLID_TEMPO])) tempoCtl = CurrentPanelCtls[CTLID_TAPTEMPO];

	// Do our msg loop here, with raw input
	GuiApp->WinInfo.Options = GUIWIN_OPT_RAW_MOUSE|GUIWIN_OPT_RAW_KEY;
	GuiWinSetValue(GuiApp, GUI_WIN_SET_OPTIONS);

	// Ignore signals from other threads
	tempMask = ShownCtlsMask;
	ShownCtlsMask = 0;

	GuiApp->AppInfo.TimeOut = 5000;
	GuiApp->AppInfo.OneShot = NumOfTaps = 0;
	GuiAppSetValue(GuiApp, GUI_APP_SET_TIMEOUT|GUI_APP_SET_ONESHOT);

	goto nexttime;

	while (GuiAppGetMsg(GuiApp) >= 0)
	{
		register uint32_t	amt;

		switch (GuiMsgAction(GuiApp->Command))
		{
			case GUIMSG_ACTION_CLICK:
			{
				if (ctl)
				{
					// If a click on our tap button, figure in the current time
					if (GuiApp->Mouse.AbsY < box.Top || GuiApp->Mouse.AbsY >= box.Bottom ||
						GuiApp->Mouse.AbsX < box.Left || GuiApp->Mouse.AbsX >= box.Right)
					{
						break;
					}
				}
			}

			case GUIMSG_ACTION_SPACE:
			{
nexttime:	if (++NumOfTaps >= 4)
				{
					amt = (60000 * (4-1)) / (GuiAppGetValue(GuiApp, GUI_APP_GET_CLOCK) - tapTempo);
					if (amt > 10 && amt <= 255)
					{
						while (lockTempo(GUITHREADID) != GUITHREADID) usleep(500);
						set_bpm(amt);
						unlockTempo(GUITHREADID);
					}
					goto out;
				}

				// Display the next tap
				// Display taps in tempo button if found, otherwise in tap button
				if (tempoCtl) ctl_update_full_ctl(tempoCtl);

				break;
			}

			case GUIMSG_ACTION_ESC:
			case GUIMSG_ACTION_WINDOW_CLOSE:
				goto out;
		}
	}

out:
	NumOfTaps = 0;
	ShownCtlsMask = tempMask;

	GuiApp->AppInfo.TimeOut = 0;
	GuiAppSetValue(GuiApp, GUI_APP_SET_TIMEOUT);

	if (tempoCtl) ctl_update_full_ctl(tempoCtl);
	set_mainwin_opts();
	GuiWinSetValue(GuiApp, GUI_WIN_SET_OPTIONS);

	return 0;
}

static int32_t tempo_label(void * appdata, GUIAPPHANDLE app)
{
	register GUICTL *			tempoCtl;
	register char *			to;
	register unsigned char	tempo;

	tempoCtl = GuiApp->SelectedCtl;
	tempo = (((GUICTLFUNCS_EX *)(tempoCtl->Ptr)) - &UserGui[0]);
	to = (char *)GuiApp->Buffer;

	if (GuiApp->Command & GUICMD_GET_STR_WIDTH)
	{
		if (tempo == CTLID_TEMPO)
		{
			tempo = 255;
			goto longest;
		}

chklong:
		GuiApp->Buffer = TapStr;
		goto ret0;
	}

	if (GuiApp->Command & GUICMD_GET_STR)
	{
		if (NumOfTaps)
		{
			if (tempoCtl == CurrentPanelCtls[CTLID_TAPTEMPO] && CurrentPanelCtls[CTLID_TEMPO]) goto chklong;
			strcpy(to, &PlayStr[4 - NumOfTaps]);
		}
		else
		{
			if (tempoCtl == CurrentPanelCtls[CTLID_TAPTEMPO]) goto chklong;
			tempo = set_bpm(0);

longest:	to[0] = to[1] = ' ';
			if (tempo >= 100)
			{
				to[0] = (tempo / 100) + '0';
				to[1] = '0';
				tempo %= 100;
			}
			if (tempo >= 10)
			{
				to[1] = (tempo / 10) + '0';
				tempo %= 10;
			}
			to[2] = tempo + '0';
			strcpy(&to[3], "\nBPM");
		}
	}

ret0:
	return 0;
}

/******************* doTempoNumpad() ******************
 * Shows/operates the "Enter tempo" number pad screen.
 */

unsigned char * doTempoNumpad(register char initValue, unsigned char * ret)
{
	register int32_t		value;

	if (!doNumeric("Enter tempo BPM", initValue, 255))
	{
		value = GuiApp->NumpadValue;
		if (value >= 20 && value < 256)
		{
			// Songsheet editor wants a tempo val
			if (ret)
			{
				*ret = (unsigned char)value;
				return ret;
			}

			if (lockTempo(GUITHREADID))
				set_bpm((unsigned char)value);
			unlockTempo(GUITHREADID);
		}
	}

	return 0;
}

/******************** ctl_set_tempo() ********************
 * Sets the current tempo.
 */

static uint32_t ctl_set_tempo(register GUICTL * ctl)
{
	doTempoNumpad(0, 0);
	return CTLMASK_NONE;
}

static uint32_t ctl_set_ritard(register GUICTL * ctl)
{
	set_ritard_or_accel(ctl->Label == RitardStr ? PLAYFLAG_RITARD : PLAYFLAG_ACCEL, 48);
	return CTLMASK_NONE;
}


/* Called by MIDI IN thread to get the appropriate update mask for tempo tap ctl */
uint32_t get_tempo_mask(void)
{
	register uint32_t		mask;

	mask = 0;
	if (CurrentPanelCtls[CTLID_TAPTEMPO]) mask = CTLMASK_TAPTEMPO;
	if (CurrentPanelCtls[CTLID_TEMPO]) mask = CTLMASK_TEMPO;
	return mask;
}










/******************* play_button_label() ********************
 * Updates the play button label (Stop, Play, Ending,
 * or CountOff).
 *
 * app = 0 if caller wants longest label.
 */

int32_t play_button_label(void * appdata, GUIAPPHANDLE app)
{
	register GUICTL_PUSH *	ctl;
	register const char *	ptr;

	ctl = (GUICTL_PUSH *)app->SelectedCtl;
	if (app->Command & GUICMD_GET_STR_WIDTH)
		goto wide;

	if (app->Command & GUICMD_GET_STR)
	{
		ctl->Ctl.Color = PlaySelColor;

		if (BeatInPlay)
		{
			if (getCurrVariationNum(VARIATION_INPLAY) == VARIATION_ENDING)
wide:			ptr = "Ending...";

			// Display count off?
			else
				ptr = (CountOff ? &PlayStr[4 - CountOff] : "Stop");
		}
		else
		{
			ctl->Ctl.Color = PlayNormColor;
			ptr = "PLAY";
		}

		app->Buffer = ptr;
	}

	return 0;
}

static uint32_t ctl_set_play(register GUICTL * ctl)
{
	play_beat(0, GUITHREADID);

	// beat play thread signals when to update, so tell
	// main thread not to do it now
	return CTLMASK_NONE;
}

void set_play_btn(register GUICTL * btn)
{
	ShownCtlsMask &= ~CTLMASK_PLAY;
	if ((CurrentPanelCtls[CTLID_PLAY] = btn)) ShownCtlsMask |= CTLMASK_PLAY;
}


/******************* ctl_update_vol_boost() *******************
 * Updates the "Vol Boost" checkbox.
 */

static uint32_t ctl_update_volboost(register GUICTL * ctl)
{
	return (RobotInfo[MUSICIAN_SOLO].Flags & ROBOTINFO_VOLBOOST) != 0;
}

static uint32_t ctl_set_volboost(register GUICTL * ctl)
{
	set_vol_boost(&RobotInfo[MUSICIAN_SOLO], ((GUICTL_CHECK *)ctl)->SelectMask, GUITHREADID);
	return 0;
}

void setAppFlags(register unsigned char flag, register unsigned char val)
{
	TempFlags &= ~flag;

	// If Setup screen, then alter AppFlags3, which gets permanently
	// saved to the config file
	if (!isMainScreen())
	{
		AppFlags3 &= ~flag;
		if (val) AppFlags3 |= flag;
		SaveConfigFlag |= SAVECONFIG_OTHER;
	}
	// Otherwise just alter the temporary flags that last only
	// while the program runs
	if (val) TempFlags |= flag;
}


void testAppFlags(register GUICTL_CHECK * ctl, register unsigned char flag)
{
	flag &= (isMainScreen() ? TempFlags : AppFlags3);
	ctl->SelectMask = (flag != 0 ? 1 : 0);
}





/********************** ctl_update_pad() **********************
 * Updates the current background pad (None, Strings,
 * Brass, or Organ).
 */

static uint32_t ctl_update_pad(register GUICTL * ctl)
{
	return getPadPgmNum();
}

static uint32_t ctl_set_pad(register GUICTL * ctl)
{
	return changePadInstrument(GuiApp->SelectedSubCtl | ((uint32_t)GUITHREADID << 24));
}


static uint32_t ctl_set_panic(register GUICTL * ctl)
{
	return allNotesOff(GUITHREADID);
}



/***************** ctl_update_accompmute() *****************
 * Updates the "Bass/Gtr" checkbox.
 */

static uint32_t ctl_update_accompmute(register GUICTL * ctl)
{
	return ((TempFlags & (APPFLAG3_NOGTR|APPFLAG3_NOBASS)) == (APPFLAG3_NOGTR|APPFLAG3_NOBASS)) ? 0 : 1;
}
static uint32_t ctl_set_accompmute(register GUICTL * ctl)
{
	return mute_robots(ACCOMP_TOGGLE|APPFLAG3_NOPAD|APPFLAG3_NOBASS|APPFLAG3_NOGTR, GUITHREADID);
}

static uint32_t ctl_update_master_vol(register GUICTL * ctl)
{
	return getMasterVol();
}

static void store_master_vol(register int32_t vol)
{
	if (vol <= 100)
		setMasterVol((unsigned char)vol);
	if (!isMainScreen())
	{
		SaveConfigFlag |= SAVECONFIG_OTHER;
		doSetupScreen();
	}
	else
		showMainScreen();
}

static uint32_t ctl_set_master_vol(register GUICTL * ctl)
{
	if (GuiApp->Command & GUIMSG_TYPE_MOUSE_DBLCLICK)
	{
		if (!doNumeric("Enter master mix volume", 0, 100))
			store_master_vol(GuiApp->NumpadValue);
		return 0;
	}

	if (!isMainScreen()) SaveConfigFlag |= SAVECONFIG_OTHER;
	return setMasterVol(((GUICTL_ARROWS *)ctl)->Value);
}

static unsigned char RoboNum;

static uint32_t store_vol(register int32_t value)
{
	register uint32_t result;

	result = 0;
	if (value <= 100)
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
		result = setInstrumentVol(&RobotInfo[RoboNum], value, GUITHREADID);
#else
		result = setInstrumentVol(&RobotInfo[RoboNum], value);
#endif
	if (!isMainScreen())
	{
		SaveConfigFlag |= SAVECONFIG_OTHER;
		doSetupScreen();
	}
	else
		showMainScreen();
	return result;
}

static uint32_t ctl_update_vol(register GUICTL * ctl)
{
	register ROBOT_INFO *	robotInfo;
	register unsigned char	roboNum;

	roboNum = ((GUICTLFUNCS_EX *)(ctl->Ptr))->PlayerNeeded - 1;
	robotInfo = &RobotInfo[roboNum];
	if (robotInfo->PlayDev)
	{
		register unsigned char	maxvol;

		// Internal synth vol is 0 to 100. MIDI is 0 to 127
		maxvol = (robotInfo->PlayDev->DevType >= DEVTYPE_RAWMIDI) ? 127 : 100;
		((GUICTL_ARROWS *)ctl)->Range.High = maxvol;
		if (robotInfo->Volume >= maxvol)
		{
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
			setInstrumentVol(robotInfo, maxvol, GUITHREADID);
#else
			setInstrumentVol(robotInfo, maxvol);
#endif
		}
	}

	return robotInfo->Volume;
}

static uint32_t ctl_set_vol(register GUICTL * ctl)
{
	register ROBOT_INFO *	robotInfo;
	register unsigned char	roboNum;

	roboNum = ((GUICTLFUNCS_EX *)(ctl->Ptr))->PlayerNeeded - 1;
	robotInfo = &RobotInfo[roboNum];
	if (robotInfo->PlayDev)
	{
		if (GuiApp->Command & GUIMSG_TYPE_MOUSE_DBLCLICK)
		{
			RoboNum = roboNum;
			sprintf((char *)TempBuffer + 128, "Enter mix volume for %s", getMusicianName(roboNum));
			if (!doNumeric((char *)TempBuffer + 128, 0, 100))
				return store_vol(GuiApp->NumpadValue);
			return 0;
		}

		if (!isMainScreen()) SaveConfigFlag |= SAVECONFIG_OTHER;

#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
		return setInstrumentVol(robotInfo, ((GUICTL_ARROWS *)ctl)->Value, GUITHREADID);
#else
		return setInstrumentVol(robotInfo, ((GUICTL_ARROWS *)ctl)->Value);
#endif
	}

	return CTLMASK_NONE;
}

const GUICTLFUNCS * getVolCtlDataPtr(register unsigned char musicianNum)
{
	register const GUICTLFUNCS_EX *	ptr;

	ptr = &UserGui[0];
	while (musicianNum--) ptr++;
	return (GUICTLFUNCS *)ptr;
}





// ============ Reverb Volume Ctl

#ifndef NO_REVERB_SUPPORT
static uint32_t ctl_update_rev_vol(register GUICTL * ctl)
{
	return setReverbVol(0xff);
}

static void store_reverb_vol(register int32_t value)
{
	if (value <= 100)
		setReverbVol((unsigned char)value);
	if (!isMainScreen())
	{
		SaveConfigFlag |= SAVECONFIG_OTHER;
		doSetupScreen();
	}
	else
		showMainScreen();
}

static uint32_t ctl_set_rev_vol(register GUICTL * ctl)
{
	if (GuiApp->Command & GUIMSG_TYPE_MOUSE_DBLCLICK)
	{
		if (!doNumeric("Enter mix volume for reverb", 0, 100))
			store_reverb_vol(GuiApp->NumpadValue);
		return 0;
	}
	if (!isMainScreen()) SaveConfigFlag |= SAVECONFIG_OTHER;
	return setReverbVol(((GUICTL_ARROWS *)ctl)->Value);
}

// ============ Reverb Mute Ctl

static uint32_t ctl_update_reverb_sw(register GUICTL * ctl)
{
	return (APPFLAG3_NOREVERB & (isMainScreen() ? TempFlags : AppFlags3)) == 0;
}

static uint32_t ctl_set_reverb_sw(register GUICTL * ctl)
{
	register unsigned char	flags;

	flags = isMainScreen() ? TempFlags : AppFlags3;

	// Is reverb not on?
	if (flags & APPFLAG3_NOREVERB)
	{
		flags &= ~APPFLAG3_NOREVERB;

		// If enabling it via the Setup->General screen, then load the reverb
		if (!isMainScreen())
		{
			AppFlags3 = flags;
			if (loadReverb()) return 0;
			setReverbRate();
		}

good:	TempFlags = flags;
		if (!isMainScreen())
		{
			SaveConfigFlag |= SAVECONFIG_OTHER;
			updateReverbCtls();
		}
		return CTLMASK_REVERBMUTE;
	}

	// Turn it off. If SETUP screen, unload it
	flags |= APPFLAG3_NOREVERB;
	if (!isMainScreen())
	{
		AppFlags3 = flags;
		unloadReverb();
	}

	goto good;
}
#endif




static uint32_t ctl_set_cycle(register GUICTL * ctl)
{
	setAppFlags(APPFLAG3_NOVARCYCLE, ((GUICTL_CHECK *)ctl)->SelectMask);
	return CTLMASK_CYCLEVARIATION;
}

static uint32_t ctl_update_cycle(register GUICTL * ctl)
{
	register unsigned char	flag;

	flag = APPFLAG3_NOVARCYCLE & (isMainScreen() ? TempFlags : AppFlags3);
	return (flag != 0 ? 1 : 0);
}




// ============ Drum/Bass/Guitar/Pad/Accomp Mute Ctls

static uint32_t ctl_update_robot_mute(register GUICTL * ctl)
{
	return ((TempFlags & (APPFLAG3_NODRUMS << (((GUICTLFUNCS_EX *)(ctl->Ptr))->PlayerNeeded - 1))) ? 0 : 1);
}

static uint32_t ctl_set_robot_mute(register GUICTL * ctl)
{
	register uint32_t				mask;
	register unsigned char		roboNum;

	roboNum = ((GUICTLFUNCS_EX *)(ctl->Ptr))->PlayerNeeded - 1;
	mask = mute_robots(ACCOMP_TOGGLE | (APPFLAG3_NODRUMS << roboNum), GUITHREADID);
	TempFlags |= (AppFlags3 & (APPFLAG3_NOPAD|APPFLAG3_NOBASS|APPFLAG3_NOGTR|APPFLAG3_NODRUMS));
	return mask;
}










static uint32_t ctl_update_autostart(register GUICTL * ctl)
{
	return (TempFlags & TEMPFLAG_AUTOSTART) ? 1 : 0;
}

static uint32_t ctl_set_autostart(register GUICTL * ctl)
{
	TempFlags &= ~TEMPFLAG_AUTOSTART;
	if (((GUICTL_CHECK *)ctl)->SelectMask)	TempFlags |= TEMPFLAG_AUTOSTART;
	return CTLMASK_AUTOSTART;
}





/***************** ctl_update_transpose() ******************
 * Updates the current transposition amount.
 */

static uint32_t ctl_update_transpose(register GUICTL * ctl)
{
	return (!isMainScreen() ? setConfigTranspose(0xFF) : setTranspose(0xFF, GUITHREADID));
}

/******************** ctl_set_transpose() *******************
 * Handles the transpose spin button.
 */

static uint32_t ctl_set_transpose(register GUICTL * ctl)
{
	setTranspose(((GUICTL_ARROWS *)ctl)->Value, GUITHREADID);
	if (!isMainScreen())
	{
		setConfigTranspose(((GUICTL_ARROWS *)ctl)->Value);
		SaveConfigFlag |= SAVECONFIG_OTHER;
	}
	return CTLMASK_TRANSPOSE;
}



/****************** blink_variation() **************
 * Called by GUI thread's msg loop, whenever the timer
 * runs out, to blink the variation button.
 */

static void blink_variation(void)
{
	register unsigned char	varNum, playingVar;
	register GUICTL *			variationCtl;

	if ((variationCtl = CurrentPanelCtls[CTLID_VARIATION]))
	{
		while (lockVariation(GUITHREADID) != GUITHREADID) usleep(100);
		varNum = getCurrVariationNum(VARIATION_USER) & ~0x80;
		playingVar = getCurrVariationNum(VARIATION_INPLAY) & ~0x80;
		unlockVariation(GUITHREADID);

		// If the beat thread has finally begun playing the user's
		// variation selection, we can stop the blinking. Otherwise
		// it's time to blink by flipping the btn's background color
		if (varNum != playingVar)
		{
			// Flip the background color
			VariationColor = (VariationColor == VariationSelColor ? VariationNormColor : VariationSelColor);
		}
		else
		{
			// Stop the timer, and disable blinking
			GuiApp->AppInfo.TimeOut = VariationBlink = 0;
			GuiAppSetValue(GuiApp, GUI_APP_SET_TIMEOUT);
			VariationColor = VariationSelColor;
		}

		if (++varNum >= VARIATION_INTRO+1) varNum = 0;
	//	UpdateCtlsMask &= ~CTLMASK_VARIATION;
		GuiCtlUpdate(GuiApp, MainWin, variationCtl, GUIUPDATE_VALUE | GUIUPDATE_SUB_ID(varNum));
	}
	else
	{
		GuiApp->AppInfo.TimeOut = VariationBlink = 0;
		GuiAppSetValue(GuiApp, GUI_APP_SET_TIMEOUT);
	}
}

/******************* setVariationBlink() *******************
 * Called by Beat Play or GUI thread to determine whether to
 * enable/disable blinking the variation button.
 */

void setVariationBlink(register unsigned char on_off, register unsigned char threadId)
{
	register GUICTL *		variationCtl;

	if ((variationCtl = CurrentPanelCtls[CTLID_VARIATION]))
	{
		if (on_off)
		{
			GuiApp->AppInfo.TimeOut = 500;
			GuiApp->AppInfo.OneShot = 0;
		}
		else
			GuiApp->AppInfo.TimeOut = 0;

		VariationBlink = on_off;
		VariationColor = VariationSelColor;
		GuiAppSetValue(GuiApp, GUI_APP_SET_TIMEOUT);
		if (threadId != BEATTHREADID) ctl_update_variation(variationCtl);
	}
}

/******************* ctl_update_variation() *******************
 * Updates the current variation (Intro, Verse, Chorus,
 * or Bridge).
 */

static uint32_t ctl_update_variation(register GUICTL * ctl)
{
	GuiCtlUpdate(GuiApp, MainWin, ctl, GUIUPDATE_SUB_MASK(0x0f) | GUIUPDATE_VALUE);
	return 0xff;
}



static int32_t variation_label(void * appdata, GUIAPPHANDLE app)
{
	register const char *	ptr;

	if (GuiApp->Command & GUICMD_GET_STR_WIDTH)
	{
		ptr = &VariationStr[19];
		goto wide;
	}

	if (GuiApp->Command & GUICMD_GET_STR)
	{
		register unsigned char	test;

		// Put Intro button first
		if (!(test = GuiApp->StrCount))
		{
			test = VARIATION_INTRO;
			ptr = &VariationStr[0];
			goto intro;
		}

		test--;

		// If this variation doesn't exist for the current style, then omit the button
		// NOTE: Intro always exists
		if (!isVariation(test, 0))
		{
			register char *	str;

			str = (char *)GuiApp->Buffer;
			str[0] = ' ';
			str[1] = 0;
		}
		else
		{
			ptr = &VariationStr[6];
			while (test--)
			{
				while (*ptr++);
			}
			test = GuiApp->StrCount - 1;

intro:	if (GuiApp->Command & GUICMD_GET_COLOR)
				GuiApp->SelectedCtl->Color = (test != (getCurrVariationNum(VARIATION_USER) & ~0x80) ? VariationNormColor : VariationColor);
wide:		GuiApp->Buffer = ptr;
		}
	}

	return 0;
}

static uint32_t ctl_set_variation(register GUICTL * ctl)
{
	register unsigned char variNum, oldVariNum, index;

	index = GuiApp->SelectedSubCtl;
	if (!index) variNum = 3;
	else variNum = index - 1;
	while (lockVariation(GUITHREADID) != GUITHREADID) usleep(500);
	oldVariNum = getCurrVariationNum(VARIATION_USER) & ~0x80;
	// note setStyleVariation unlocks
	if (setStyleVariation(variNum, GUITHREADID) && oldVariNum != variNum)
		ctl_update_variation(ctl);

	return CTLMASK_NONE;
}






#ifndef NO_SONGSHEET_SUPPORT

/****************** ctl_update_songsheet() *****************
 * Updates the "Song Sheet" selection button.
 */

static uint32_t ctl_update_songsheet(register GUICTL * ctl)
{
	if (GuiCtlTypeIsNot(ctl, GUI_LIST_TYPE))
	{
		ctl->Color = (isSongsheetActive() ? (GUICOLOR_RED << 4) | GUICOLOR_GRAY : (GUICOLOR_BLACK << 4) | GUICOLOR_GRAY);
		return 0;
	}
	return getSongSheetItemNum((GUICTL_LIST *)ctl);
}

// For songsheet btn
static uint32_t ctl_set_songsheet(register GUICTL * ctl)
{
	register uint32_t	result;

	// If there's also a SongSheet list ctl, then regard this click as
	// turning off the current sheet
	if (!CurrentPanelCtls[CTLID_SONGSHEETLIST])
	{
off:	ReturnFunc = &showMainScreen;
		result = selectSongSheet(0xff, GUITHREADID);
		ctl->Color = (isSongsheetActive() ? (GUICOLOR_RED << 4) | GUICOLOR_GOLD : (GUICOLOR_BLACK << 4) | GUICOLOR_GRAY);
		return result & ~CTLMASK_SONGSHEET;
	}
	else if (isSongsheetActive())
		goto off;
	return CTLMASK_NONE;
}

static uint32_t ctl_set_songsheet_list(register GUICTL * ctl)
{
	if (GuiMsgAction(GuiApp->Command) == GUIMSG_ACTION_LIST_DONE)
		return selectSongSheet(GuiApp->ListValue + 1, GUITHREADID);
	return CTLMASK_NONE;
}

/********************* draw_songsheets() *********************
 * Called by GUI thread to draw SongSheets grid.
 */

int32_t draw_songsheets(void * appdata, GUIAPPHANDLE app)
{
	register void *		ptr;

	if (GuiApp->Command & GUICMD_GET_MIN_HEIGHT)
		GuiApp->SelectedCtl->Height = GuiGetMetric(GuiApp, GUIMETRIC_LINEHEIGHT);

	if (GuiApp->Command & GUICMD_RESIZE)
		GuiApp->SelectedCtl->Height = GuiApp->Area->Box.Bottom - GuiApp->Area->Box.Top;

	if (GuiApp->Command & GUICMD_DRAW)
	{
		if ((ptr = getNextSongSheet(0)))
		{
			do
			{
				if (GuiListDrawItem(app, getSongSheetName(ptr))) break;
			} while ((ptr = getNextSongSheet(ptr)));
		}
	}

	return 0;
}

#endif











static void refresh_time_ctl(void)
{
	if (CurrentPanelCtls[CTLID_CLOCK]) ctl_update_full_ctl(CurrentPanelCtls[CTLID_CLOCK]);
}

static int32_t time_label(void * appdata, GUIAPPHANDLE app)
{
	struct tm *					time_ptr;
	time_t						mytime1;
	register unsigned char	currentHour, currentMin;

	if (GuiApp->Command & GUICMD_GET_STR_WIDTH)
	{
		currentHour = 12;
		currentMin = 59;
		goto wide;
	}

	if (GuiApp->Command & GUICMD_GET_STR)
	{
		mytime1 = time(0);
		time_ptr = localtime(&mytime1);

		currentHour = time_ptr->tm_hour;
		if (currentHour >= 12) currentHour -= 12;
		if (!currentHour) currentHour = 12;
		currentMin = time_ptr->tm_min;
wide:	sprintf((char *)GuiApp->Buffer, "%2d:%02d", currentHour, currentMin);
	}

	return 0;
}





static uint32_t ctl_set_robot_list(register GUICTL * ctl)
{
	register unsigned char	boxNum, roboNum;
	register uint32_t			mask;

	roboNum = ((GUICTLFUNCS_EX *)(ctl->Ptr))->PlayerNeeded - 1;
	boxNum = (((ctl->Width / PatchBoxWidth) * (GuiApp->Mouse.Y / BoxHeight)) + (GuiApp->Mouse.X / PatchBoxWidth));
	if (roboNum != MUSICIAN_PAD)
	{
sel:	mask = setInstrumentByNum(&RobotInfo[roboNum], ((!roboNum || roboNum > MUSICIAN_PAD) ? (SETINS_BYINDEX|(GUITHREADID<<24)) : (SETINS_BYINDEX|SETINS_SHOWHIDDEN|(GUITHREADID<<24))) | boxNum);
upd:	if (mask) GuiCtlUpdate(GuiApp, MainWin, ctl, GUIUPDATE_SELECTION);
		return mask;
	}

	if (!boxNum)
	{
		 mask = changePadInstrument(((uint32_t)GUITHREADID << 24)) ? (CTLMASK_BACKINGPAD|CTLMASK_PADLIST) : 0;
		 goto upd;
	}
	boxNum--;
	goto sel;
}





uint16_t get_list_value(register GUICTL * ctl)
{
	return ((GUICTL_LIST *)ctl)->List.CurrItemNum;
}





/**************** handle_ctl_click() ***************
 * Handles a click on some ctl.
 */

void handle_ctl_click(void)
{
	register GUICTL *				ctl;

	ctl = GuiApp->SelectedCtl;

	// If no ptr, then the ctl doesn't have any user input
	if (ctl->Ptr)
	{
		register uint32_t				mask;

		mask = 0;

		// One of the ctls in a user-defined Window Layout?
		if ((GUICTLFUNCS_EX *)(ctl->Ptr) >= &UserGui[0] && (GUICTLFUNCS_EX *)(ctl->Ptr) < &UserGui[CTLID_COUNT])
		{
			register GUICTLFUNCS_EX *	data;

			data = ((GUICTLFUNCS_EX *)(ctl->Ptr));
			if (data->Funcs.SetFunc && (mask = data->Funcs.SetFunc(ctl)))
			{
				register unsigned char		i;

				// Remove this ctl's bit from the mask since its value has already been
				// marked foe redraw by the GUI lib. If there are any remaining bits set, then these
				// represent other ctls whose values need to be updated as a result of whatever
				// this ctl's SetFunc did
				i = (unsigned char)(data - &UserGui[0]);
				if (i >= CTLID_DRUMBTN) i -= (CTLID_DRUMBTN - CTLID_DRUMLIST);
				if (i < 32) mask &= ~(1 << i);
			}
		}
		else
		{
			register GUICTLFUNCPTR * 	func;

			if (ctl->Flags & SETFUNC_ONLY_PTR)
			{
				if (GuiCtlTypeIs(ctl, GUI_PUSH_TYPE) && ((GUICTL_PUSH *)ctl)->NumOfLabels > 1)
				{
					register GUICTLFUNCPTR **	ptr;

					ptr = ((GUICTLFUNCPTR **)(ctl->Ptr));
					func = ptr[GuiApp->SelectedSubCtl];
				}
				else
					func = (GUICTLFUNCPTR *)(ctl->Ptr);
			}
			else
				func = ((GUICTLFUNCS *)(ctl->Ptr))->SetFunc;

			if (func) mask = func(ctl);
		}

		if (isMainScreen())
		{
			mask &= ~CTLMASK_SETCONFIGSAVE;
			if (mask) redraw_panel_ctls(mask);
		}
		else
		{
			if (mask & CTLMASK_SETCONFIGSAVE) SaveConfigFlag |= SAVECONFIG_OTHER;
		}

//		if (!(ctl->Flags & NO_DRAW_ON_CLICK)) ctl_update_full_ctl(ctl);
	}
}


static const char MainHelpStr[] = "The 12\x16 function keys\x11 select the\x12 first 12 styles\x11 under whichever category is shown. While holding the\x16 Ctrl\x11 key, the \
12 f keys select the\x12 next 12 styles\x11. While holding the\x16 Shift\x11 key, the 12 f keys select the\x12 first 12 categories\x11. While holding the\x16 Ctrl and Shift\x11 keys, \
the 12 f keys select the\x12 next 12 categories\x11.\n\nThe number\x16 keys 0 to 9\x11 let you directly\x12 enter a tempo\x11. Press the Enter key when done. \
The\x16 up and down\x11 arrows\x12 raise/lower\x11 the tempo. Holding the Ctrl key makes the arrows move faster. Alternately, you can hold the\x16 Shift key, and tap the Space \
bar 4 times\x11, at the desired speed for the tempo.\n\nClick the\x16 Left mouse\x11 button on the one octave piano to play a\x12 major chord\x11. Click the\x16 Right mouse\x11 to \
play a\x12 minor chord.\x16 Middle mouse\x11 plays a\x12 suspended 4th\x11. While holding the\x16 Ctrl\x11 key, the 3 mouse buttons play a\x12 major 7, minor 7, and dominant \
7,\x11 respectively. While holding the\x16 Shift\x11 key, the buttons\x12 play 9th chords\x11. While holding the\x16 Windows\x11 key, the left and middle buttons play\x12 augmented \
and diminished\x11 chords. Click in the\x16 empty space\x11 between the black piano keys, or press Esc,\x12 to mute the chord.\x11 Tip: You can simultaneously hold Shift and Ctrl for \
a 7th with 9th.\n\nPressing the\x16 + (plus)\x11 key\x12 transposes up.\x16 - (minus)\x11 key\x12 transposes down.\n\nThe\x16 End\x11 key plays a\x12 fill\x11. Pressing\x16 Ctrl + \
End\x11 plays a fill, then\x12 advances to the next variation\x11. Holding the Ctrl key while pressing number keys 1 to 4 select the verse, chorus, bridge, or intro variation.\n\n\
Pressing the\x16 Space bar\x12 starts/stops\x11 play. Ctrl + Space keys skip the count-off.\n\nPressing\x16 Tab\x11 jumps to the\x12 Setup\x11 screen. Holding the\x16 Shift\x11 key \
while pressing\x16 Tab\x11 moves between the other screens.\x16\n\nAlt + R\x11 turns reverb\x12 on/off\x11.";

static void showMainHelp(void)
{
	showHelpScreen(&MainHelpStr[0]);
//	showMainScreen();
}





#ifndef NO_QWERTY_PIANO
static const uint32_t KnownQwertyKeys = 0x015c02f9;
												// A  D  E  F  G  H  J   S  T  U  W  Y
static const unsigned char Qwerty[] = {36,28,39,29,31,33,35,38,30,34,37,32};
#endif

/******************** handle_panel_keypress() ********************
 * Handles user keyboard input in one of the Window Layout created
 * panels.
 */

static void handle_panel_keypress(void)
{
	register uint32_t keycode;

	keycode = GuiApp->Key.Key;

	if (keycode <= GUIMSG_ACTION_SPACE)
	{
		switch (keycode)
		{
			case GUIMSG_ACTION_END:
			{
				if (GUIMSG_FLAG_SHIFT & GuiApp->Qualifiers)
				{
					keycode = playFillAndAdvance(GUITHREADID);
					goto gui;
				}
				PlayFlags |= PLAYFLAG_FILLPLAY;
				goto out;
			}

			// ======= UP arrow key =======
			case GUIMSG_ACTION_UP:
			// ======= DOWN arrow key =======
			case GUIMSG_ACTION_DOWN:
			{
				if (lockTempo(GUITHREADID) == GUITHREADID)
				{
					register int32_t	bpm;

					// inc/dec tempo by 1 or 10
					bpm = ((GUIMSG_FLAG_CTRL & GuiApp->Qualifiers) ? 10 : 1);
					if (keycode != GUIMSG_ACTION_UP) bpm = -bpm;

					keycode = set_bpm(0);
					bpm += keycode;
					if (bpm < 20) bpm = 20;
					if (bpm > 255) bpm = 255;
					if (bpm != keycode)
					{
						set_bpm((unsigned char)bpm);
						unlockTempo(GUITHREADID);
						if (CurrentPanelCtls[CTLID_TEMPO]) ctl_update_full_ctl(CurrentPanelCtls[CTLID_TEMPO]);
						goto out;
					}
				}
				unlockTempo(GUITHREADID);
				goto out;
			}

			// ======= ESC =======
			case GUIMSG_ACTION_ESC:
			{
				// Tell Beat play thread stop playing bass/gtr/pad...
				if (GUIMSG_FLAG_SHIFT & GuiApp->Qualifiers)
				{
					// ... until user reenables accomp
					keycode = mute_robots(ACCOMP_TOGGLE|APPFLAG3_NOPAD|APPFLAG3_NOBASS|APPFLAG3_NOGTR, GUITHREADID);

				}
				// ... until user plays next chord
				else
					keycode = mute_playing_chord(GUITHREADID);
				goto gui;
			}

			// ======= SPACE =======
			case GUIMSG_ACTION_SPACE:
			{
				// Shift-SPACE is used to tap the tempo
				if (GUIMSG_FLAG_SHIFT & GuiApp->Qualifiers)
					ctl_set_tapTempo(0);

				// Play beat with/without count-off, or stop play
				else
					play_beat(((GUIMSG_FLAG_CTRL & GuiApp->Qualifiers) ? 1 : 0), GUITHREADID);
			}
		}
		goto out;
	}

	// If a function key, then use this to set the style
	if (keycode >= GUIMSG_ACTION_F1 && keycode <= GUIMSG_ACTION_F_LAST)
	{
		keycode -= GUIMSG_ACTION_F1;
		if ((GUIMSG_FLAG_CTRL|GUIMSG_FLAG_ALT) & GuiApp->Qualifiers)
		{
			keycode += 12;
			if (GUIMSG_FLAG_ALT & GuiApp->Qualifiers) keycode += 12;
		}

		// If SHIFT'ed, then select the category
		if (GUIMSG_FLAG_SHIFT & GuiApp->Qualifiers)
			keycode = selectStyleCategory((unsigned char)keycode);
		else
			keycode = selectStyle((unsigned char)keycode, GUITHREADID);
gui:	if (keycode) redraw_panel_ctls(keycode);
		goto out;
	}

	// ======================= Alphabetic key
	if ((keycode >= 'A' && keycode <= 'Z') || (keycode >= 'a' && keycode <= 'z'))
	{
		keycode &= 0x5F;

		if (GUIMSG_IS_QUALIFIERS(GuiApp, GUIMSG_FLAG_ALT))
		{
			switch (keycode)
			{
				// Alt + A = autostart on/off
				case 'A':
					TempFlags ^= TEMPFLAG_AUTOSTART;
					keycode = CTLMASK_AUTOSTART;
					goto gui;
				// Alt + H = help screen
				case 'H':
					showMainHelp();
					break;
				// Alt + R = reverb on/off
				case 'R':
					TempFlags ^= APPFLAG3_NOREVERB;
					keycode = CTLMASK_REVERBMUTE;
					goto gui;
			}
			goto out;
		}

#ifndef NO_QWERTY_PIANO
		// The computer keyboard functions as a piano keyboard in "1 finger" chord mode
		if ((AppFlags2 & APPFLAG2_QWERTYKEYS)
#ifndef NO_SONGSHEET_SUPPORT
				 && !isSongsheetActive()
#endif
		)
		{
			register uint32_t			bits;
			register unsigned char	note;

			bits = KnownQwertyKeys;
			note = keycode - 'A';
			keycode = 0x00000001 << note;
			if (bits & keycode)
			{
				// Range is 12 notes. Lowest note is E (MIDI note #28) up to J (39)
				note = 0;
				while (!(keycode & 0x00000001))
				{
					do
					{
						bits >>= 1;
						if (!bits) goto out;
						keycode >>= 1;
					} while (!(bits & 0x00000001));
					note++;
				}

				// Ctrl key selects minor
				keycode = eventChordTrigger(Qwerty[note], (GUIMSG_IS_QUALIFIERS(GuiApp, GUIMSG_FLAG_CTRL) ? 1 : 0), GUITHREADID);
				goto gui;
			}
			goto out;
		}
#endif
		// If the patch or song list control is being shown, keycode changes the patch/song by matching its first letter
		if (ShownCtlsMask & CTLMASK_PATCHLIST)
		{
			keycode = findSoloInstrument(keycode);
			goto gui;
		}
//		else if (ShownCtlsMask & CTLMASK_SONGSHEETLIST)
//		{
//			keycode = findSongsheet(keycode);
//			goto gui;
//		}

		goto out;
	}

	// If a number, then use this to set the tempo or variation
	if (keycode >= '0' && keycode <= '9')
	{
		register unsigned char	old, new;

		new = keycode - '1';

		// If CTL'ed, then select variation
		if (GUIMSG_FLAG_CTRL & GuiApp->Qualifiers)
		{
			old = getCurrVariationNum(VARIATION_USER) & ~0x80;
			keycode = setStyleVariation(new, GUITHREADID);
		}

		// If Shift'ed, then select pad
		else if (GUIMSG_FLAG_SHIFT & GuiApp->Qualifiers)
		{
			old = getPadPgmNum();
			keycode = changePadInstrument(new | ((uint32_t)GUITHREADID << 24));
			if (keycode && old != new) goto gui;
		}
		else
			doTempoNumpad(keycode,  0);
	}

out:
	return;
}





static void attach_menu(void)
{
	WindowFlags &= ~WINFLAGS_BROWSEMENU;
	if (WindowFlags & WINFLAGS_MENUHIDE)
	{
		GuiApp->WinInfo.Panel.List = 0;
		GuiApp->Window = MainWin;
		GuiWinSetValue(GuiApp, GUI_WIN_SET_PANEL_ITEMS);
	}
	else
		init_main_panel();
}


GUI_PANEL_ITEM * get_panel_item(register GUI_PANEL_ITEM * panelList, register unsigned char itemNum)
{
	if (itemNum)
	{
		while ((panelList = panelList->Next) && --itemNum);
	}

	return panelList;
}





/********************* showMainScreen() ***********************
 * Shows the main screen.
 */

static void switchMainScreen(register unsigned char);

void showMainScreen(void)
{
	switchMainScreen(0);
}

static void switchMainScreen(register unsigned char panelnum)
{
	register GUI_PANEL_ITEM *	panelList;

	WindowFlags |= WINFLAGS_LAYOUT_ACTIVE;

	// No Window layout panel?
	if (!MainPanel.Next)
	{
		// If no user-defined panel, just display blank panel, and
		// show a menu with Setup item. For headless operation, user
		// may not want a window layout -- instead controling BackupBand
		// entirely via midi
		CurrentControlsList = 0;
		GuiApp->WinInfo.Banner.Text = "No window layout found.";
		GuiApp->WinInfo.Banner.Color= GUICOLOR_DARKGREEN;
		goto upd;
	}

	// If the same panel as already displayed, no work to do
	if (panelnum != MainPanelSelect)
	{
		// Unselect Setup screen
		if (!panelnum) panelnum = MainPanelSelect;

		// Select the new Window Layout panel
		if (!(panelList = get_panel_item(&MainPanel, panelnum)))
		{
			panelnum = 1;
			panelList = MainPanel.Next;
		}

		MainPanelSelect = panelnum;
		CurrentControlsList = (GUICTL *)panelList->UserData;

		GuiApp->WinInfo.Banner.Text = 0;
upd:	GuiMsgFunc = &panel_msg_handler;
		attach_menu();

		set_mainwin_opts();
		GuiApp->WinInfo.ControlsList = CurrentControlsList;
//		GuiApp->Command = (GUIMSG_TYPE_MOUSE_ON|GUIMSG_TYPE_KEY_ON);
		GuiApp->WinInfo.Presets.LowerMask = 0;
		GuiApp->Window = MainWin;
//		GuiWinSetValue(GuiApp, GUI_WIN_SET_CONTROLS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_BANNER_TEXT|GUI_WIN_EMPTY_QUEUE);
		GuiWinSetValue(GuiApp, GUI_WIN_SET_CONTROLS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_BANNER_TEXT|GUI_WIN_SET_BANNER_COLOR);

		// Set ShownCtlsMask according to the GUI ctls in this panel
		updateShownMask();

		// Update all ctl values
		redraw_panel_ctls(ShownCtlsMask);

		clearMainWindow();
	}
}

static void set_mainwin_opts(void)
{
	GuiApp->WinInfo.Options = GUIWIN_OPT_BACKGROUND_KEY|GUIWIN_OPT_WANT_KEYUP|GUIWIN_OPT_WANT_MOUSEUP|GUIWIN_OPT_ALL_MOUSEBTN|GUIWIN_OPT_BACKGROUND_CLICK;
}



/********************* handleClientMsg() ********************
 * Called by GUI thread to process an XWindows ClientMessage
 * (a signal sent from another thread).
 */

void handleThreadMsg(void)
{
	register uint32_t		sig;

	sig = GuiApp->Signal;

	// Another thread changed a param that requires a screen/ctl redraw
	if (sig & SIGNALMAIN_REDRAW) redraw_panel_ctls(0);

	// Another thread signaling other than ctl redraws (ie, play stop, or xrun)
	if (sig & SIGNALMAIN_SIG) updateAllSigs();

#if !defined(NO_ALSA_AUDIO_SUPPORT)
	// ALSA audio thread error
	if (sig & SIGNALMAIN_AUDIO_ERR)
	{
		register const char *	errStr;

		if ((errStr = AudioGetErrorMsg(setAudioDevErrNum(0, (unsigned char)-1))))
			query_error(errStr, SIGNALMAIN_AUDIO_ERR);
	}

	if (sig & SIGNALMAIN_UNDERRUN_ERR)
	{
		ReportErrors &= ~SIGNALMAIN_UNDERRUN_ERR;
		update_xrun();
	}
#endif

	// startDrumNote() reporting an error
	if (sig & SIGNALMAIN_NOTEMAP_ERR)
	{
		sprintf((char *)TempBuffer, "Drum note %u not assigned", ErrorNoteNum);
		query_error((char *)TempBuffer, SIGNALMAIN_NOTEMAP_ERR);
	}
}


void query_error(register const char * msg, register uint32_t mask)
{
	register GUIAPPHANDLE	app;

	ReportErrors &= ~mask;

	app = GuiApp;
	app->WinInfo.Message = msg;
	app->WinInfo.MsgBoxBtns = GUIBTN_IGNORE_SHOW|GUIBTN_OK_SHOW;
	app->SelectedSubCtl = GUIBTN_IGNORE;
	app->WinInfo.MessageWait = 5;
	do_msgbox_loop();
	errorEnable(mask, GuiLoop == GUIBTN_OK ? 1 : 0);
}

/*************** reportPersistantError() ***************
 * Called by secondary threads to notify main
 * thread of an error.
 */
unsigned char reportPersistantError(register unsigned char sigMask, register unsigned char threadId)
{
	// If reporting not enabled for this error type, don't bother reporting
	if ((ReportErrors & REPORT_IS_ENABLED(sigMask)))
	{
		ReportErrors |= sigMask;
#ifndef BB_NO_GUI
#ifdef DEBUG_GUIWINSIGNAL
		GuiWinSignal(GuiApp, (void *)((intptr_t)threadId), sigMask, "reportPersistantError");
#else
		GuiWinSignal(GuiApp, (void *)((intptr_t)threadId), sigMask);
#endif
#endif
	}
	else sigMask = 0;
	return sigMask;
}

void errorEnable(register unsigned char mask, register unsigned char enableFlag)
{
	if (enableFlag)
		ReportErrors |= REPORT_IS_ENABLED(mask);
	else
	{
		mask |= REPORT_IS_ENABLED(mask);
		ReportErrors &= ~(mask);
	}
}






static uint32_t isCtlInvalid(register GUICTL * ctl, register const GUICTLFUNCS_EX * data)
{
	register uint32_t		mask, musician;

	mask = GUIUPDATE_SHOW;

	// If this ctl is for a particular robot, such as Drums volume,
	// see if that robot is enabled
	if	((musician = data->PlayerNeeded) & 0x0F)
	{
		if (!RobotInfo[--musician].PlayDev) goto hide;

		if (musician != MUSICIAN_SOLO)
		{
			// If the robot is muted on the "Setup->Robots" screen, then hide the ctl if the Human
			// player isn't playing that robot's instruments
			if ((APPFLAG3_NODRUMS << musician) & AppFlags3)
			{
				switch (musician)
				{
					case MUSICIAN_DRUMS:
						if ((AppFlags & (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO)) != (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO)) break;
						goto hide;
					case MUSICIAN_BASS:
					{
						register unsigned char	flags;

						flags = (AppFlags & (APPFLAG_BASS_ON|APPFLAG_BASS_LEGATO));
						if (flags != APPFLAG_BASS_ON && flags != APPFLAG_BASS_LEGATO) break;
						goto hide;
					}
					case MUSICIAN_PAD:
						if (!(AppFlags4 & APPFLAG4_UPPER_PAD))
hide:						mask = GUIUPDATE_HIDE;
					//case MUSICIAN_GTR:
				}
			}
		}

		GuiCtlUpdate(GuiApp, MainWin, ctl, mask);
	}

	return mask;
}




GUICTLFUNCS * isExtendedCtl(register GUICTL * ctl)
{
	register const GUICTLFUNCS_EX *	data;

	if ((data = (GUICTLFUNCS_EX *)(ctl->Ptr)) < &UserGui[0] || data >= &UserGui[CTLID_COUNT])
		data = 0;
	return (GUICTLFUNCS *)data;
}



/************** update_ctl_value() ***************
 * Called by Gui Thread whenever another thread
 * causes one or more GUICTL's values to be out of
 * sync. That thread has set the bits (in UpdateCtlsMask)
 * of the ctls needing to be updated. This function
 * calls each ctl's routine to resync its value, and
 * request the OS redraw it. The redrawing isn't done
 * here and now. Instead, we just alert the OS that the
 * ctl needs to be redrawn at the next "draw time".
 *
 * ctl =	The ctl that needs to resync.
 * UpdateCtlsMask = BitMask of all ctls needing resync,
 * 		as a result "ctl" being out of sync.
 */
void update_ctl_value(register GUICTL * ctl)
{
	register GUICTLFUNCS *	data;

	GuiApp->SelectedCtl = ctl;
	GuiApp->SelectedSubCtl = 0;

	if (ctl->Flags & SETFUNC_ONLY_PTR)
	{
		if (ctl->Flags & DRAW_ON_UPDATE)
upd:		ctl_update_full_ctl(ctl);
	}

	else if ((data = (GUICTLFUNCS *)(ctl->Ptr)))
	{
		if ((GUICTLFUNCS_EX *)data >= &UserGui[0] && (GUICTLFUNCS_EX *)data <= &UserGui[CTLID_COUNT] &&
			((GUICTLFUNCS_EX *)data)->DrawFlags & DRAWFLAG_DRAW_ON_UPD) goto upd;

		// Update its value and tell OS to schedule a redraw
		if (data->UpdateFunc)
		{
			switch (GuiCtlType(ctl))
			{
				case GUI_PUSH_TYPE:
				{
					if ((GuiApp->SelectedSubCtl = data->UpdateFunc(ctl)) == 0xff) goto out;
					break;
				}

				case GUI_CHECK_TYPE:
				{
					GuiApp->SelectedSubCtl = data->UpdateFunc(ctl);
					break;
				}

				case GUI_RADIO_TYPE:
				{
					GuiApp->SelectedSubCtl = data->UpdateFunc(ctl);
					break;
				}

				case GUI_ARROWS_TYPE:
				{
					GuiApp->ArrowsValue = data->UpdateFunc(ctl);
					break;
				}

				case GUI_LIST_TYPE:
				{
					GuiApp->ListValue = data->UpdateFunc(ctl);
					break;
				}

				// GUI_AREA_TYPE, GUI_DOC_TYPE, GUI_EDIT_TYPE
				default:
					data->UpdateFunc(ctl);
			}

			GuiApp->Window = MainWin;
			GuiCtlSetValue(GuiApp, GUICVALUE_NEW_VALUE);
		}
	}
out:
	return;
}

/*************** updateShownMask() ***************
 * Called by main thread to set the "ShownCtlsMask"
 * bit of each gui ctl in the current user panel.
 */

static void updateShownMask(void)
{
	register GUICTL *				ctl;
	register GUICTLFUNCS_EX *	data;
	register GUICTL **			stackPtr;
	register uint32_t				shownCtls;

	// Prevent other threads from accessing ShownCtlsMask
	// (ie, prevent alerting the gui thread being notified about updating ctls).
	// NOTE: LOCKGUI blocks the GUI thread until all other threads are not
	// accessing this global
	LOCKGUI(GUITHREADID, "updateShownMask");

	// Clear ShownCtlsMask in prep of remaking it below
	shownCtls = ShownCtlsMask = UpdateCtlsMask = 0;

	// Allow other threads to wake us from GuiAppGetMsg for new updates (after we
	// set ShownCtlsMask below)
	UNLOCKGUI(GUITHREADID, "updateShownMask");

	// Clear cached ptrs
	memset(CurrentPanelCtls, 0, sizeof(CurrentPanelCtls));

	// Go through the current user panel's ctls, caching each GUICTL * in its
	// "CurrentPanelCtls[]" array slot, and setting its "ShownCtlsMask" bit
	stackPtr = (GUICTL **)(TempBuffer + TempBufferSize);
	ctl = CurrentControlsList;
restart:
	if (ctl)
	{
		do
		{
			// If a groupbox, dive into its children now
			if (GuiCtlIsGroup(ctl))
			{
				--stackPtr;
				*stackPtr = ctl;
				ctl = ((GUICTL_GROUPBOX *)ctl)->Child;
				goto restart;
			}

			if ((data = (GUICTLFUNCS_EX *)isExtendedCtl(ctl)))
			{
				if (!isCtlInvalid(ctl, data))
				{
					register unsigned int	i;

					i = (data - &UserGui[0]);

					// Cache ptr in the CurrentPanelCtls[] array
					CurrentPanelCtls[i] = ctl;

					if (i >= CTLID_DRUMLIST && i <= CTLID_PADLIST) i -= (CTLID_DRUMBTN - CTLID_DRUMLIST);

					// If a gui ctl is associated with this parameter, indicate that other threads may
					// signal an update for it (IE, set this ctl's bit in ShownCtlsMask)
					if (i < 32) shownCtls |= (1 << i);
				}
			}
leaf:		;
		} while ((ctl = ctl->Next));

		if (stackPtr < (GUICTL **)(TempBuffer + TempBufferSize))
		{
			ctl = *stackPtr++;
			goto leaf;
		}
	}

	// Update ShownCtlsMask
	LOCKGUI(GUITHREADID, "updateShownMask");
	ShownCtlsMask = shownCtls;
	UNLOCKGUI(GUITHREADID, "updateShownMask");
}

void set_update_mask(register uint32_t mask)
{
	LOCKGUI(GUITHREADID, "set_update_mask");
	UpdateCtlsMask |= mask;
	UNLOCKGUI(GUITHREADID, "set_update_mask");
}

#ifdef DEBUG_GUIWINSIGNAL

static const char CtlNames[] = "DRUMVOL\0\
BASSVOL\0\
GTRVOL\0\
PADVOL\0\
PATCHVOL\0\
DRUMLIST\0\
BASSLIST\0\
GTRLIST\0\
PADLIST\0\
PATCHLIST\0\
DRUMMUTE\0\
BASSMUTE\0\
GTRMUTE\0\
ACCOMPMUTE\0\
MASTERVOL\0\
TEMPO\0\
TAPTEMPO\0\
VARIATION\0\
VOLBOOST\0\
PLAY\0\
STYLES\0\
CHORDS\0\
TRANSPOSE\0\
AUTOSTART\0\
CYCLEVARIATION\0\
BACKINGPAD\0\
REVERBMUTE\0\
REVERBVOL\0\
SONGSHEET\0\
SONGSHEETLIST\0";

static void printCtlNames(register uint32_t mask)
{
	printf("CTLMASK=");
	if (!mask) printf("<none>");
	else
	{
		const char *	str;

#ifdef NO_REVERB_SUPPORT
		uint32_t		bits;

		bits = mask & (CTLID_SONGSHEET|CTLID_SONGSHEETLIST);
		mask = (bits << 2) | (mask & ~(CTLID_SONGSHEET|CTLID_SONGSHEETLIST));
#endif

		str = CtlNames;
		do
		{
			if (mask & 1) printf(" %s", str);
			while (*str++);
		} while ((mask >>= 1) && *str);
	}

	printf("\r\n");
}
#endif



void redraw_panel_ctls(register uint32_t mask)
{
	// Prevent other threads from accessing ShownCtlsMask and UpdateCtlsMask
	// (ie, prevent alerting the gui thread being notified about updating ctls).
	// NOTE: LOCKGUI blocks the GUI thread until all other threads are not
	// accessing these globals.
	LOCKGUI(GUITHREADID, "redraw_panel_ctls");

	// Get the mask of ctls that need updating, then reset it for the next update
//	if (!mask)
	{
		mask |= UpdateCtlsMask;
		UpdateCtlsMask = 0;
	}

//	mask &= ShownCtlsMask;

	UNLOCKGUI(GUITHREADID, "redraw_panel_ctls");

#ifdef DEBUG_GUIWINSIGNAL
	printCtlNames(mask);
#endif

	if (mask)
	{
		register unsigned int	i;

		i = 0;
		do
		{
			if (mask & 1)
			{
				if (CurrentPanelCtls[i]) update_ctl_value(CurrentPanelCtls[i]);

				if (i >= CTLID_DRUMLIST && i <= CTLID_PADLIST && CurrentPanelCtls[i + (CTLID_DRUMBTN - CTLID_DRUMLIST)])
					update_ctl_value(CurrentPanelCtls[i + (CTLID_DRUMBTN - CTLID_DRUMLIST)]);
			}

			mask >>= 1;
		} while (mask && ++i < 32);
	}
}

#if !defined(NO_ALSA_AUDIO_SUPPORT)

static uint32_t		XRuns;
static unsigned char XRunColor;

static void draw_xrun(void)
{
	register uint32_t		count;

	// Draw XRun indicator if any XRuns
	if ((count = xrun_count(0)))
	{
		GuiApp->Window = MainWin;
		if (count != XRuns) XRunColor = (XRunColor == GUICOLOR_BLACK ? GUICOLOR_RED : GUICOLOR_BLACK);
		GuiWinRect(GuiApp, &GuiApp->WinInfo.Panel.Reserve, XRunColor);
		XRuns = count;
	}
}

void update_xrun(void)
{
	if (xrun_count(1))
	{
		GuiApp->Window = MainWin;
		GuiWinUpdate(GuiApp, MainWin, GUIWFLAG_DRAW_PANEL_CUSTOM);
	}
}
#endif





/*************** updateAllSigs() ***************
 * Called by main thread to perform operations
 * indicated by "UpdateSigMask", as set by other
 * threads. This signal other threads use to (mostly)
 * notify of operations other than updating graphical
 * controls in a user-configured (window layout) panel.
 */

static void updateAllSigs(void)
{
	register unsigned char mask;

	while (__atomic_or_fetch(&SignalLock, GUITHREADID, __ATOMIC_RELAXED) != GUITHREADID)
	{
		unlockSignal(GUITHREADID);
		usleep(500);
	}
	mask = UpdateSigMask;
	UpdateSigMask = 0;
	unlockSignal(GUITHREADID);

	// Check for BEATSTOP first
	// NOTE: This is called by main thread _after_  the
	// Beat Play thread finishes play in response to PLAYFLAG_STOP
	// set. In this regard, it's for handshaking/cleanup at the
	// end of play (ie after the accomp has played the "ending variation"
	// and cleanly stopped)
	if (mask & CTLMASK_BEATSTOP)
	{
		// Clear any countoff
		TotalCountOff = CountOff = 0;

		if (CurrentPanelCtls[CTLID_TEMPO]) ctl_update_full_ctl(CurrentPanelCtls[CTLID_TEMPO]);
		refresh_time_ctl();
		if (CurrentPanelCtls[CTLID_PLAY]) ((GUICTLFUNCS *)(CurrentPanelCtls[CTLID_PLAY]->Ptr))->UpdateFunc(CurrentPanelCtls[CTLID_PLAY]);
	}

#ifndef NO_SONGSHEET_SUPPORT
	if (mask & CTLMASK_SONGEVTGRID) updateSongGrid();
#endif

#ifndef NO_MIDI_IN_SUPPORT
	if (mask & CTLMASK_MIDIVIEWCLOCK) updateMidiClock();

	// Incoming midi msg needs to be displayed
	if (mask & CTLMASK_MIDIVIEWMSG) updateMidiView();

	// A signal to switch the main panel's PanelBar to MIDI "Command Mode's" info bar,
	// or vice versa
	if (isMainScreen() && (mask & CTLMASK_CMDNOTEBROWSE))
	{
		if (CmdModeInfoBar.Label[0])
		{
			WindowFlags |= WINFLAGS_BROWSEMENU;
			init_cmdmode_infobar();
		}
		else
			attach_menu();
	}
#endif
}

#endif // NO_GUI


/***************** setAudioDevErrNum() ******************
 * Called by audio thread to alert main thread about some
 * fatal audio error (other than xrun). Also called by
 * main thread to retrieve the (non-zero) error number.
 *
 * errNum =		The error number. If -1, then this queries
 *					the number. If 0 (and handle=0), then clears it.
 *
 * signalHandle =	Some IPC handle gotten from GuiWinSignal().
 *				0 = main thread is the caller.
 *
 * RETURNS: The error number.
 */

#if !defined(NO_ALSA_AUDIO_SUPPORT)

static unsigned char AudioDevErrNum;

unsigned char setAudioDevErrNum(register void * signalHandle, register unsigned char errNum)
{
	if (errNum == (unsigned char)-1)
	{
		errNum = AudioDevErrNum;
		AudioDevErrNum = (unsigned char)-1;
	}
	else if (signalHandle)
	{
#ifndef BB_NO_GUI
#ifdef DEBUG_GUIWINSIGNAL
		GuiWinSignal(GuiApp, signalHandle, SIGNALMAIN_AUDIO_ERR, "setAudioDevErrNum");
#else
		GuiWinSignal(GuiApp, signalHandle, SIGNALMAIN_AUDIO_ERR);
#endif
#else
		register const char *	errStr;

		AudioDevErrNum = errNum;

		if ((errStr = AudioGetErrorMsg(setAudioDevErrNum(0, (unsigned char)-1))))
			show_msgbox(errStr);

#endif
	}
	return errNum;
}

#endif



#ifndef BB_NO_GUI

#ifdef DEBUG_GUILOCK
static const char TypeStrs[] = "DRUMVOL\0\
BASSVOL\0\
GTRVOL\0\
PADVOL\0\
PATCHVOL\0\
DRUMLIST\0\
BASSLIST\0\
GTRLIST\0\
CTLID_PADLIST\0\
PATCHLIST\0\
DRUMMUTE\0\
BASSMUTE\0\
GTRMUTE\0\
ACCOMPMUTE\0\
MASTERVOL\0\
TEMPO\0\
TAPTEMPO\0\
VARIATION\0\
VOLBOOST\0\
PLAY\0\
STYLES\0\
CHORDS\0\
TRANSPOSE\0\
AUTOSTART\0\
REVERBMUTE\0\
REVERBVOL\0\
CYCLEVARIATION\0\
SONGSHEET\0\
SONGSHEETLIST\0\
BACKINGPAD\0\
CMDNOTEBROWSE\0\
XRUN\0\
BEATSTOP\0";

static void print_types(register uint32_t mask)
{
	register const char * ptr;

	ptr = TypeStrs;
	while (ptr[0] && mask)
	{
		if (mask & 1) printf(" %s", ptr);
		mask >>= 1;
		while (*ptr++);
	}
	printf("\r\n");
}
#endif





/******************* requestGuiUpdate() *********************
 * Sets which GUI ctls (within a window layout) the main (GUI)
 * thread should update/redraw. Then signals the GUI thread.
 * Called by all threads, except the GUI thread.
 *
 * mask =	A bitmask of what ctls to redraw. See the
 *				CTLID_xxx symbols in Main.h.
 * threadId = The thread's ID #,
 */

uint32_t requestGuiUpdate(register uint32_t mask, register unsigned char threadId)
{
	register uint32_t		orig;

#ifdef DEBUG_GUILOCK
	printf("%s needs", getThreadName(threadId));
	print_types(mask);
#endif

	// Lock thread access. This may be called by multiple threads, including ones
	// with real-time priority. If we can't lock, return the mask to the caller to
	// indicate he should try again later
	if (!LOCKGUI(threadId, "requestGuiUpdate"))
	{
#ifdef DEBUG_GUILOCK
		printf("%s deferring requestGuiUpdate <=======================\r\n", getThreadName(threadId));
#endif
		return mask;
	}

	orig = UpdateCtlsMask;

	// Discard sigs for ctls not shown in current win
	mask &= ShownCtlsMask;
	UpdateCtlsMask |= mask;

	// Any ctls to be processed by the GUI thread?
	// If UpdateCtlsMask = 0, then GUI thread hasn't yet been informed of
	// pending sigs. Send a proprietary ClientMessage to inform gui. Otherwise
	// just set the sigs and nothing more
//	if (mask)
//	if (mask && (orig & mask) != mask)
	if (mask && !orig)
	{
		UNLOCKGUI(threadId, "requestGuiUpdate");

#ifdef DEBUG_GUILOCK
		printf("%s signaling", getThreadName(threadId));
		print_types(UpdateCtlsMask);
#endif
		// signalHandle is some IPC handle gotten from GuiWinSignal().
//		GuiWinSignal(GuiApp, SignalHandles[threadId], SIGNALMAIN_REDRAW); // plugin would need to pass signalHandle
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#ifdef DEBUG_GUIWINSIGNAL
		GuiWinSignal(GuiApp, (void *)threadId, SIGNALMAIN_REDRAW, "requestGuiUpdate");
#else
		GuiWinSignal(GuiApp, (void *)threadId, SIGNALMAIN_REDRAW);
#endif
#pragma GCC diagnostic pop
	}

	else UNLOCKGUI(threadId, "requestGuiUpdate");

	return 0;
}





/******************** signal_stop() ********************
 * Called by Play beat thread to signal beat has ended.
 */

void signal_stop(register void * signalHandle, register uint32_t mask)
{
	// This blocks the play thread until we've got exclusive access to UpdateCtlsMask
	LOCKGUI(BEATTHREADID2, "signal_stop");

	// Tell gui thread to process any final update requests
	UpdateCtlsMask |= (mask | CTLMASK_PLAY);

	UNLOCKGUI(BEATTHREADID2, "signal_stop");

	// Tell main thread we're stopped
	setMainSignal(CTLMASK_BEATSTOP, BEATTHREADID2);
}

static void unlockSignal(register unsigned char threadId)
{
	__atomic_and_fetch(&SignalLock, ~threadId, __ATOMIC_RELAXED);
}

void setMainSignal(register unsigned char mask, register unsigned char threadId)
{
#ifdef DEBUG_GUIWINSIGNAL
	printf("%s calling setMainSignal\r\n", getThreadName(threadId));
#endif

	while (__atomic_or_fetch(&SignalLock, threadId, __ATOMIC_RELAXED) != threadId)
	{
		if (threadId == AUDIOTHREADID)	// Audio thread signaling XRUN. Just ignore if locked. We'll catch the next XRUN no doubt
		{
unlock:	unlockSignal(threadId);
			return;
		}

		unlockSignal(threadId);
	}

	if (mask != CTLMASK_SONGEVTGRID && (UpdateSigMask & mask) == mask) goto unlock;
	UpdateSigMask |= mask;

	unlockSignal(threadId);

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#ifdef DEBUG_GUIWINSIGNAL
	GuiWinSignal(GuiApp, (void *)threadId, (mask & CTLMASK_BEATSTOP) ? SIGNALMAIN_REDRAW|SIGNALMAIN_SIG : SIGNALMAIN_SIG, "setMainSignal");
#else
	GuiWinSignal(GuiApp, (void *)threadId, (mask & CTLMASK_BEATSTOP) ? SIGNALMAIN_REDRAW|SIGNALMAIN_SIG : SIGNALMAIN_SIG);
#endif
#pragma GCC diagnostic pop
}




void setupScreenIsOn(void)
{
	// Indicate no longer a window layout shown
	WindowFlags &= ~WINFLAGS_LAYOUT_ACTIVE;

	// Prevent threads from interacting with our gui ctls
	setShownCtls(0);
}

unsigned char isMainScreen(void)
{
	// Is a window layout being shown?
	return (WindowFlags & WINFLAGS_LAYOUT_ACTIVE) != 0;
}




uint32_t setShownCtls(register uint32_t mask)
{
	register uint32_t prev;

	prev = ShownCtlsMask;
	ShownCtlsMask = mask;
	return prev;
}




/**************** do_msg_loop() ****************
 * Gets the next XWindows event and calls our
 * GuiMsgFunc to handle it.
 */

int32_t do_msg_loop(void)
{
	register int32_t	result;

	// Wait for another msg
	if ((result = GuiAppGetMsg(GuiApp)) >= 0)
	{
		register uint32_t	cmd;

		if (!result)
		{
			cmd = GuiApp->Command;

			// ============= Quit ==============
			if (cmd == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_CLOSE))
			{
				// Propogate QUIT back to main() so program gracefully frees resources and ends
				result = GuiLoop = GUIERR_QUIT;
				abort_load();
				goto out;
			}

			// My GuiMsgFunc returns ERROR if it wants to quit some msg loop somewhere,
			// for example the Load screen can quit the background load thread
			GuiMsgFunc();
			if (GuiLoop == GUIERR_ERROR) return GUIERR_ERROR;
		}
	}
out:
	return result;
}




/***************** gui_piano_click() ***************
 * Handles the user clicking the mouse on the graphical
 * "chords" piano.
 */

static void gui_piano_click(void)
{
	register unsigned short	x;
	register unsigned char	boxNum;
	register GUICTL *			ctl;
	uint32_t						mask;

#ifndef NO_SONGSHEET_SUPPORT
	if (!isSongsheetActive())
#endif
	{
		ctl = GuiApp->SelectedCtl;
		boxNum = GuiMsgAction(GuiApp->Command);
		if (boxNum >= GUIMSG_ACTION_CLICK && boxNum <= GUIMSG_ACTION_WHEEL_CLICK)
		{
			if (GuiMsgIsMouseOff(GuiApp->Command))
			{
				if (AppFlags4 & APPFLAG4_NOCHORDHOLD)
				{
					release_chord();
					if (CurrentChord != 0xFF) goto updchord;
				}
			}
			else
			{
				unsigned char				btn;
				{
				register unsigned short	ypos;

				btn = boxNum - GUIMSG_ACTION_CLICK;

				ypos = GuiApp->Mouse.Y / (BoxHeight * 2);
				x = GuiApp->Mouse.X / (ctl->Width / 7);
				boxNum = 0;
				if (!(ypos & 0x01))
				{
					if (GuiApp->Mouse.X > (x * (ctl->Width / 7)) + ((ctl->Width / 7) / 2))
						boxNum = PitchesUp[x];
					else
						boxNum = -PitchesDn[x];
					if (!boxNum)
					{
						// Mute bass/gtr accomp until user plays another chord
						if ((mask = mute_playing_chord(GUITHREADID))) goto updchord;
						return;
					}
				}
				}

				if ((boxNum += PitchesW[x]))
				{
					register unsigned char	chord;

					switch (GuiApp->Qualifiers & (GUIMSG_FLAG_SHIFT|GUIMSG_FLAG_CTRL|0x40))
					{
						case GUIMSG_FLAG_CTRL:
							chord = 3;
							break;
						case GUIMSG_FLAG_SHIFT:
							chord = 6;
							break;
						case (GUIMSG_FLAG_SHIFT|GUIMSG_FLAG_CTRL):
							chord = 9;
							break;
						case 0x40:
							chord = 12;
							break;
						case (GUIMSG_FLAG_CTRL|0x40):
							chord = 15;
							break;
						case (GUIMSG_FLAG_SHIFT|0x40):
							chord = 18;
							break;
						default:
							chord = 0;
					}

					if (!BeatInPlay) boxNum |= 0x80;	// |0x80 to force a retrigger if same chord as prev

					if (eventChordTrigger(boxNum, ChordMap[btn + chord], GUITHREADID))
					{
updchord:	//		redraw_panel_ctls(mask);
						GuiCtlUpdate(GuiApp, MainWin, CurrentPanelCtls[CTLID_CHORDS], GUIUPDATE_SELECTION);
					}
				}
			}
		}
	}
}


static void panel_msg_handler(void)
{
	register uint32_t			cmd;
	register unsigned char	action;

	cmd = GuiApp->Command;

	// ========== Timeout for variation button blink ==========
	if (cmd == (GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_TIMER_TICK))
	{
		if (VariationBlink) blink_variation();
		goto out;
	}

	if (cmd == (GUIMSG_TYPE_SERVICE|GUIMSG_ACTION_SIGNAL))
	{
		handleThreadMsg();
		goto out;
	}

	if (cmd == (GUIMSG_TYPE_WINDOW|GUIMSG_ACTION_WINDOW_DRAW))
	{
		if (GuiApp->DrawFlags & GUIWFLAG_DRAW_CUSTOM) draw_xrun();
		goto out;
	}

	action = GuiMsgAction(cmd);

	// =========== Computer key =============
	if (GuiMsgIsKey(cmd))
	{
		{
		register uint32_t		keycode;

		keycode = GuiApp->Key.RawKey;

		// First try for one of the user set key cmds
		if (keycode >= 'a' && keycode <= 'z') keycode &= 0x5F;
		if (doMouseorKeyCmd(keycode | (GuiApp->Qualifiers << 16), GuiMsgIsKeyOff(cmd) ? 0 : 1)) goto out;
		GuiApp->Command = cmd;	// in case doMouseOrKeyCmd overwrites it
		}

		// We care only about key down here
		if (GuiMsgIsKeyOn(cmd))
		{
			// Shift-Tab rotates the menubar selection
			// Tab presents the Setup screen.
			// But only if the "Browse Command Assigns" menu isn't operating
			if (action == GUIMSG_ACTION_TAB)
			{
#ifndef NO_MIDI_IN_SUPPORT
				if (!(WindowFlags & WINFLAGS_BROWSEMENU))
#endif
				{
					if (GUIMSG_IS_QUALIFIERS(GuiApp, GUIMSG_FLAG_SHIFT))
						GuiApp->PanelNum = MainPanelSelect + 1;
					else
						GuiApp->PanelNum = 0;

					goto menu_done;
				}

				goto out;
			}

			// Look for one of the default key cmds
			handle_panel_keypress();
		}

		goto out;
	}

	// ================ Mouse ================
	if (GuiMsgIsMouse(cmd))
	{
#if !defined(NO_WINDCTL_MODEL)
		// A Wind controller used in conjunction with a USB pedal acting like a mouse?
		if ((AppFlags & APPFLAG_WINDCTL) && ChordTrigger > 127 && (ChordTrigger & 0x0f) == GuiApp->Mouse.ButtonNum)
		{
			eventChordTrigger(0, GuiMsgIsMouseOff(cmd) ? 0 : 1, GUITHREADID);
		}
#endif

		// Is this a click upon some empty spot in the window (not on some control)? If so, we
		// first try to match this mouse event to one of the user-assigned mouse commands. If
		// no match, then we default to using this mouse event to mute any sounds sustaining
		// at the end of playback
		else if (GuiMsgIsBackground(cmd))
		{
			if (!doMouseorKeyCmd(GuiApp->Mouse.ButtonNum, GuiMsgIsMouseOff(cmd) ? 0 : 1))
			{
				// Note: if play thread is running, we'll tell it to do the muting instead
				if (!BeatInPlay && (cmd = clearChord(0x200|GUITHREADID))) redraw_panel_ctls(cmd);
			}
		}

		else if (GuiApp->SelectedCtl)
		{
			// Is this a click on the gui piano? Let's do this here, because it's the only ctl that uses
			// more than the left mouse button, as well as mouse button release
			if (((GUICTL_AREA *)GuiApp->SelectedCtl)->Ctl.CmdFunc == &draw_gui_piano)
				gui_piano_click();

			// Left mouse down
			else if (GuiMsgIsValueChange(cmd) || (cmd & GUIMSG_TYPE_MOUSE_DBLCLICK))
			{
				// Handle a click on some ctl in a user-defined Window Layout
				handle_ctl_click();
			}
		}
		goto out;
	}

	// ================ MainPanel ================
	if (GuiMsgIsTypes(cmd, GUIMSG_TYPE_PANEL))
	{
		if (action == GUIMSG_ACTION_PANEL_HOVER_OFF) goto out;

		// The MENU key shows/hides any panel bar
		if (action == GUIMSG_ACTION_PANEL_HOVER_ON)
		{
			WindowFlags ^= WINFLAGS_MENUHIDE;
			attach_menu();
			clearMainWindow();
			goto out;
		}

menu_done:
		if (!GuiApp->PanelNum)
			enterSetupScreen();
		else
			switchMainScreen(GuiApp->PanelNum);
		goto out;
	}

	switch (action)
	{
#ifndef NO_ALSA_AUDIO_SUPPORT
		case GUIMSG_ACTION_PANEL_CUSTOM:
		{
			// Clicked on xrun
			if (xrun_count(0)) doPickAudioOutDev();
			break;
		}
#endif

		case GUIMSG_ACTION_HELP_DONE:
		{
			showMainScreen();
			break;
		}
	}

out:
	return;
}

#else

void signal_stop(void)
{
	// Clear any countoff
	TotalCountOff = CountOff = 0;
}

#endif // NO_GUI


/************************ main() *************************
 * Main entry point.
 */

int main(int argc, char *argv[])
{
#ifndef BB_NO_GUI
	// Init gui subsystem. Get default window/font sizes
	// Get the very important GUIMSG struct used with the GUI library
	if (GuiInit(&GuiApp, 0))
		printf("Can't start XWindows\r\n");
	else
	{
		// Get the temporary buffer we have the option to use (if we adhere
		// to the limitation that its contents may be overwritten whenever
		// we call any function in the GUI lib)
		GuiBuffer = &GuiApp->String[0];

		// Get the handle used for the main window. It is not yet open, nor
		// have we adjusted all of its needed settings
		MainWin = GuiApp->Window;
#endif
		// Use any cmd line args
		NumCmdLineArgs = argc - 1;
		CmdLineArgs = &argv[1];

		// Get temp mem to load files. load_text_file() will
		// test/enlarge as needed, or report err
		TempBuffer = 0;
		alloc_temp_buffer(4096);
		find_prefs_dir();

#ifndef BB_NO_GUI
		// Init global variables (mostly for non-0 values that need to be set dynamically)
		StylesBoxWidth = PatchMinBoxWidth = StylesMinBoxWidth = CatMinBoxWidth = 1;
		ShownCtlsMask = UpdateCtlsMask = UpdateSigMask = 0;
		ReportErrors = 0xF0;
#endif
		setErrorStr(0);
		initAudioVars();
		initMidiCtlrVars();
		initVariations();
		set_bpm(100);
		initPickDevVars();

#ifndef BB_NO_GUI
#ifndef NO_MIDI_IN_SUPPORT
		CmdModeInfoBar.Label = getCmdKeyStr();
#endif

		// Load the window layout file and create the main window
		if (create_main_window() && GuiLoop != GUIERR_QUIT)
		{
#endif
			// Load user prefs from config and devices files
			// Load BackupBand style/instrument/songsheet/command-assigns data
			loadDataSets(LOADFLAG_INSTRUMENTS|LOADFLAG_SONGS|LOADFLAG_STYLES|LOADFLAG_ASSIGNS|LOADFLAG_CONFIG|LOADFLAG_AUDIODEV);
			if (GuiLoop != GUIERR_QUIT)
			{
				// Open the user-chosen (config file's) MIDI/audio devices. This
				// includes JACK and/or software connects via ALSA's Sequencer API.
				// NOTE: If error, a msg box is displayed
				openConfigDevs();
#ifndef BB_NO_GUI
				clearMainWindow();
#endif
				if (GuiLoop != GUIERR_QUIT)
				{
					// Done with load buffer. Reduce it back to 4K
					if (TempBufferSize > 4096)
					{
						free_temp_buffer();
						alloc_temp_buffer(4096);
					}

#ifndef BB_NO_GUI
					// Calculate min width of GUI ctls that display instrument/style/song names
					calc_styles_width(MainWinArea.Width);

					// Scale ctls in user panels
					{
					register GUI_PANEL_ITEM *	panelList;

					MainWin = GuiApp->Window;
					if ((panelList = MainPanel.Next))
					{
						do
						{
							GuiApp->SelectedCtl = (GUICTL *)panelList->UserData;
							GuiApp->CreateFlags = 0;
							GuiCtlScale(GuiApp);
						} while ((panelList = panelList->Next));
					}
					}
#endif
					// Select the first style with its default tempo, Intro variation
					selectStyleCategory(0);
					selectStyle(0, GUITHREADID);
					selectStyle(0, GUITHREADID);
					setStyleVariation(3, GUITHREADID);

					// Start thread to play accompaniment
					initBeatThread();

#ifndef BB_NO_GUI
					// Update any TIME ctl
					refresh_time_ctl();

					// Show first user panel (listed after "Setup")
					MainPanelSelect = 1;
					showMainScreen();

					// Do GUI loop until user quits
					while (do_msg_loop() != GUIERR_QUIT);

#else
					// Boucle d'attente pour la version sans GUI : rien a
					// interroger via GuiAppGetMsg (compile hors GUI), mais
					// le processus doit rester vivant pour que
					// initBeatThread() et les threads MIDI d'entree, deja
					// demarres plus haut, continuent de fonctionner en
					// arriere-plan.
					while (1) {
						sleep(3600);
					}
#endif

					endBeatThread();

#ifndef BB_NO_GUI
#ifndef NO_MIDI_IN_SUPPORT
					midiviewDone();
#endif
					// Save settings if any changed
					saveConfig();
#endif
				}
			}

			freeActionAssigns();

			closeAllSoundDevices();
#ifndef BB_NO_GUI
		}
#endif
		// Free accompaniment stuff
		freeAccompStyles();

#ifndef BB_NO_GUI
		// Free the window layouts
		free_panels();
#endif
		// Safe if already freed or never alloc
		free_temp_buffer();

#ifndef BB_NO_GUI
		// Free GUI lib
		GuiDone(GuiApp);
	}
#endif

	return 0;
}















#ifndef BB_NO_GUI

// =================================================
// List enumeration/display
// =================================================

/******************** doPickItemDlg() ******************
 * user to pick an Item from a list.
 * Shows/operates the "Pick Item..." screen. Allows
 */

GUICTL_LIST * doPickItemDlg(void)
{
	register GUIAPPHANDLE	app;

	app = GuiApp;

	// The window layout's ctls are temporarily hidden while the list is operated
	ShownCtlsMask = 0;

	// Initially no Item selected
//	GuiApp->Window = MainWin;
//	ListGuiCtls.Ctl.Flags |= GUICFLAG_LIST_INIT;

	app->WinInfo.Options = GUIWIN_OPT_LIST_KEY_FOCUS|GUIWIN_OPT_SPACE_AS_ENTER|GUIWIN_OPT_TAB_NEXT_CTL|
		GUIWIN_OPT_ENTER_AS_CLICK|GUIWIN_OPT_ESC_KEY_CANCEL;

	app->SelectedCtl = app->WinInfo.ControlsList = &ListGuiCtls.Ctl;
	app->SelectedSubCtl = 0;

	app->WinInfo.Presets.LowerMask = GUIBTN_OK_SHOW|GUIBTN_CANCEL_SHOW;

	app->WinInfo.Panel.List = 0;

	GuiWinSetValue(app, GUI_WIN_SET_CONTROLS|GUI_WIN_SET_OPTIONS|GUI_WIN_SET_PANEL_ITEMS|GUI_WIN_SET_PRESET_LOWER|GUI_WIN_SET_FOCUS);

//	clearMainWindow();
 	return &ListGuiCtls;
}

static void positionPickItem(void)
{
	GuiApp->SelectedCtl = &ListGuiCtls.Ctl;
	GuiCtlScale(GuiApp);
}















// ============================== Number Pad Screen ============================

/******************* numpad_mouse() ******************
 * Called by GUI thread to process user input in
 * a number pad screen.
 */

int32_t doNumeric(const char * banner, char initValue, unsigned char limit)
{
	register int32_t		result;
	register GUINUMPAD * numpadResult;

	GuiApp->SelectedSubCtl = initValue ? initValue - '0' : GUINUM_CANCEL;
	GuiApp->WinInfo.Heading = banner;
	if (!(result = GuiNumpadShow(GuiApp, MainWin)))
	{
		numpadResult = GuiApp->NumpadResult;
		if (!initValue) numpadResult->Value = initValue;
		numpadResult->Range.Low = 0;
		numpadResult->Range.High = limit;

		while ((result = GuiAppGetMsg(GuiApp)) >= 0);
		if (result == GUIERR_DONE) result = 0;
	}

	return result;
}

#endif // NO_GUI
