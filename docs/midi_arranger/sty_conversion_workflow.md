# Converting a Yamaha .STY file into a midi_arranger style

Reference workflow for enriching the style library. Deeper rationale for
decisions mentioned here in passing (why `Program_c` isn't used upfront,
why `dashboard_group` exists, etc.) lives in `decisions.md` — this
document stays action-oriented on purpose.

`.STY` is Yamaha's arranger-keyboard style format: a Standard MIDI File
plus custom chunks (`CASM`, `CDF1`) Yamaha's own firmware uses. We never
need those chunks directly — everything comes from the plain MIDI content
and the text markers Yamaha embeds in each track.

1. [Convert to CSV](#step-1--convert-the-sty-to-a-readable-csv)
2. [Locate the sections](#step-2--locate-the-sections)
3. [Verify by ear, per channel](#step-3--verify-by-ear-one-isolated-channel-at-a-time)
4. [Automated section extraction](#step-4--automated-section-extraction)
5. [Verify pattern lengths](#step-5--verify-pattern-lengths-are-bar-aligned)
6. [Write style.json](#step-6--write-stylejson)
7. [Verify the style loads](#step-7--verify-the-style-loads-cleanly)
8. [Full listening demo](#step-8--full-listening-demo)

## Prerequisites

- [ ] `midicsv` installed
- [ ] `mido` installed (`pip install mido --break-system-packages`)
- [ ] The purchased `.sty` file
- [ ] A GM soundfont — FluidSynth ships none, see step 3
- [ ] `scripts/build_all_sections.py` and the engine build (steps 4-8)

## Step 1 — Convert the .STY to a readable CSV

```bash
midicsv fichier.sty sortie.csv
```

One CSV line per MIDI event (track, tick, type, params). Nothing else
touches the original `.sty` after this. The same package also provides
`csvmidi` (the reverse tool, used in step 3).

**Gotcha:** a RIFF-wrapped `.sty` makes `midicsv` fail or produce a tiny
file — check magic bytes (`xxd fichier.sty | head`) if that happens.

## Step 2 — Locate the sections

```bash
grep "Marker_t" sortie.csv > sections.txt
```

Yamaha embeds section names as text markers (`Main A`, `Fill In AA`,
`Intro A`, `Ending A`...) — our pattern-id convention (`main_a`,
`fill_aa`, ...) mirrors this, so the mapping is mechanical. Each
section's length is the tick delta to the next marker. `sections.txt`
feeds step 4.

## Step 3 — Verify by ear, one isolated channel at a time

The only step that identifies each channel's role — by listening, not by
guessing from `Program_c` (see `decisions.md` for why).

```bash
csvmidi sortie.csv full.mid   # .sty is already a valid SMF, but this gives
                               # a clean copy for isolation/listening
scripts/audition_channels.sh sortie.csv full.mid ~/GeneralUser-GS.sf2
```

`audition_channels.sh` detects the channels actually in use and loops
through them, isolating each one (`scripts/isolate_channel.py`, which
re-times correctly around removed messages) and playing it via
FluidSynth. At each prompt, type `quit` + Enter to move to the next
channel (not Ctrl+C — the script traps it as a fallback only).

**No soundfont bundled with FluidSynth** — grab one before starting:
```bash
curl -L -o ~/GeneralUser-GS.sf2 \
    https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/main/GeneralUser-GS.sf2
```

**Channel ranges (0-indexed, project convention):**

| Channels | Meaning |
|---|---|
| 0-7 | Never style data — reserved for live performance on a real Yamaha keyboard. If any show up, they're melody-track leftovers; ignore them. |
| 8-15 | The style's 8 parts. Typical (not guaranteed) layout below. |

| Channel | Yamaha part | Typical role |
|---|---|---|
| 8 / 9 | Rhythm1 / Rhythm2 | Drums/percussion |
| 10 | Bass | Bass |
| 11 | Chord1 | Guitar (often) |
| 12 | Chord2 | Piano (often) |
| 13 | Pad | Strings |
| 14 / 15 | Phrase1 / Phrase2 | Brass/melodic riffs |

Treat a match as confidence-building and a mismatch as a reason to
re-listen, not an error — individual styles deviate from this (one
real-world example uses 4 percussion channels and a different bass
channel entirely).

**What to listen for:** the channel's *functional role* (`drums`, `bass`,
`guitar`, `piano`, `strings`), not the GM timbre Yamaha happened to pick —
our own `style.json` can assign a different sound later. "I hear a piano"
isn't actionable; "it plays short chord stabs" is.

| Sounds like | Role |
|---|---|
| Single notes, low register, follows the harmony | `bass` |
| Percussive, unpitched | `drums` |
| Short syncopated chord stabs | `guitar` (comping) |
| Long sustained chords | `strings` / pad |
| Chords/arpeggios, wider voicing than guitar stabs | `piano` |

Piano vs. guitar comping is the usual ambiguous case — compare voicing
density/register width rather than guessing. A wrong call surfaces at
step 8, just harder to isolate there than here.

## Step 4 — Automated section extraction

```bash
python3 scripts/scaffold_instruments.py --csv sortie.csv > instruments_draft.json
# rename each "instrument_chN" key to the role from step 3, adjust
# reference_chord/filter_stabs/mode, save as instruments.json

python3 scripts/build_all_sections.py \
    --csv sortie.csv --sections sections.txt \
    --instruments instruments.json --out-dir path/to/NewStyle/patterns
```

`scaffold_instruments.py` pre-fills channels + sensible defaults (8/9 →
`"mode": "absolute"`, everything else → `chord_relative`/`C7`) so you
only rename keys and adjust what step 3 actually found. `build_all_sections.py`
reads `sections.txt` + the CSV header itself — nothing hand-copied — and
writes one `.mid` + `roles.json` per section.

```json
{
  "drums": {"channel": 9, "mode": "absolute",
             "humanize": {"timing_jitter_ms": [-6, 6], "velocity_jitter": [-10, 8]}},
  "bass": {"channel": 1, "mode": "chord_relative", "reference_chord": "C7",
           "default_role": "root", "filter_stabs": false,
           "humanize": {"timing_jitter_ms": [-8, 5], "velocity_jitter": [-6, 5]}},
  "guitar": {"channel": 4, "mode": "chord_relative", "reference_chord": "Cmaj7",
             "default_role": "root", "filter_stabs": true,
             "humanize": {"timing_jitter_ms": [-10, 10], "velocity_jitter": [-8, 8]}}
}
```

- `reference_chord` is **per instrument** (always rooted on `C`; only the
  quality suffix matters — `maj`/`maj7`/`7`/`min`/`min7`) — different
  tracks in the same style often reference different qualities (`Cmaj7`
  for guitar/piano/strings, `C7` for bass, as in `BarryDisco`). Don't
  guess by ear — `scripts/pitch_class_histogram.py` computes a pitch-class
  histogram directly from `full.mid` (`--channel N`, no need to
  pre-isolate) and suggests the best-matching quality:
  ```bash
  python3 scripts/pitch_class_histogram.py --midi full.mid --channel 10
  ```
- `filter_stabs` (default `false`) keeps only near-simultaneous note
  groups (≥2) — for comping parts, not basslines/pads.
- Any number of instruments — nothing assumes a fixed count.

## Step 5 — Verify pattern lengths are bar-aligned

`PatternSequencer`'s looping logic needs each pattern's total length to
be an *exact* multiple of one bar — not approximately. For a well-formed
Yamaha style (section markers falling exactly on bar lines), the lengths
`build_all_sections.py` computes from `sections.txt` are usually already
correct, but verify rather than assume:

```bash
python3 scripts/check_pattern_alignment.py \
    --patterns-dir path/to/NewStyle/patterns --time-signature 4/4
```

Reports each pattern's length and flags any that aren't a clean multiple
of a bar, with the exact remainder. If everything's aligned (the common
case), this step is a no-op — nothing to fix. If something's flagged,
that's a real discrepancy to track down (e.g. a marker slightly
off-position in the original `.sty`) before moving on.

## Step 6 — Write style.json

The top-level manifest — nothing so far creates it. Different file from
`instruments.json` (that one's temporary tooling config for step 4; this
one is permanent, read by `StyleLoader` and the dashboard catalog).

```json
{
  "id": "NewStyle",
  "name": "New Style",
  "family": "Blues & Soul",
  "genre": "...",
  "time_signature": "4/4",
  "tempo_range": { "min": 100, "max": 140, "default": 120 },
  "swing_ratio": 0.5,
  "sections": {
    "intro": ["intro_a", "intro_b"],
    "main": ["main_a", "main_b", "main_c", "main_d"],
    "fill": ["fill_aa", "fill_bb"],
    "ending": ["ending_a"]
  },
  "instruments": {
    "drums":  { "channel": 9,  "program": null, "dashboard_group": "drums" },
    "bass":   { "channel": 1,  "program": 17,   "dashboard_group": "bass" },
    "guitar": { "channel": 12, "program": 27,   "dashboard_group": "others" }
  }
}
```

- `sections` — list the pattern ids step 4 actually produced, grouped by
  category; cross-check against `sections.txt`.
- `instruments` here is playback config (`channel`/`program` = what
  FluidSynth renders), separate from `instruments.json`'s extraction config.
- `dashboard_group` (`"drums"` / `"bass"` / `"others"`) is **required** —
  the dashboard shows only 3 control buttons regardless of how many
  instruments a style has (see `decisions.md`). Missing it lumps that
  instrument into `"others"` with a warning from
  `scripts/generate_styles_catalog.py` — usually obvious (e.g. drums
  showing up under `others`) rather than silent.

## Step 7 — Verify the style loads cleanly

`StyleLoader::load_from_directory` is a C++ call, not a shell command —
use `scripts/validate_style.cpp`, a small standalone tool (compiles
directly against `style_library`, no need to touch the main CMake build).
Output goes to `/tmp`, not the repo root — a compiled binary is a build
artifact, not source, and this avoids any risk of accidentally
committing it:

```bash
g++ -std=c++20 \
    -I rpi_upper/midi_arranger/engine/libs/style_library/include \
    scripts/validate_style.cpp \
    rpi_upper/midi_arranger/engine/libs/style_library/src/*.cpp \
    -o /tmp/validate_style

/tmp/validate_style rpi_upper/midi_arranger/styles/NewStyle
```

Catches malformed `style.json`, a `roles.json` referencing a nonexistent
pattern, missing fields — before you ever try to play it. On success,
prints the style's name/id and each instrument with its channel:

```
OK: Barry Disco (BarryDisco)
  5 instrument(s)
    - drums (canal 9)
    - bass (canal 0)
    ...
```

## Step 8 — Full listening demo

`style_player_cli` writes a `.mid` file — it doesn't stream to stdout — and
needs an explicit chord progression (tracks in `chord_relative` mode have
nothing to transpose against otherwise):

```bash
style_player_cli --style path/to/NewStyle \
    --chords "C7:4,F7:4,G7:4,C7:4" --tempo 130 --out /tmp/demo.mid
```

(`--chords` format: `"<chord>:<bars>,..."`, cycling through as many times
as needed to cover the style's sections — check `--help` for the exact
current syntax, this tool's interface has diverged from its own `--help`
text before.)

**`style_player_cli` doesn't write Program Change messages into the
`.mid` it produces** — every channel plays on FluidSynth's default
(Acoustic Grand Piano), which is why a bassline can go completely
inaudible (too weak in the low register) while guitar/piano/strings
still sound plausible in mid register and mask the problem. Work around
it with `scripts/generate_fluidsynth_programs.py`, which reads the right
channel/program pairs directly from `style.json`:

```bash
python3 scripts/generate_fluidsynth_programs.py \
    --style path/to/NewStyle --out /tmp/fluidsynth_programs.txt

fluidsynth -a alsa -m alsa_seq -f /tmp/fluidsynth_programs.txt \
    ~/GeneralUser-GS.sf2 /tmp/demo.mid
```

If something still sounds off, `scripts/inspect_demo_channels.py --midi
/tmp/demo.mid` shows note counts and received Program Change per channel
— useful for telling a generation problem (channel missing notes
entirely) apart from a playback one (notes present, wrong/absent sound).

This step is what catches problems that only show up in musical
context — a channel that sounded fine isolated but clashes harmonically,
a section boundary glitch, a transposition error.

## What to keep after conversion

- **Keep `instruments.json`** next to the finished style
  (`.../NewStyle/instruments.json`) — the only record of step 3's
  conclusions. Cheap to keep, expensive to redo from scratch.
- **Think before committing** `sortie.csv`/`sections.txt`/`full.mid`/the
  original `.sty` — unlike `instruments.json`, these directly reformulate
  purchased Yamaha content. Not a call this workflow makes for you.
