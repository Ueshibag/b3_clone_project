SOUNDDEV	*		getNextAudioOutDev(register SOUNDDEV *);
SOUNDDEV	*		getNextAudioInDev(register SOUNDDEV *);

// PLAYZONE_INFO->Flags

// For Drum musician
#define PLAYZONEFLAG_HHOPEN			0x01
#define PLAYZONEFLAG_HHPEDALOPEN		0x02
#define PLAYZONEFLAG_HHPEDALCLOSE	0x04
#define PLAYZONEFLAG_HHCLOSED			0x08
#define PLAYZONEFLAG_HHHALFOPEN		0x10

// For non-Drum musicians
#define PLAYZONE_RELEASE_USES_VEL	0x08
#define PLAYZONEFLAG_SUSLOOP			0x10

// Both
#define PLAYZONEFLAG_ALWAYS_FADE		0x20
#define PLAYZONEFLAG_TOUCH_TRIGGER	0x40
#define PLAYZONEFLAG_CC_TRIGGER		0x80


unsigned char	checkMusicianWaves(void);
void				unloadMusician(register unsigned char, register unsigned char);
void				unloadAllInstruments(void);
const char *	AudioGetErrorMsg(unsigned char err);
void				finishWaveLoad(register unsigned short);
unsigned char getLastBassVelocity(void);
void setLastBassVelocity(unsigned char);
uint16_t			shorten_name(register char *, uint16_t, unsigned char);
unsigned char	updateBassNote(register const unsigned char *);
unsigned char	changeGtrChord(register const unsigned char *);
void				setReverbParam(uint32_t, register uint32_t);
uint32_t			getReverbParam(register uint32_t);
const char *	open_libjack(void);
uint32_t			xrun_count(register int32_t);
void				initAudioVars(void);
void				loadInstrument(char *, uint32_t, unsigned char);
void				freeAudio(register unsigned char);
unsigned char	waveSampleRateFactor(register unsigned char);
unsigned char	allocAudio(void);
unsigned char	startDrumNote(uint32_t);
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
void				stopAllDrumNotes(register unsigned char);
#endif
void				startBassNote(unsigned char, unsigned char, unsigned char);
void				stopBassNote(register unsigned char, register unsigned char);
void				stopAllBassNotes(register unsigned char);
uint32_t		 	changePadInstrument(register uint32_t);
void *			getPadCached(register unsigned char);
unsigned char	getPadPgmNum(void);
void				startPadVoices(unsigned char *, unsigned char);
uint32_t			fadePadVoices(register unsigned char, register unsigned char);
void				startSoloNote(uint32_t);
void				stopSoloNote(uint32_t);
void				stopAllSoloNotes(void);
void				stopGtrString(register unsigned char, unsigned char);
void				startGtrString(register unsigned char, register unsigned char, register unsigned char, unsigned char);
void				clear_banksel(void);
void				set_thread_priority(void);

void				toggleReverb(register char);
uint32_t			setReverbVol(register unsigned char);
uint32_t			setMasterVol(register unsigned char);
unsigned char	getMasterVol(void);
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
uint32_t			setInstrumentVol(register ROBOT_INFO *, register unsigned char, register unsigned char);
#else
uint32_t			setInstrumentVol(register ROBOT_INFO *, register unsigned char);
#endif
uint32_t			set_vol_boost(register ROBOT_INFO *, register unsigned char, register unsigned char);
unsigned char	lockInstrument(register unsigned char);
void				unlockInstrument(register unsigned char);
void				unloadReverb(void);
char				loadReverb(void);
void				setReverbRate(void);
void				set_expression(register ROBOT_INFO *, register unsigned char);
void				set_pressure(register ROBOT_INFO *, register unsigned char);
uint32_t			set_sustain(register ROBOT_INFO *, register unsigned char, register unsigned char);
void				set_legato(register ROBOT_INFO *, register unsigned char, register unsigned char);

const void *	getNextInstrument(register const INS_INFO *, register uint32_t);
const char *	isHiddenPatch(register const INS_INFO *, register uint32_t);
const char *	getInstrumentName(register const INS_INFO *);
const void *	findInstrumentByStr(register const char *, register unsigned char);
#define SETINS_BYINDEX 		0x00010000
#define SETINS_SHOWHIDDEN	0x00020000
#define SETINS_QUERYONLY	0x01000000
#define SETINS_NO_MSB		0x00008000
#define SETINS_NO_LSB		0x00800000
uint32_t		 	setInstrumentByNum(register ROBOT_INFO *, register uint32_t);
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
uint32_t			setInstrumentByPtr(register const INS_INFO *, register uint32_t, register unsigned char);
#else
uint32_t			setInstrumentByPtr(register const INS_INFO *, register uint32_t);
#endif
unsigned char	lockRobot(register ROBOT_INFO *, register unsigned char);
void				unlockRobot(register ROBOT_INFO *, register unsigned char);
#ifndef BB_NO_GUI
uint32_t			findSoloInstrument(register char);

unsigned char * saveAudioConfig(register unsigned char *);
#endif
int 				loadAudioConfig(register unsigned char *, register unsigned long);

extern unsigned char		SustainPedal;
extern unsigned char		LegatoPedal;
extern unsigned char		PgmNum;
