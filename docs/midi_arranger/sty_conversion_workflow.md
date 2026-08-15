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
grep "Marker_t" sortie.csv > sections.txt
```

Yamaha styles embed text markers naming each section directly in the MIDI
data. Expect to see something like `Main A`, `Main B`, `Fill In AA`,
`Fill In BB`, `Intro A`, `Ending A`, etc. — our own naming convention
(`main_a`, `fill_aa`, `intro_a`, `ending_a`, see
`docs/midi_arranger/spec_bibliotheque_styles.md`) is deliberately modeled
on this Yamaha convention, so the mapping from marker text to our pattern
id is usually mechanical.

Each section's length in ticks is simply the tick-time delta between one
marker and the next. `sections.txt` is the reference for these boundaries
— step 5's extraction script needs them.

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

**Why this matters more than it looks.** Nothing downstream re-checks
this hypothesis for you:
- **Step 5** consumes the channel→instrument mapping *as-is* to build the
  extracted sections — it doesn't verify it, it relies on it.
- **Step 6** is purely mechanical (tick-length fixup) — it never looks at
  instrument identity.
- **Step 7** only validates JSON structure (`StyleLoader::load_from_directory`)
  — a style with a channel mapped to the wrong role still loads
  "successfully," because structural validity and musical correctness
  are two different things.
- **Step 8** is the only other point where a wrong guess surfaces — but by
  then it's mixed into the full arrangement, which makes it considerably
  harder to tell *which* channel is misidentified than catching it here,
  in isolation.

In other words: whatever you conclude in this step propagates silently
all the way to the final listening pass unless step 4 catches it first.

## Step 4 — Verify by ear, one isolated channel at a time

Render each channel on its own (mute/strip every other channel) through
FluidSynth with a GM soundfont, and listen.

Use `scripts/isolate_channel.py` (repo root) for the extraction — it
strips every message that isn't on the target channel while correctly
re-timing what's left: the delta-time of each *discarded* message is
carried forward and added to the next *kept* message's delta-time, so the
isolated channel's absolute timing stays exactly correct instead of
compressing the silences between its notes. Meta messages (tempo, time
signature) have no channel and are always kept.

```bash
# Isolate channel 0 from an already-extracted section
python3 scripts/isolate_channel.py main_a.mid main_a_channel0.mid --channel 0

# Listen
fluidsynth -a alsa -m alsa_seq ~/GeneralUser-GS.sf2 main_a_channel0.mid
```

To quickly audition every channel in turn:

```bash
for ch in 0 1 2 3 4 5 6 7; do
    python3 scripts/isolate_channel.py main_a.mid /tmp/ch${ch}.mid --channel $ch
    echo "=== Channel $ch — Ctrl+C to move to the next one ==="
    fluidsynth -a alsa -m alsa_seq ~/GeneralUser-GS.sf2 /tmp/ch${ch}.mid
done
```

Channel numbering follows the project's convention: **0-indexed (0-15)**,
matching the raw MIDI byte, not the 1-16 display convention some
hardware/DAWs use.

This is the step that actually confirms a channel's real musical role —
walking bass line, comping guitar stabs, sustained pad, drum kit, etc.
Yamaha's own metadata is a good starting hypothesis but not always
accurate enough to skip this check.

**What you're actually listening for.** The goal is not to name the GM
instrument you hear — it's to identify the channel's *functional role* in
our own instrument vocabulary (`drums`, `bass`, `guitar`, `piano`,
`strings`, see `spec_bibliotheque_styles.md`), because that's what
determines how `pattern_sequencer`/`voicing_engine` render it (e.g.
sustained chords vs. filtered rhythmic stabs). The timbre Yamaha happened
to assign to that channel doesn't have to match the timbre we eventually
choose in our own `style.json` — "I hear a piano on channel 0" is not by
itself an actionable conclusion. Ask instead: *what is this channel
doing*, not *what does it sound like*.

Rough listening guide:

| What you hear | Likely role |
|---|---|
| Single notes only (no chords), low register, follows the harmony | `bass` |
| Percussive, unpitched, no clear melody | `drums` |
| Short, punchy chord stabs, syncopated ("chunk-chunk") | `guitar` (comping) |
| Long sustained chords, little rhythmic movement | `strings` / pad |
| Chords or arpeggios, denser/wider voicing than the guitar-style stabs | `piano` |

**When it's genuinely ambiguous** (piano vs. guitar comping is the usual
culprit — both often play short supporting chords): fall back on step 3's
`Program_c` hypothesis as a *tie-breaker*, not a starting assumption. A
wrong call here isn't fatal — it will surface at step 8's full listening
pass, just harder to pinpoint amid the full mix than it would have been
here.

**Note on soundfonts:** FluidSynth does not ship with one — the package
only provides the synthesis engine. Reuse the same GeneralUser GS file
already deployed for the arranger's own accompaniment (see
`decisions.md`), so what you hear while vetting a style matches what the
real hardware will eventually play:

```bash
curl -L -o ~/GeneralUser-GS.sf2 \
    https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/main/GeneralUser-GS.sf2
```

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
- [ ] `mido` installed (`pip install mido --break-system-packages`) — used
      by `scripts/isolate_channel.py`
- [ ] The purchased `.sty` file
- [ ] A GM soundfont for listening checks — FluidSynth does **not** bundle
      one, download GeneralUser GS (see step 4) if not already on hand
- [ ] `build_all_sections.py` and the engine build (for steps 5-8)
