#include <stdint.h>

#ifndef BB_NO_GUI
unsigned char isHumanScreen(void);
uint32_t ctl_set_cmd_switch(register GUICTL *);
void showHelpScreen(register const char *);
char * numToNoteName(register char *, register unsigned char);
void setMidiCmdChordModel(register unsigned char);
uint32_t ctl_add_asn(register GUICTL *);
const char * getChanStr(register unsigned char, register char *);
void handle_setup_menu(register unsigned char);
const char * getGmCtl(unsigned char);
void numToPitch(void *, unsigned char);
void doPickAudioOutDev(void);
void	doSetupScreen(void);
void	enterSetupScreen(void);
void	positionSetupGui(void);
void endSplitPoint(void);
void doNoteScreen(register const char *, register unsigned char);
void endNotePoint(void);
void ctl_set_default(register GUICTL *);
void play_off_state(void);
void updateReverbCtls(void);
unsigned char get_click_delay(void);
void set_click_delay(register unsigned char);
GUICTL_LIST * getActionsList(void);
#endif
const char * getMusicianName(register unsigned char);

extern VOIDRETFUNC 	ReturnFunc;
