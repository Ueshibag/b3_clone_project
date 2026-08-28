#include <stdint.h>

#ifndef NO_SONGSHEET_SUPPORT
#pragma pack(1)
typedef struct {
	void *			Style;
	unsigned char	Variation;
} STYLEPARAMS;
#pragma pack()
#endif

#define VARFLAG_DEFAULT_END		0x80
#define VARFLAG_HAS_HALFMEAS		0x40

#pragma pack(1)
// Prepended to STYLE_VARIATION to maintain a linked list
struct VARIATION_HEAD {
	struct VARIATION_HEAD *	Next;
	uint32_t						Name;			// Name hash formed from filename
};

// Holds the data for a drum, bass, or guitar variation
typedef struct {
	unsigned char				NumPtns;		// How many total 1 measure patterns. Max=127.
	union {
	unsigned char				NumFills;	// Drums: How many total 1 measure fill patterns. or'ed with VARFLAG_DEFAULT_END if using DefaultDrumEnding pattern
	unsigned char				Flags;		// Bass/Gtr/Pad: Flag bits
	};
	unsigned char				NumChains;	// How many total chains
	unsigned char				Chains[1];	// Variable-sized array holding the chains/patterns
} STYLE_VARIATION;

#pragma pack()

int				isStyleQueued(void);
uint32_t			update_play_style(register void *, register unsigned char);
unsigned char	getMeasureTime(void);
void				setAccompEvtPtr(unsigned char);
uint32_t			change_style(register unsigned char, register char *, register unsigned char);
uint32_t			selectStyleCategory(register unsigned char);
uint32_t			selectStyle(register unsigned char, register unsigned char);
uint32_t			selectStyleByPtr(register void *, register unsigned char);
void				cycleStyleCategory(void);
unsigned char	getStyleDefPgm(register unsigned char);
void *			getStyleCategory(register void *);
const char *	getStyleCategoryName(register void *);
void *			getCurrentStyleCategory(void);
void *			getStyle(register void *);
void *			getFirstStyle(register void *);
char *			copyStyleName(register char *, register void *);
char *			getStyleName(register void *);
void *			getCurrentStyle(void);
void *			getPrevStyle(void);
unsigned char	lockStyle(register unsigned char);
void				unlockStyle(register unsigned char);
uint32_t			queueEndVariation(register unsigned char);
#ifndef NO_SONGSHEET_SUPPORT
void *			song_get_style(register const char *);
uint32_t			song_set_style(register void *);
uint32_t			queueNextDrumMeas(STYLEPARAMS *);
#else
uint32_t			queueNextDrumMeas(void);
#endif

#define VARIATION_VERSE		0
#define VARIATION_CHORUS	1
#define VARIATION_BRIDGE	2
#define VARIATION_INTRO		3
#define VARIATION_ENDING	4
#define NUM_OF_VARIATIONS	5

#define VARIATION_INPLAY	0
#define VARIATION_USER		1
unsigned char getCurrVariationNum(register unsigned int);
void				updateStyleCategory(void);
unsigned char	isVariation(register unsigned char, register void *);
uint32_t			setStyleVariation(register unsigned char, register unsigned char);
void				abrupt_stop_play(register unsigned char);
unsigned char	getStyleDefTempo(void);
void				loadStyle(void *, const char *);
void				freeAccompStyles(void);
void *			create_style_category(const char *);
uint32_t			playFillAndAdvance(register unsigned char);
unsigned char	lockVariation(register unsigned char);
void				unlockVariation(register unsigned char);
unsigned char	getEventTime(register unsigned char);
void				seq_robots(register unsigned char);
uint32_t			seq_drum_robot(register unsigned char);
void				seq_bass_event(register unsigned char, register unsigned char);
void				seq_gtr_event(register unsigned char, register unsigned char);
uint32_t			seq_pad_event(register unsigned char, register unsigned char);
void				initVariations(void);

#define GTREVTFLAG_PITCHDOWN		0x20
#define GTREVTFLAG_PITCHUP			0x40
#define GTREVTFLAG_SCALESTEP		0x80
#define GTREVTFLAG_SCALESTEPMASK	0x07
#define GTREVTFLAG_STRINGNUMMASK	0x0F
#define GTREVTFLAG_STEPOFFMASK	0xA0
#define GTREVTFLAG_STEPOFF			0xA0
#define GTREVTFLAG_STEPOFFFLAG	0x20
#define GTREVTFLAG_STRINGOFFMASK	0xE0
#define GTREVTFLAG_STRINGOFF		0x60
#define GTREVTFLAG_NONNOTEMASK	0xF0
#define GTREVTFLAG_NONNOTEID		0x10

#define BASSEVTFLAG_OCTDOWN			0x08
#define BASSEVTFLAG_OCTUP				0x10
#define BASSEVTFLAG_SCALESTEPMASK	0x07
#define BASSEVTFLAG_NOTEOFF			0x80
#define BASSEVTFLAG_NOT_ON				0x80
