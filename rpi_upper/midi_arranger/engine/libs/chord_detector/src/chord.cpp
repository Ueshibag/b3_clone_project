#include "chord_detector/chord.hpp"

#include <array>
#include <stdexcept>
#include <utility>

namespace arranger::chord_detector {

namespace {

// Nom court (utilisé aussi comme clé dans config/chord_templates.json)
// associé à chaque qualité d'accord, et suffixe d'affichage lisible.
struct QualityInfo {
    ChordQuality quality;
    const char* key;      // clé JSON, ex. "m7b5"
    const char* display;  // suffixe affiché après la fondamentale, ex. "m7b5"
};

constexpr std::array<QualityInfo, 24> kQualityTable{{
    {ChordQuality::Maj, "maj", ""},
    {ChordQuality::Maj7, "maj7", "maj7"},
    {ChordQuality::Six, "six", "6"},
    {ChordQuality::Dom7, "dom7", "7"},
    {ChordQuality::Dom9, "dom9", "9"},
    {ChordQuality::Dom13, "dom13", "13"},
    {ChordQuality::Min, "min", "m"},
    {ChordQuality::Min7, "min7", "m7"},
    {ChordQuality::Min6, "min6", "m6"},
    {ChordQuality::MinMaj7, "minmaj7", "m/maj7"},
    {ChordQuality::Diminished, "dim", "dim"},
    {ChordQuality::HalfDiminished, "m7b5", "m7b5"},
    {ChordQuality::Diminished7, "dim7", "dim7"},
    {ChordQuality::Augmented, "aug", "aug"},
    {ChordQuality::Sus4, "sus4", "sus4"},
    {ChordQuality::Dom7Sus4, "7sus4", "7sus4"},
    {ChordQuality::Add9, "add9", "add9"},
    {ChordQuality::Dom7Flat9, "7b9", "7b9"},
    {ChordQuality::Dom7Sharp9, "7#9", "7#9"},
    {ChordQuality::Dom7Sharp11, "7#11", "7#11"},
    {ChordQuality::Dom7Sharp5, "7#5", "7#5"},
    {ChordQuality::Dom7Flat5, "7b5", "7b5"},
    {ChordQuality::Maj7Flat5, "maj7b5", "maj7b5"},
    {ChordQuality::Maj7Sharp5, "maj7#5", "maj7#5"},
}};

constexpr std::array<const char*, 12> kNoteNames{
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

}  // namespace

std::string quality_to_string(ChordQuality q) {
    for (const auto& info : kQualityTable) {
        if (info.quality == q) return info.key;
    }
    throw std::invalid_argument("quality_to_string: qualité inconnue");
}

ChordQuality quality_from_string(const std::string& s) {
    for (const auto& info : kQualityTable) {
        if (s == info.key) return info.quality;
    }
    throw std::invalid_argument("quality_from_string: qualité JSON inconnue: " + s);
}

std::string Chord::to_string() const {
    std::string result = kNoteNames.at(root);

    for (const auto& info : kQualityTable) {
        if (info.quality == quality) {
            result += info.display;
            break;
        }
    }

    if (is_slash()) {
        result += "/";
        result += kNoteNames.at(bass);
    }

    return result;
}

}  // namespace arranger::chord_detector
