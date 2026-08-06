#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace arranger::style_library {

// Représente un seul événement Note On ou Note Off dans une piste MIDI.
// Volontairement minimal : les patterns de style n'ont besoin que de notes
// horodatées, pas de la richesse complète du format SMF (pas de meta-events,
// pas de pitch bend, etc.) -- voir docs/specs/spec_bibliotheque_styles.md.
struct MidiNoteEvent {
    std::uint32_t tick_on;       // position de la Note On, en ticks depuis le début de la piste
    std::uint32_t tick_off;      // position de la Note Off correspondante
    std::uint8_t channel;        // canal MIDI (0-15)
    std::uint8_t note;           // numéro de note MIDI (0-127)
    std::uint8_t velocity;       // vélocité au Note On (0-127)

    [[nodiscard]] std::uint32_t duration_ticks() const { return tick_off - tick_on; }
};

struct MidiTrack {
    std::vector<MidiNoteEvent> notes;  // triées par tick_on croissant

    // Position de l'événement "End of Track", c'est-à-dire la longueur totale
    // de la piste en ticks. Peut dépasser le tick_off de la dernière note
    // (silence de fin intentionnel, ex. pour respecter une durée de mesure
    // exacte) -- ne pas confondre avec le tick_off de la dernière note, qui
    // sous-estimerait la longueur réelle du pattern dans ce cas.
    // 0 signifie "non renseigné" : à l'écriture, on retombe alors sur le
    // tick de la dernière note (comportement précédent, rétrocompatible).
    std::uint32_t length_ticks = 0;
};

// Représentation en mémoire d'un fichier .mid, réduite aux notes.
// Le nombre de ticks par noire (`ticks_per_quarter_note`) sert de référence
// temporelle commune : le séquenceur convertit ces ticks en millisecondes
// réelles selon le tempo courant au moment de la lecture.
class MidiFile {
public:
    static MidiFile read(const std::string& path);
    void write(const std::string& path) const;

    std::uint16_t ticks_per_quarter_note = 480;
    std::vector<MidiTrack> tracks;
};

}  // namespace arranger::style_library
