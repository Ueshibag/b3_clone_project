#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace arranger::chord_detector {

enum class ChordQuality {
    Maj, Maj7, Six, Dom7, Dom9, Dom13,
    Min, Min7, Min6, MinMaj7,
    Diminished, HalfDiminished, Diminished7, Augmented,
    Sus4, Dom7Sus4, Add9,
    Dom7Flat9, Dom7Sharp9, Dom7Sharp11, Dom7Sharp5, Dom7Flat5,
    Maj7Flat5, Maj7Sharp5
};

// Nom court utilisé à la fois pour l'affichage (Chord::to_string) et pour le
// parsing du fichier de config config/chord_templates.json ("quality": "...").
[[nodiscard]] std::string quality_to_string(ChordQuality q);
[[nodiscard]] ChordQuality quality_from_string(const std::string& s);

// Représente un accord détecté. `bass == root` dans le cas standard,
// sinon accord "slash" (ex. Dm7/G -> root=D, quality=Min7, bass=G).
struct Chord {
    std::uint8_t root;     // classe de hauteur 0-11 (0 = C)
    ChordQuality quality;
    std::uint8_t bass;     // classe de hauteur 0-11 de la note la plus grave jouée
    double confidence;     // score normalisé du meilleur candidat

    [[nodiscard]] bool is_slash() const { return bass != root; }
    [[nodiscard]] std::string to_string() const;

    // Égalité portant sur l'IDENTITÉ MUSICALE de l'accord (fondamentale,
    // qualité, note de basse) -- délibérément PAS sur `confidence`, qui est
    // un score de détection, pas une propriété de l'accord lui-même : deux
    // détections aboutissant au même accord avec une confidence légèrement
    // différente doivent être considérées identiques (voir
    // CombinedChordState::operator== dans dual_keyboard.hpp, qui en a
    // besoin pour son propre `= default`).
    [[nodiscard]] bool operator==(const Chord& other) const {
        return root == other.root && quality == other.quality && bass == other.bass;
    }
};

}  // namespace arranger::chord_detector
