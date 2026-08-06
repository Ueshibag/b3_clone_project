#pragma once
#include "midi_io/midi_port.hpp"
#include "style_library/style.hpp"

namespace arranger::audio_bridge {

// Envoie un Program Change pour chaque instrument du style qui en définit
// un (Style::instruments[...].program) -- typiquement appelé une fois au
// chargement d'un style ou à son changement.
//
// Note de portée : `soundfont_preset` (voir InstrumentConfig) n'est PAS
// piloté par cette fonction. Dans l'architecture retenue, le moteur envoie
// du MIDI générique à un FluidSynth externe via pw-link (voir
// docs/architecture/) -- le choix du preset dans la banque de sons chargée
// est configuré au lancement de FluidSynth (fichier de config ou script),
// pas piloté dynamiquement par ce module. `soundfont_preset` reste donc une
// métadonnée informative pour cette configuration externe, pas un paramètre
// consommé ici. Une future évolution pourrait embarquer libfluidsynth
// directement si un contrôle plus fin s'avérait nécessaire.
void configure_instruments(const style_library::Style& style, midi_io::MidiPort& port);

}  // namespace arranger::audio_bridge
