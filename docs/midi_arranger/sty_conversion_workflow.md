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
The same package also ships `csvmidi`, the reverse tool (CSV → MIDI),
used in step 3 below to reconstruct a full playable `.mid` file.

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
— step 4's extraction script needs them.

## Step 3 — Verify by ear, one isolated channel at a time

Render each channel on its own (mute/strip every other channel) through
FluidSynth with a GM soundfont, and listen. This is the *only* step that
identifies each channel's role — there's no upfront hypothesis to form
first (an earlier version of this workflow scanned `Program_c` events for
a preliminary guess, but that added no precision beyond what systematic
listening already gives, since every channel gets auditioned here
regardless — see `decisions.md`).

Use `scripts/isolate_channel.py` (repo root) for the extraction — it
strips every message that isn't on the target channel while correctly
re-timing what's left: the delta-time of each *discarded* message is
carried forward and added to the next *kept* message's delta-time, so the
isolated channel's absolute timing stays exactly correct instead of
compressing the silences between its notes. Meta messages (tempo, time
signature) have no channel and are always kept.

Isolate from the **whole style**, not a single section — per-section
`.mid` files don't exist yet at this point (they're produced by step 4,
which comes *after* this one). Reconstruct a full playable `.mid` from
`sortie.csv` with `csvmidi` (the reverse tool from the same `midicsv`
package, see step 1) and isolate from that instead. This has a side
benefit too: you hear the channel's role across *every* section in one
pass (Main, Fill, Ending...), which is a more robust check than any single
section alone.

```bash
# Reconstruct the full style as one playable .mid
csvmidi sortie.csv full.mid

# Isolate channel 0 across the whole style
python3 scripts/isolate_channel.py full.mid full_channel0.mid --channel 0

# Listen
fluidsynth -a alsa -m alsa_seq ~/GeneralUser-GS.sf2 full_channel0.mid
```

To systematically audition every channel in turn, first find out which
channels are actually used — a style rarely uses all 16, and they aren't
necessarily contiguous (drums often sit on channel 9, for instance).
Channel-carrying event types in the CSV all end in `_c` (`Program_c`,
`Note_on_c`, `Note_off_c`, `Control_c`, ...), with the channel as the 4th
comma-separated field:

```bash
grep "_c," sortie.csv | awk -F', ' '{print $4}' | sort -n -u
```

To systematically audition every channel in turn, use
`scripts/audition_channels.sh` — it extracts the used channels itself
(same `grep "_c,"` logic as above) and loops through them:

```bash
scripts/audition_channels.sh sortie.csv full.mid ~/GeneralUser-GS.sf2
```

At each channel's `fluidsynth` prompt, type `quit` + Enter to move to the
next one — that's fluidsynth's own interactive shell command (it runs
without `-i` here, so it drops into its normal interactive prompt rather
than exiting on its own). The script still traps `INT` around the loop as
a defensive fallback in case Ctrl+C is used instead of `quit`, but `quit`
is the intended way to advance.

Channel numbering follows the project's convention: **0-indexed (0-15)**,
matching the raw MIDI byte, not the 1-16 display convention some
hardware/DAWs use.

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
culprit — both often play short supporting chords): compare voicing
density and register spread rather than guessing — piano parts tend to
span a wider register and thicker voicings than the guitar's more compact
stabs. A wrong call here isn't fatal — it will surface at step 7's full
listening pass, just harder to pinpoint amid the full mix than it would
have been here.

**Note on soundfonts:** FluidSynth does not ship with one — the package
only provides the synthesis engine. Reuse the same GeneralUser GS file
already deployed for the arranger's own accompaniment (see
`decisions.md`), so what you hear while vetting a style matches what the
real hardware will eventually play:

```bash
curl -L -o ~/GeneralUser-GS.sf2 \
    https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/main/GeneralUser-GS.sf2
```

## Step 4 — Automated section extraction

Run `scripts/build_all_sections.py` (repo root) against the CSV, the
`sections.txt` from step 2, and a small `instruments.json` config
capturing the channel→instrument mapping confirmed by ear in step 3. It
splits the whole style into one `.mid` file per section (`main_a.mid`,
`fill_aa.mid`, `intro_a.mid`, `ending_a.mid`, ...) and scaffolds the
matching `roles.json` humanization metadata for each — reading the
section boundaries and ticks-per-quarter directly from `sections.txt` /
the CSV header, nothing hand-copied.

```bash
python3 scripts/build_all_sections.py \
    --csv sortie.csv --sections sections.txt \
    --instruments instruments.json --out-dir path/to/NewStyle/patterns
```

`instruments.json` — one entry per instrument track, channel numbers and
roles as confirmed in step 3. Writing this by hand is mostly boilerplate
(JSON structure, channel numbers already known from step 3's detection
command) around the one thing that genuinely requires your judgment — the
role name for each channel. `scripts/scaffold_instruments.py` generates a
starting skeleton to rename rather than write from scratch:

```bash
python3 scripts/scaffold_instruments.py --csv sortie.csv > instruments_draft.json
```

This detects the channels itself and fills in reasonable per-field
defaults (channel 9 → `"mode": "absolute"`, matching the GM drum
convention; everything else → `"mode": "chord_relative"`,
`"reference_chord": "C7"`, `"filter_stabs": false`), under placeholder
keys (`"instrument_ch9"`, `"instrument_ch1"`, ...). Rename each key to the
real role from step 3's listening pass, and adjust `reference_chord` /
`filter_stabs` per instrument as needed (e.g. `Cmaj7` + `filter_stabs:
true` for a comping guitar/piano part) — the defaults are a starting
point, not a claim about what any given channel actually is.

Example, after renaming:

```json
{
  "drums": {
    "channel": 9,
    "mode": "absolute",
    "humanize": {"timing_jitter_ms": [-6, 6], "velocity_jitter": [-10, 8]}
  },
  "bass": {
    "channel": 1,
    "mode": "chord_relative",
    "reference_chord": "C7",
    "default_role": "root",
    "filter_stabs": false,
    "humanize": {"timing_jitter_ms": [-8, 5], "velocity_jitter": [-6, 5]}
  },
  "guitar": {
    "channel": 4,
    "mode": "chord_relative",
    "reference_chord": "Cmaj7",
    "default_role": "root",
    "filter_stabs": true,
    "humanize": {"timing_jitter_ms": [-10, 10], "velocity_jitter": [-8, 8]}
  }
}
```

A few things worth knowing about this config:
- **`reference_chord` is per instrument, not global** — different tracks
  in the same Yamaha style are often referenced against different chord
  qualities (e.g. `Cmaj7` for guitar/piano/strings, `C7` for bass, as seen
  in `BarryDisco`). Always rooted on `C` (the project's convention — the
  voicing engine transposes at runtime to whatever's actually detected);
  only the quality suffix matters. Supported: `maj`, `maj7`, `7`, `min`/`m`,
  `min7`/`m7`.
- **`filter_stabs`** (default `false`) drops isolated single notes and
  keeps only near-simultaneous groups of ≥2 — useful for comping
  guitar/piano parts, not for basslines or sustained pads.
- Add as many or as few instruments as the style actually has (3 for
  `Chicago12bar`, 5 for `BarryDisco`) — nothing in the script assumes a
  fixed instrument count.

## Step 5 — Fix up pattern lengths (C++)

Run each extracted section through our own `style_library::MidiFile`
read/write round-trip. Raw extraction can leave `length_ticks` slightly
off from a clean bar-aligned value — `PatternSequencer`'s looping logic
needs an exact match, so this pass recomputes and corrects it
programmatically rather than by hand.

## Step 6 — Verify the style loads cleanly

```cpp
style_library::StyleLoader::load_from_directory("path/to/NewStyle");
```

Catches structural problems before you ever try to play the style:
malformed `style.json`, a `roles.json` referencing a pattern that doesn't
exist, missing required fields, etc.

## Step 7 — Full listening demo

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
      one, download GeneralUser GS (see step 3) if not already on hand
- [ ] `scripts/build_all_sections.py` (in this repo) and the engine build
      (for steps 4-7)
