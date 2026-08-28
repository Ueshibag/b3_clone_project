SOUNDDEV *		getNextMidiOutDev(register SOUNDDEV *);
void				sendMidiNote(register uint32_t);
void				sendMidiMsg(register void *, register unsigned char, register uint32_t);
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)
void				midiAllNotesOff(register SOUNDDEV *, unsigned char);
#endif
#if !defined(NO_SEQ_OUT_SUPPORT) || !defined(NO_SEQ_IN_SUPPORT)
void				closeSeqDev(register SOUNDDEV *);
#if !defined(NO_SEQ_OUT_SUPPORT)
const char *	openSeqOut(register SOUNDDEV *);
void				seqInitMsg(register snd_seq_event_t *, register uint32_t);
#endif
#endif
#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_MIDI_IN_SUPPORT)
const char *	openMidiOut(register SOUNDDEV *);
void				closeMidiOutDev(register SOUNDDEV *);
#endif

