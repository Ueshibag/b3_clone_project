# Converting a Yamaha .STY file into a midi_arranger style

Reference workflow for enriching the style library (e.g. adding a new
rhythm to the "Blues & Soul" family). Written from the process used to
build `Chicago12bar` and `BarryDisco`.

## Background: what's inside a .STY file

`.STY` is Yamaha's proprietary auto-accompaniment style format for their
arranger keyboards (PSR/Tyros/Genos series). Under the hood it's a
Standard MIDI File (SMF) carrying the actual note data, plus custom chunks
(`CASM`, `CDF1`) that encode section boundaries, channel-to-part
assignments, and chord/harmony split points that the Yamaha keyboard's own
firmware uses to drive its accompaniment engine. We don't need to parse
those custom chunks directly — everything we need can be recovered from
the plain MIDI content plus the text markers Yamaha embeds in each track.

## Step 1 — Convert the .STY to a readable CSV

```bash
midicsv fichier.sty sortie.csv
```

`midicsv` (available via `apt install midicsv` on most distros) turns the
binary MIDI stream into one CSV line per event: track, absolute tick time,
event type, and its parameters. This CSV is the working surface for every
step that follows — nothing else touches the original `.sty` file again.

**Gotcha to watch for:** a small number of older/particular `.sty` files
wrap the SMF data inside an outer RIFF container rather than being a bare
SMF. If `midicsv` fails outright or produces a suspiciously tiny file,
check the file's magic bytes (`xxd fichier.sty | head`) — a RIFF-wrapped
file needs the SMF chunk extracted first before `midicsv` can read it.

## Step 2 — Locate the sections

```bash
grep "Marker_t" sortie.csv
```

Yamaha styles embed text markers naming each section directly in the MIDI
data. Expect to see something like `Main A`, `Main B`, `Fill In AA`,
`Fill In BB`, `Intro A`, `Ending A`, etc. — our own naming convention
(`main_a`, `fill_aa`, `intro_a`, `ending_a`, see
`docs/midi_arranger/spec_bibliotheque_styles.md`) is deliberately modeled
on this Yamaha convention, so the mapping from marker text to our pattern
id is usually mechanical.

Each section's length in ticks is simply the tick-time delta between one
marker and the next. Write these boundaries down (or better, into a small
notes file) — step 5's extraction script needs them.

## Step 3 — Identify channels and instrument roles

Scan for `Program_c` (Program Change) events, one per channel, to get a
first hypothesis of what each channel plays (e.g. channel 2 = Acoustic
Bass, channel 10 = Standard Drum Kit).

**Don't trust this alone.** Two caveats specific to Yamaha styles:
- Custom/proprietary voices are often selected via Bank Select
  (`Control_c` 0 and 32) *combined* with the program number, not the GM
  program number alone — the raw `Program_c` value can be misleading on
  its own.
- Yamaha's internal channel layout convention (roughly: Rhythm1, Rhythm2,
  Bass, Chord1, Chord2, Pad, Phrase1, Phrase2 across channels 1-8) is a
  strong prior, but individual styles do deviate from it.

Treat this step as producing a *hypothesis* to verify in step 4, not a
final answer.

## Step 4 — Verify by ear, one isolated channel at a time

Render each channel on its own (mute/strip every other channel, or export
a single-channel MIDI file) through FluidSynth with a GM soundfont, and
listen.

```bash
fluidsynth -a alsa -m alsa_seq /path/to/soundfont.sf2 channel_isolated.mid
```

This is the step that actually confirms a channel's real musical role —
walking bass line, comping guitar stabs, sustained pad, drum kit, etc.
Yamaha's own metadata is a good starting hypothesis but not always
accurate enough to skip this check.

## Step 5 — Automated section extraction

Run `build_all_sections.py` (the Python script used for both existing
styles) against the CSV, feeding it the section boundaries from step 2
and the confirmed channel→instrument mapping from steps 3-4. It splits
the single CSV into one `.mid` file per section (`main_a.mid`,
`fill_aa.mid`, `intro_a.mid`, `ending_a.mid`, ...) and scaffolds the
matching `roles.json` humanization metadata for each.

## Step 6 — Fix up pattern lengths (C++)

Run each extracted section through our own `style_library::MidiFile`
read/write round-trip. Raw extraction can leave `length_ticks` slightly
off from a clean bar-aligned value — `PatternSequencer`'s looping logic
needs an exact match, so this pass recomputes and corrects it
programmatically rather than by hand.

## Step 7 — Verify the style loads cleanly

```cpp
style_library::StyleLoader::load_from_directory("path/to/NewStyle");
```

Catches structural problems before you ever try to play the style:
malformed `style.json`, a `roles.json` referencing a pattern that doesn't
exist, missing required fields, etc.

## Step 8 — Full listening demo

```bash
style_player_cli --style path/to/NewStyle | fluidsynth -a alsa -m alsa_seq /path/to/soundfont.sf2 -
```

(exact piping syntax depends on `style_player_cli`'s current CLI — check
`--help`). This renders the *whole* style end to end through our own
playback path, section by section, which is what catches problems that
only show up in musical context — a channel that sounded right in
isolation but clashes harmonically, a section boundary that pops or
glitches, a transposition error, etc.

## Prerequisites checklist before starting

- [ ] `midicsv` installed
- [ ] The purchased `.sty` file
- [ ] A GM soundfont for listening checks (GeneralUser GS is already in
      use elsewhere in this project)
- [ ] `build_all_sections.py` and the engine build (for steps 5-8)
