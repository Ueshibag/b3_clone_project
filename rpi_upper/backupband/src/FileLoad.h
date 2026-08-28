#include <stdint.h>
#include <pthread.h>
#include "PickDevice.h"

void * (THREADFUNC)(void *);

#define FILEFLAG_NOEXIST	0x80
#define FILEFLAG_NO_NUL		0x40
#define FILEFLAG_LOAD_AT_BUFEND 0x20

uint32_t			get_out_dev_count(void);
uint32_t			getDeviceIndex(register SOUNDDEV *);
SOUNDDEV *		getNextOutDevice(register SOUNDDEV *);
void				openConfigDevs(void);
void				saveConfig(void);
void				find_prefs_dir(void);
SOUNDDEV *		getNextDevice(register SOUNDDEV *);
void				closeSoundDevice(register SOUNDDEV *, register unsigned char);
void				closeAllSoundDevices(void);
int				create_config_file(const char *);
unsigned char	parse_config_flags(register uint32_t);
uint32_t			load_config_file(register const char *, register unsigned char);
void				saveConfig(void);
void *			serviceLoadThread(void);
void				abort_load(void);
uint32_t			get_style_datapath(register char *);
uint32_t			get_songs_datapath(register char *);
int				startLoadThread(register uint32_t);
uint32_t		 	load_text_file(const char *, unsigned char);
void				format_text_err(register const char *, register uint32_t, register unsigned char *);
void				format_file_err(register const char *, register int, register unsigned char);
uint32_t			getInstrumentPath(register char *);
int				loadDataSets(register unsigned short);
char				prompt_retry(register const char *);

extern unsigned short	WhatToLoadFlag;
extern unsigned char		IgnoreFlag;
extern const char *		NamePtr;
extern unsigned char		DataPathFlag;
extern const char			TxtExtension[];
extern uint32_t	 		NumCmdLineArgs;
extern char **				CmdLineArgs;

// loadDataSets()
#define LOADFLAG_WAVES			0x0001
#define LOADFLAG_INPROGRESS	0x0001
#define LOADFLAG_STYLES			0x0002
#define LOADFLAG_SONGS			0x0004
#define LOADFLAG_ASSIGNS		0x0008
#define LOADFLAG_DRUMS			0x0010
#define LOADFLAG_BASSES			0x0020
#define LOADFLAG_GTRS			0x0040
#define LOADFLAG_PAD_AND_SOLO	0x0080
#define LOADFLAG_AUDIODEV		0x0100
#define LOADFLAG_CONFIG			0x0200
#define LOADFLAG_INSTRUMENTS (LOADFLAG_DRUMS|LOADFLAG_BASSES|LOADFLAG_GTRS|LOADFLAG_PAD_AND_SOLO)
