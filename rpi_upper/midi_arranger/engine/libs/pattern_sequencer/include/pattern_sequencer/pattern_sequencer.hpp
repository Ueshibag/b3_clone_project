#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "chord_detector/chord.hpp"
#include "style_library/style.hpp"
#include "voicing_engine/voicing_engine.hpp"

namespace arranger::pattern_sequencer {

// Un événement Note (on+off déjà résolus en une seule note de durée connue),
// horodaté en millisecondes réelles depuis le début du rendu -- prêt à être
// humanisé (humanize_engine, étape suivante) puis envoyé au synthé.
struct ScheduledNoteEvent {
    std::string instrument_name;
    std::uint8_t channel;
    std::uint8_t note;
    std::uint8_t velocity;
    double start_ms;
    double duration_ms;
};

// Rend un pattern de style en un flux MIDI horodaté, selon l'accord détecté
// et le tempo courants. Ne fait volontairement AUCUNE humanisation (c'est le
// rôle dédié de humanize_engine, appliqué en aval sur le flux produit ici) :
// PatternSequencer ne fait que réaliser les bonnes hauteurs et les bons
// horodatages, de façon déterministe et testable.
//
// Portée actuelle : render() suppose un accord stable sur toute la durée du
// pattern rendu. Un changement d'accord en cours de pattern (harmonie qui
// change au milieu d'une mesure) nécessitera un futur découpage en
// sous-segments, orchestré par transport_fsm -- non traité ici.
//
// Ne gère pas non plus HarmonicRole::ChromaticApproach (voir
// voicing_engine::transpose_chord_relative_note) : un pattern qui l'utilise
// fera échouer render() avec un message explicite, en attendant que
// transport_fsm puisse fournir l'accord suivant.
class PatternSequencer {
public:
    explicit PatternSequencer(const style_library::Style& style);

    void set_instrument_enabled(const std::string& instrument_name, bool enabled);
    [[nodiscard]] bool is_instrument_enabled(const std::string& instrument_name) const;

    // Volume relatif par instrument (1.0 = niveau d'origine du pattern, valeur
    // par défaut). Multiplie la vélocité de chaque note générée pour cet
    // instrument, avant humanisation -- le résultat reste toujours audible
    // (vélocité plancher à 1) : pour couper complètement un instrument,
    // utiliser set_instrument_enabled(name, false), pas volume=0.
    // Lève std::invalid_argument si volume < 0.
    void set_instrument_volume(const std::string& instrument_name, double volume);
    [[nodiscard]] double instrument_volume(const std::string& instrument_name) const;

    // Volume général (1.0 = pas d'atténuation, valeur par défaut) : multiplie
    // la vélocité de TOUTES les notes générées, en plus du volume propre à
    // chaque instrument (les deux facteurs se combinent : ex. instrument à
    // 0.5 et master à 0.5 -> vélocité effective x0.25). Mêmes règles que
    // set_instrument_volume (vélocité plancher à 1, lève std::invalid_argument
    // si volume < 0).
    void set_master_volume(double volume);
    [[nodiscard]] double master_volume() const { return master_volume_; }

    // Rend une boucle complète du pattern `pattern_id`, au tempo et à
    // l'accord donnés.
    //
    // `chord_held` détermine si les pistes ChordRelativeVoicing/ChordRelativePad
    // (piano, guitare, cordes) sonnent ou sont suspendues -- voir la décision
    // de conception dans docs/specs/spec_detecteur_accords.md §8 : batterie
    // et basse continuent toujours sur `chord`, seules ces pistes-là se
    // taisent quand chord_held == false.
    //
    // La conduite des voix (voicing_engine) de chaque piste
    // ChordRelativeVoicing/Pad est mémorisée en interne d'un appel à l'autre,
    // pour un enchaînement harmonique fluide -- voir reset_voice_leading()
    // pour repartir sur une position neutre.
    [[nodiscard]] std::vector<ScheduledNoteEvent> render(const std::string& pattern_id,
                                                          double tempo_bpm,
                                                          const chord_detector::Chord& chord,
                                                          bool chord_held);

    // Oublie la conduite des voix mémorisée (ex. au moment d'un "start").
    void reset_voice_leading();

private:
    const style_library::Style& style_;
    voicing_engine::VoicingEngine voicing_engine_;
    std::map<std::string, bool> instrument_enabled_;
    std::map<std::string, double> instrument_volume_;
    double master_volume_ = 1.0;
    std::map<std::string, std::vector<std::uint8_t>> previous_voicing_;  // par instrument
};

}  // namespace arranger::pattern_sequencer
