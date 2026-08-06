#include "style_library/style.hpp"

#include <array>
#include <stdexcept>

namespace arranger::style_library {

namespace {

struct RoleInfo {
    HarmonicRole role;
    const char* key;
};

constexpr std::array<RoleInfo, 9> kRoleTable{{
    {HarmonicRole::Root, "root"},
    {HarmonicRole::Third, "third"},
    {HarmonicRole::Fifth, "fifth"},
    {HarmonicRole::Seventh, "seventh"},
    {HarmonicRole::Ninth, "ninth"},
    {HarmonicRole::Eleventh, "eleventh"},
    {HarmonicRole::Thirteenth, "thirteenth"},
    {HarmonicRole::ChromaticApproach, "chromatic_approach"},
    {HarmonicRole::ChordToneNearest, "chord_tone_nearest"},
}};

struct TrackModeInfo {
    TrackMode mode;
    const char* key;
};

constexpr std::array<TrackModeInfo, 4> kTrackModeTable{{
    {TrackMode::Absolute, "absolute"},
    {TrackMode::ChordRelative, "chord_relative"},
    {TrackMode::ChordRelativeVoicing, "chord_relative_voicing"},
    {TrackMode::ChordRelativePad, "chord_relative_pad"},
}};

}  // namespace

std::string role_to_string(HarmonicRole role) {
    for (const auto& info : kRoleTable) {
        if (info.role == role) return info.key;
    }
    throw std::invalid_argument("role_to_string: rôle inconnu");
}

HarmonicRole role_from_string(const std::string& s) {
    for (const auto& info : kRoleTable) {
        if (s == info.key) return info.role;
    }
    throw std::invalid_argument("role_from_string: rôle JSON inconnu: " + s);
}

std::string track_mode_to_string(TrackMode mode) {
    for (const auto& info : kTrackModeTable) {
        if (info.mode == mode) return info.key;
    }
    throw std::invalid_argument("track_mode_to_string: mode inconnu");
}

TrackMode track_mode_from_string(const std::string& s) {
    for (const auto& info : kTrackModeTable) {
        if (s == info.key) return info.mode;
    }
    throw std::invalid_argument("track_mode_from_string: mode JSON inconnu: " + s);
}

}  // namespace arranger::style_library
