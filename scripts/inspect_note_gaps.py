#!/usr/bin/env python3
"""
inspect_note_gaps.py

Lists gaps (in ticks) between consecutive note-on events on each channel
of a .mid file -- helps spot an abnormal jump at a pattern-transition
boundary (e.g. "half a beat lost") before diving into source code.

Usage:
    python3 scripts/inspect_note_gaps.py --midi /tmp/demo.mid [--channel 9]
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict

import mido


def group_onsets(ticks: list[int], tolerance: int = 20) -> list[int]:
    """Regroupe les notes quasi simultanees (meme tolerance que filter_stabs
    dans build_all_sections.py) en un seul instant d'attaque -- une batterie
    a tres normalement plusieurs coups simultanes (grosse caisse+charley),
    ce qui pollue completement le calcul d'ecarts si on ne les fusionne pas
    d'abord (le mode tomberait sur 0, rendant toute detection absurde)."""
    if not ticks:
        return []
    ticks = sorted(ticks)
    onsets = [ticks[0]]
    for t in ticks[1:]:
        if t - onsets[-1] > tolerance:
            onsets.append(t)
    return onsets


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--midi", required=True)
    parser.add_argument("--channel", type=int, default=None, help="Limiter a un seul canal (sinon tous)")
    args = parser.parse_args()

    mid = mido.MidiFile(args.midi)
    ticks_per_quarter = mid.ticks_per_beat

    events_by_channel: dict[int, list[int]] = defaultdict(list)
    for track in mid.tracks:
        t = 0
        for msg in track:
            t += msg.time
            if msg.type == "note_on" and msg.velocity > 0:
                if args.channel is None or msg.channel == args.channel:
                    events_by_channel[msg.channel].append(t)

    print(f"Fichier: {args.midi}  (ticks/noire = {ticks_per_quarter})\n")

    for ch in sorted(events_by_channel):
        onsets = group_onsets(events_by_channel[ch])
        gaps = [(onsets[i], onsets[i + 1] - onsets[i]) for i in range(len(onsets) - 1)]
        if not gaps:
            continue

        rounded = [round(g / 10) * 10 for _, g in gaps]
        mode_value = Counter(rounded).most_common(1)[0][0]
        if mode_value == 0:
            print(f"Canal {ch}: mode toujours a 0 apres regroupement -- donnees trop denses/irregulieres "
                  f"pour cette methode, resultats a ignorer.\n")
            continue

        print(f"Canal {ch}: {len(onsets)} instant(s) d'attaque, ecart le plus frequent {mode_value} ticks "
              f"({mode_value / ticks_per_quarter:.2f} temps)")
        anomalies = [(t, g) for t, g in gaps if abs(g - mode_value) > mode_value * 0.2 and abs(g - mode_value) > 20]
        for t, g in anomalies[:10]:
            print(f"    tick {t:6d} -> ecart suivant {g:5d} ticks ({g / ticks_per_quarter:.2f} temps) -- anormal")
        if len(anomalies) > 10:
            print(f"    ... et {len(anomalies) - 10} autre(s) anomalie(s)")
        print()


if __name__ == "__main__":
    main()
