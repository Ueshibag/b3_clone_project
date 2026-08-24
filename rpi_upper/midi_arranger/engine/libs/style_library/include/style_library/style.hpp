#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "style_library/midi_file.hpp"

namespace arranger::style_library {

// Rôle harmonique d'une note dans un pattern chord-relative (voir
// docs/specs/spec_bibliotheque_styles.md §4). Interprété par le futur
// voicing_engine pour transposer/réharmoniser selon l'accord détecté.
enum class HarmonicRole {
    Root,
    Third,
    Fifth,
    Seventh,
    Ninth,
    Eleventh,
    Thirteenth,
    ChromaticApproach,
    ChordToneNearest
};

[[nodiscard]] std::string role_to_string(HarmonicRole role);
[[nodiscard]] HarmonicRole role_from_string(const std::string& s);

// Comment une piste d'un pattern doit être réinterprétée selon l'accord
// détecté au moment de la lecture.
enum class TrackMode {
    Absolute,               // batterie : indépendant de l'accord
    ChordRelative,          // basse : rôle par note (note_roles)
    ChordRelativeVoicing,   // piano/guitare : voicing calculé par voicing_engine
    ChordRelativePad        // cordes : nappe chord-relative
};

[[nodiscard]] std::string track_mode_to_string(TrackMode mode);
[[nodiscard]] TrackMode track_mode_from_string(const std::string& s);

// Paramètres d'humanisation d'une piste. Les deux couples min/max communs
// (timing, vélocité) sont des champs dédiés ; tout paramètre spécifique à un
// instrument (ghost_note_probability, hihat_open_probability, strum_spread_ms...)
// est conservé tel quel dans `extra`, sous forme de vecteur de doubles
// (1 valeur = probabilité/scalaire, 2 valeurs = plage [min,max]) -- ceci
// évite de coder en dur un schéma différent par instrument.
struct HumanizeParams {
    double timing_jitter_ms_min = 0.0;
    double timing_jitter_ms_max = 0.0;
    double velocity_jitter_min = 0.0;
    double velocity_jitter_max = 0.0;
    std::map<std::string, std::vector<double>> extra;
};

// Métadonnées de réinterprétation d'une piste (issues du fichier
// <pattern>.roles.json), associées aux notes brutes du .mid correspondant.
struct TrackRoles {
    TrackMode mode = TrackMode::Absolute;
    std::string voicing_style;                        // pour ChordRelativeVoicing (ex. "rootless_A")
    HarmonicRole default_role = HarmonicRole::Root;    // repli pour ChordRelative si note absente de note_roles
    std::map<std::uint8_t, HarmonicRole> note_roles;   // note MIDI -> rôle (mode ChordRelative)
    HumanizeParams humanize;
};

struct PatternTrack {
    std::string instrument_name;  // clé dans Style::instruments (ex. "bass", "drums"...)
    MidiTrack midi;               // notes brutes telles que jouées sur l'accord de référence
    TrackRoles roles;
};

struct Pattern {
    std::string id;
    std::string reference_chord;  // ex. "Cmaj7" -- documentation/validation, pas utilisé au runtime
    std::uint16_t ticks_per_quarter_note = 480;
    std::uint32_t length_ticks = 0;  // longueur de boucle (max des length_ticks du .mid source)
    std::vector<PatternTrack> tracks;
};

struct TempoRange {
    int min = 100;
    int max = 200;
    int default_bpm = 120;
};

struct InstrumentConfig {
    std::uint8_t channel = 0;
    std::optional<std::uint8_t> program;
    std::optional<std::string> soundfont_preset;
};

// Un style complet : métadonnées, configuration des instruments, et
// l'ensemble des patterns référencés par ses sections (intro/main/fill/
// break/ending), déjà chargés en mémoire.
struct Style {
    std::string id;
    std::string name;
    std::string family;  // ex. "Blues & Soul" -- regroupement affiché dans le dashboard
    std::string genre;
    std::string time_signature;
    TempoRange tempo_range;
    double swing_ratio = 0.5;

    // section -> liste d'ids de patterns (plusieurs variantes possibles, ex.
    // "main" -> ["main_a", "main_b"]).
    std::map<std::string, std::vector<std::string>> sections;

    std::map<std::string, InstrumentConfig> instruments;  // nom instrument -> config
    std::map<std::string, Pattern> patterns;               // id pattern -> Pattern chargé

    // Fin courte, propre à une variante "main" précise (voir BackupBand's
    // VARFLAG_DEFAULT_END, docs/midi_arranger/decisions.md) -- pattern_id
    // de main -> pattern_id d'ending dédié, utilisé en priorité sur le pool
    // "ending" partagé quand un stop survient juste après cette variante
    // précise. Absent (map vide) = comportement inchangé (toujours le pool
    // ending partagé).
    std::map<std::string, std::string> tag_endings;

    [[nodiscard]] const Pattern& pattern(const std::string& pattern_id) const {
        return patterns.at(pattern_id);
    }
};

}  // namespace arranger::style_library
