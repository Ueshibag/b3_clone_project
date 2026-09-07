# cadenza_core (vendored)

Portions of [Cadenza](https://github.com/Piskocis/Cadenza) by Piskocis,
vendored here under **GPLv3** (see `LICENSE`) — the project-wide decision
to accept GPLv3 for `arranger_engine` is documented in
`docs/midi_arranger/decisions.md`.

Only the JUCE-independent `cadenza_core` static library's sources are
vendored (mirrors upstream `CMakeLists.txt`'s `add_library(cadenza_core
...)` file list) — none of the JUCE GUI application code (`StyleEngine`
and `AudioEngine` in particular are JUCE-only upstream and are NOT
vendored; our own `style_orchestrator` library reimplements their
orchestration logic against these portable building blocks instead —
see decisions.md).

Files copied verbatim from upstream (Cadenza v1.0.0, 2026-06-11) with
their original relative paths under `Source/` preserved unchanged — do
not hand-edit copied files here, to keep re-vendoring future upstream
fixes tractable. Patch via a clearly-marked diff file instead if a local
change is ever truly needed.

Used by: `../style_orchestrator` (our own new orchestration layer, not
vendored).
