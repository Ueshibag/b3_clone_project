#if !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)

#include "Main.h"
#include "Robots.h"
#include "MidiOut.h"
#include "FileLoad.h"

// SOUNDDEV structs for 4 MIDI Synth (Out)
typedef struct {
	SOUNDDEV				Info;
	uint16_t				ChansInUse;
	snd_seq_event_t	SeqEvent;
} SOUNDDEVMIDIOUT;

#if !defined(NO_SEQ_OUT_SUPPORT) && !defined(NO_MIDI_OUT_SUPPORT)
#define MIDIOUT_DEVFLAGS (DEVFLAG_MIDITYPE|DEVFLAG_SOFTMIDI|DEVFLAG_NODEVICE)
#elif !defined(NO_MIDI_OUT_SUPPORT)
#define MIDIOUT_DEVFLAGS (DEVFLAG_SOFTMIDI|DEVFLAG_NODEVICE)
#else
#define MIDIOUT_DEVFLAGS (DEVFLAG_MIDITYPE|DEVFLAG_NODEVICE)
#endif
static SOUNDDEVMIDIOUT		MidiOutSoundDev[4] = {
	{.Info.Alsa.Card=-1, .Info.DevName="Ext. Synth 1", .Info.DevFlags=MIDIOUT_DEVFLAGS},
	{.Info.Alsa.Card=-1, .Info.DevName="Ext. Synth 2", .Info.DevFlags=MIDIOUT_DEVFLAGS},
	{.Info.Alsa.Card=-1, .Info.DevName="Ext. Synth 3", .Info.DevFlags=MIDIOUT_DEVFLAGS},
	{.Info.Alsa.Card=-1, .Info.DevName="Ext. Synth 4", .Info.DevFlags=MIDIOUT_DEVFLAGS},
};

#ifndef NO_SEQ_OUT_SUPPORT
static const unsigned char SeqTypes[] = {SND_SEQ_EVENT_NOTEOFF, SND_SEQ_EVENT_NOTEON, SND_SEQ_EVENT_KEYPRESS,
SND_SEQ_EVENT_CONTROLLER, SND_SEQ_EVENT_PGMCHANGE, SND_SEQ_EVENT_CHANPRESS, SND_SEQ_EVENT_PITCHBEND};
#endif





SOUNDDEV * getNextMidiOutDev(register SOUNDDEV * sounddev)
{
	if (sounddev >= &MidiOutSoundDev[0].Info && sounddev <= &MidiOutSoundDev[2].Info)
		sounddev = (SOUNDDEV *)((char *)sounddev + sizeof(SOUNDDEVMIDIOUT));
	else if (sounddev == &MidiOutSoundDev[3].Info)
		sounddev = 0;
	else
		sounddev = &MidiOutSoundDev[0].Info;
	return sounddev;
}





void midiAllNotesOff(register SOUNDDEV * sounddev, unsigned char threadId)
{
	register unsigned short		chansInUse;
	register unsigned char		status;

	// Make sure other threads aren't accessing this SoundDev at
	// this moment. If otherwise, let other thread first finish
	while (__atomic_or_fetch(&sounddev->Lock, threadId, __ATOMIC_RELAXED) != threadId) usleep(100);

	// Output open?
	if (sounddev->Handle)
	{
		chansInUse = ((SOUNDDEVMIDIOUT *)sounddev)->ChansInUse;
		((SOUNDDEVMIDIOUT *)sounddev)->ChansInUse = 0;
		status = 0xB0;
		while (chansInUse)
		{
			if (chansInUse & 0x01)
			{
#ifndef NO_SEQ_OUT_SUPPORT
				if (sounddev->DevType == DEVTYPE_SEQ)
				{
					// Use ALSA Seq API
					register snd_seq_event_t *	ev;

					ev = &((SOUNDDEVMIDIOUT *)sounddev)->SeqEvent;

					// Send an ALL NOTES OFF
					seqInitMsg(ev, status | (123 << 8));
					snd_seq_event_output((snd_seq_t *)sounddev->Handle, ev);
				}
#ifndef NO_MIDI_OUT_SUPPORT
				else
#endif
#endif
#ifndef NO_MIDI_OUT_SUPPORT
				{
					register unsigned char *		msg;

					msg = &((SOUNDDEVMIDIOUT *)sounddev)->SeqEvent.data.raw8.d[0];
					msg[0] = status;
					msg[1] = 123;
					msg[2] = 0x00;
					snd_rawmidi_write((snd_rawmidi_t *)sounddev->Handle, msg, 3);
				}
#endif
			}

			chansInUse >>= 1;
			status++;
		}

#ifndef NO_SEQ_OUT_SUPPORT
		if (sounddev->DevType == DEVTYPE_SEQ)
			snd_seq_drain_output((snd_seq_t *)sounddev->Handle);
#endif
	}

	// Allow other threads access now
	__atomic_and_fetch(&sounddev->Lock, ~threadId, __ATOMIC_RELAXED);
}





/****************** sendMidiNote() *******************
 * Sends to a ntn/ntf to MIDI Out, if open.
 */

void sendMidiNote(register uint32_t args)
{
	register SOUNDDEVMIDIOUT *	sounddev;

	sounddev = (SOUNDDEVMIDIOUT *)RobotInfo[(args >> 16) & 0xFF].PlayDev;

	{
	register unsigned char		threadId;

	threadId = (args >> 24) & 0xFF;

	// Make sure other threads aren't accessing this SoundDev at
	// this moment. If otherwise, let other thread first finish
	while (__atomic_or_fetch(&sounddev->Info.Lock, threadId, __ATOMIC_RELAXED) != threadId) usleep(100);
	}

	// Output open?
	if (sounddev->Info.Handle)
	{
		register snd_seq_event_t *		ev;

		ev = &sounddev->SeqEvent;
		ev->data.note.note = (unsigned char)args;
		ev->data.note.velocity = (unsigned char)(args >> 8);
		ev->data.note.channel = RobotInfo[(args >> 16) & 0xFF].MidiChan;

		// Mark its midi channel in case we need to do an "All Notes Off"
		sounddev->ChansInUse |= (0x0001 << ev->data.note.channel);

#ifndef NO_SEQ_OUT_SUPPORT
		if (sounddev->Info.DevType == DEVTYPE_SEQ)
		{
			// Use ALSA Seq API
			ev->type = ev->data.note.velocity ? SND_SEQ_EVENT_NOTEON : SND_SEQ_EVENT_NOTEOFF;
			snd_seq_event_output((snd_seq_t *)sounddev->Info.Handle, ev);
			snd_seq_drain_output((snd_seq_t *)sounddev->Info.Handle);
		}
#ifndef NO_MIDI_OUT_SUPPORT
		else
#endif
#endif
#ifndef NO_MIDI_OUT_SUPPORT
		{
			ev->data.note.channel |= 0x90;
			snd_rawmidi_write((snd_rawmidi_t *)sounddev->Info.Handle, &ev->data.note.channel, 3);
		}
#endif
	}

	// Allow other threads access now
	__atomic_and_fetch(&sounddev->Info.Lock, ~((args >> 24) & 0xFF), __ATOMIC_RELAXED);
}





void sendMidiMsg(register void * robotInfo, register unsigned char threadId, register uint32_t msg)
{
	register SOUNDDEVMIDIOUT *	sounddev;

	sounddev = (SOUNDDEVMIDIOUT *)((ROBOT_INFO *)robotInfo)->PlayDev;

	while (__atomic_or_fetch(&sounddev->Info.Lock, threadId, __ATOMIC_RELAXED) != threadId) usleep(100);

	if (sounddev->Info.Handle)
	{
		register snd_seq_event_t *		ev;

		ev = &sounddev->SeqEvent;
		msg &= 0xfffffff0;
		msg |= ((ROBOT_INFO *)robotInfo)->MidiChan;

#ifndef NO_SEQ_OUT_SUPPORT
		if (sounddev->Info.DevType == DEVTYPE_SEQ)
		{
			seqInitMsg(ev, msg);
			snd_seq_event_output((snd_seq_t *)sounddev->Info.Handle, ev);
			snd_seq_drain_output((snd_seq_t *)sounddev->Info.Handle);
		}
#ifndef NO_MIDI_OUT_SUPPORT
		else
#endif
#endif
#ifndef NO_MIDI_OUT_SUPPORT
		{
			ev->data.control.channel = (unsigned char)msg;
			msg >>= 8;
			ev->data.control.unused[0] = (unsigned char)msg;
			if (msg & 0x8000)
				msg = 2;
			else
			{
				ev->data.control.unused[1] = (unsigned char)(msg >> 8);
				msg = 3;
			}
			snd_rawmidi_write((snd_rawmidi_t *)sounddev->Info.Handle, &ev->data.note.channel, msg);
		}
#endif
	}

	// Allow other threads access now
	__atomic_and_fetch(&sounddev->Info.Lock, ~threadId, __ATOMIC_RELAXED);
}

#endif // !defined(NO_MIDI_OUT_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)


#if !defined(NO_MIDI_IN_SUPPORT) || !defined(NO_MIDI_OUT_SUPPORT)

/****************** closeMidiOutDev() *****************
 * Closes MIDI intput/output if open.
 *
 * Called only by main (GUI) thread.
 */

void closeMidiOutDev(register SOUNDDEV * sounddev)
{
	register snd_rawmidi_t *	handle;

	if ((handle = (snd_rawmidi_t *)sounddev->Handle))
	{
		while (__atomic_or_fetch(&sounddev->Lock, GUITHREADID, __ATOMIC_RELAXED) != GUITHREADID) usleep(100);

		snd_rawmidi_close(handle);
		clearSoundDev(sounddev);

		__atomic_and_fetch(&sounddev->Lock, ~GUITHREADID, __ATOMIC_RELAXED);
	}
}

#if !defined(NO_MIDI_OUT_SUPPORT)

/******************** openMidiOut() *******************
 * Opens Raw MIDI output device.
 *
 * RETURN: 0 if success, or an error msg.
 *
 * Caller must closeMidiOutDev() first.
 *
 * Called only by main (GUI) thread.
 */

const char * openMidiOut(register SOUNDDEV * sounddev)
{
	if (sounddev->Alsa.Card != -1 && sounddev->DevType == DEVTYPE_RAWMIDI)
	{
		while (__atomic_or_fetch(&sounddev->Lock, GUITHREADID, __ATOMIC_RELAXED) != GUITHREADID) usleep(100);

		if (snd_rawmidi_open(0, (snd_rawmidi_t **)&sounddev->Handle, (char *)TempBuffer, 0) < 0)
		{
			sounddev->Handle = 0;
			sprintf((char *)TempBuffer, "Can't open %s", sounddev->DevName);
			__atomic_and_fetch(&sounddev->Lock, ~GUITHREADID, __ATOMIC_RELAXED);
			return (char *)TempBuffer;
		}

		__atomic_and_fetch(&sounddev->Lock, ~GUITHREADID, __ATOMIC_RELAXED);
	}

	return 0;
}

#endif	// !NO_MIDI_OUT_SUPPORT
#endif	// !NO_MIDI_OUT_SUPPORT || !NO_MIDI_IN_SUPPORT

#if !defined(NO_SEQ_OUT_SUPPORT)

/******************** openSeqOut() *******************
 * Opens ALSA sequencer output device.
 *
 * RETURN: 0 if success, or an error msg.
 *
 * Caller must closeSeqDev() first.
 *
 * Called only by main (GUI) thread.
 */

const char * openSeqOut(register SOUNDDEV * sounddev)
{
	// Is a SEQ output dev chosen?
	if (sounddev->DevType == DEVTYPE_SEQ && sounddev->Alsa.Card != -1)
	{
		while (__atomic_or_fetch(&sounddev->Lock, GUITHREADID, __ATOMIC_RELAXED) != GUITHREADID) usleep(100);

		// Use ALSA Seq API
		if (!(sounddev->Handle = openAlsaSeq(&WindowTitle[0]))) goto err;

		if ((sounddev->Alsa.Card = snd_seq_create_simple_port((snd_seq_t *)sounddev->Handle, sounddev->DevName,
				SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ, SND_SEQ_PORT_TYPE_SOFTWARE|SND_SEQ_PORT_TYPE_MIDI_GENERIC|SND_SEQ_PORT_TYPE_APPLICATION)) < 0)
		{
			goto err;
		}

		// If a client specified, connect to it
		if (sounddev->DevHash && snd_seq_connect_to((snd_seq_t *)sounddev->Handle, sounddev->Alsa.Card, sounddev->Alsa.Dev, sounddev->Alsa.SubDev) < 0)
		{
			sprintf((char *)TempBuffer, "Can't connect %s to other software", sounddev->DevName);
err:		closeSeqDev(sounddev);	// unlocks
			return (char *)TempBuffer;
		}

		// Init the seq event
		{
		register snd_seq_event_t *	ev;

		ev = &((SOUNDDEVMIDIOUT *)sounddev)->SeqEvent;
		snd_seq_ev_clear(ev);
		snd_seq_ev_set_source(ev, sounddev->Alsa.Card);
		snd_seq_ev_set_subs(ev);
		snd_seq_ev_set_direct(ev);
		}

		__atomic_and_fetch(&sounddev->Lock, ~GUITHREADID, __ATOMIC_RELAXED);
	}

	return 0;
}

void seqInitMsg(register snd_seq_event_t * ev, register uint32_t msg)
{
	ev->type = SeqTypes[((msg & 0xf0) >> 4) - 8];
	ev->data.note.channel = msg & 0x0F;
	msg >>= 8;
	switch (ev->type)
	{
		case SND_SEQ_EVENT_CONTROLLER:
			ev->data.control.param = (msg & 0xff);
			ev->data.control.value = ((msg >> 8) & 0xff);
			break;
		case SND_SEQ_EVENT_CHANPRESS:
		case SND_SEQ_EVENT_PGMCHANGE:
			ev->data.control.value = (msg & 0xff);
			break;
	}
}

#endif	// !NO_SEQ_OUT_SUPPORT

#if !defined(NO_SEQ_IN_SUPPORT) || !defined(NO_SEQ_OUT_SUPPORT)

/****************** closeSeqDev() *****************
 * Closes sequencer input/output if open.
 *
 * Called only by main (GUI) thread.
 */

void closeSeqDev(register SOUNDDEV * sounddev)
{
	register snd_seq_t *		handle;

	if ((handle = (snd_seq_t *)sounddev->Handle))
	{
		while (__atomic_or_fetch(&sounddev->Lock, GUITHREADID, __ATOMIC_RELAXED) != GUITHREADID) usleep(100);

		if (!(sounddev->DevFlags & DEVFLAG_INPUTDEV)) midiAllNotesOff(sounddev, GUITHREADID);

		// Close the port
		if (sounddev->Alsa.Card >= 0) snd_seq_delete_simple_port(handle, sounddev->Alsa.Card);

		clearSoundDev(sounddev);

		__atomic_and_fetch(&sounddev->Lock, ~GUITHREADID, __ATOMIC_RELAXED);

		// Also close the seq handle if no other MIDI ports are using it
		sounddev = 0;
		while ((sounddev = getNextDevice(sounddev)))
		{
			if (sounddev->Handle == handle && sounddev->DevType == DEVTYPE_SEQ) goto out;
		}

		closeAlsaSeq();
	}

out:
	return;
}

#endif	//  !NO_SEQ_OUT_SUPPORT || !NO_SEQ_IN_SUPPORT
