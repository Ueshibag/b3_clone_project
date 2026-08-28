#include <stdint.h>
#include "PickDevice.h"
extern unsigned char	HHvalue;
extern unsigned char	CmdSwitchNote;
extern unsigned char	SplitPoint;
extern unsigned char	MasterMidiChan;
extern char				BassOct;
extern unsigned char *	BytePtr;

// The ID for each category of actions
#define MAPID_TEMPO				0
#define MAPID_PLAY				1
#define MAPID_TRANSPOSE			2
#define MAPID_STYLE				3
#define MAPID_VARIATION			4
#define MAPID_SOLOPATCH			5
#define MAPID_SUSTAIN			6
#define MAPID_DRUMS				7
#define MAPID_BASS				8
#define MAPID_GTR					9
#define MAPID_PAD					10
#define MAPID_MUTE				11
#define MAPID_REVERB				12
#define MAPID_SONGSHEET			13
#define MAPID_MISC				14
#define MAPID_MIDICHORD			15

#ifndef BB_NO_GUI
void formatMouseBtnLabel(char *, unsigned char);
void checkForCatSelection(void);
void endClearNote(void);
unsigned char limitMouseBtn(register unsigned char);
void doMouseChordBtn(void);
void * drawActionAssign(register uint32_t, register uint32_t);
void startMidiTest(void);
uint32_t transpose(register unsigned char, register unsigned char);
int makeAsnHelpStr(void);
void saveCmdAssigns(void);
void chooseActionsList(register unsigned char);
void doMidiMsgAsn(void);
void doMidiNoteAsn(void);
void doMouseBtnAsn(void);
void doPcKeyAsn(void);
void positionCmdAsnGui(void);
void resetActionsList(register GUICTL_LIST *);
void eraseSelAction(void);
void updateMidiClock(void);
void updateMidiView(void);
int isMidiInSiphon(register MIDIINSIPHON *);
int32_t drawActionsList(void *, GUIAPPHANDLE);
const char * getCmdKeyStr(void);
char * makeSongCmdStr(unsigned char *, char *);
void doSongActionAsn(void);
#endif
void freeActionAssigns(void);
uint32_t doSongCmd(register unsigned char *);
unsigned char isNoteAssign(void);
uint32_t cancel_midi_taptempo(void);
void midiviewDone(void);
int openAllMidiIns(void);
int	openMidiIn(register SOUNDDEV *);
void	closeMidiIn(register SOUNDDEV *);
SOUNDDEV * getNextMidiInDev(register SOUNDDEV *);
void setMidiInSiphon(register MIDIINSIPHON *, register unsigned char);
void updChansInUse(void);
void endCmdMode(void);
unsigned char doMouseorKeyCmd(register uint32_t, register unsigned char);
void initMidiCtlrVars(void);unsigned char indexToMapId(unsigned char);
unsigned char mapidToIndex(unsigned char);
void loadCmdAssigns(char *, uint32_t);
