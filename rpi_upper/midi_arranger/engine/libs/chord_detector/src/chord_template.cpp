#include "chord_detector/chord_template.hpp"

#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

#include "chord_detector/chord.hpp"

namespace arranger::chord_detector {

ChordTemplateLibrary ChordTemplateLibrary::load_from_file(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Impossible d'ouvrir le fichier de templates: " + path);
    }
    nlohmann::json j;
    file >> j;

    ChordTemplateLibrary lib;
    for (const auto& t : j.at("templates")) {
        ChordTemplate tpl;
        tpl.quality = quality_from_string(t.at("quality").get<std::string>());
        for (const auto& v : t.at("intervals")) tpl.intervals.push_back(v.get<std::uint8_t>());
        for (const auto& v : t.at("weights")) tpl.weights.push_back(v.get<double>());
        if (tpl.intervals.size() != tpl.weights.size()) {
            throw std::runtime_error(
                "chord_templates.json: intervals/weights de tailles différentes pour " +
                quality_to_string(tpl.quality));
        }
        lib.templates_.push_back(std::move(tpl));
    }

    if (j.contains("scoring")) {
        const auto& s = j.at("scoring");
        lib.scoring_.missing_root_penalty =
            s.value("missing_root_penalty", lib.scoring_.missing_root_penalty);
        lib.scoring_.missing_guide_tone_penalty =
            s.value("missing_guide_tone_penalty", lib.scoring_.missing_guide_tone_penalty);
        lib.scoring_.missing_fifth_penalty =
            s.value("missing_fifth_penalty", lib.scoring_.missing_fifth_penalty);
        lib.scoring_.foreign_note_penalty =
            s.value("foreign_note_penalty", lib.scoring_.foreign_note_penalty);
        lib.scoring_.continuity_bonus = s.value("continuity_bonus", lib.scoring_.continuity_bonus);
    }

    return lib;
}

ChordTemplateLibrary ChordTemplateLibrary::built_in_default() {
    ChordTemplateLibrary lib;
    lib.templates_ = {
        {ChordQuality::Maj, {0, 4, 7}, {3, 3, 1}},
        {ChordQuality::Maj7, {0, 4, 7, 11}, {3, 3, 1, 3}},
        {ChordQuality::Six, {0, 4, 7, 9}, {3, 3, 1, 2}},
        {ChordQuality::Dom7, {0, 4, 7, 10}, {3, 3, 1, 3}},
        {ChordQuality::Dom9, {0, 4, 7, 10, 14}, {3, 3, 1, 3, 1.5}},
        {ChordQuality::Dom13, {0, 4, 7, 10, 14, 21}, {3, 3, 1, 3, 1, 1}},
        {ChordQuality::Min, {0, 3, 7}, {3, 3, 1}},
        {ChordQuality::Min7, {0, 3, 7, 10}, {3, 3, 1, 3}},
        {ChordQuality::Min6, {0, 3, 7, 9}, {3, 3, 1, 2}},
        {ChordQuality::MinMaj7, {0, 3, 7, 11}, {3, 3, 1, 3}},
        // Triade diminuée : fondamentale + tierce mineure + quinte diminuée,
        // sans 7e (distincte de HalfDiminished/Diminished7 ci-dessous, qui
        // en incluent une). Poids de quinte à 2 (comme Augmented) et non 1
        // (comme les triades majeure/mineure) : la quinte diminuée est
        // structurante pour l'identité de l'accord, pas une note optionnelle
        // qu'on omet couramment en voicing jazz -- contrairement à la
        // quinte juste d'un accord majeur/mineur ordinaire.
        {ChordQuality::Diminished, {0, 3, 6}, {3, 3, 2}},
        {ChordQuality::HalfDiminished, {0, 3, 6, 10}, {3, 3, 2, 3}},
        {ChordQuality::Diminished7, {0, 3, 6, 9}, {3, 3, 2, 2}},
        {ChordQuality::Augmented, {0, 4, 8}, {3, 3, 2}},
        {ChordQuality::Sus4, {0, 5, 7}, {3, 3, 1}},
        {ChordQuality::Dom7Sus4, {0, 5, 7, 10}, {3, 3, 1, 2.5}},
        {ChordQuality::Add9, {0, 4, 7, 14}, {3, 3, 1, 1.5}},
        {ChordQuality::Dom7Flat9, {0, 4, 7, 10, 13}, {3, 3, 1, 3, 1.5}},
        {ChordQuality::Dom7Sharp9, {0, 4, 7, 10, 15}, {3, 3, 1, 3, 1.5}},
        {ChordQuality::Dom7Sharp11, {0, 4, 7, 10, 18}, {3, 3, 1, 3, 1.2}},
        {ChordQuality::Dom7Sharp5, {0, 4, 8, 10}, {3, 3, 1.5, 3}},
        {ChordQuality::Dom7Flat5, {0, 4, 6, 10}, {3, 3, 1.5, 3}},
        // Fondamentale + tierce majeure + quinte altérée + 7e MAJEURE (et non
        // mineure comme Dom7Sharp5/Dom7Flat5 ci-dessus) -- même pondération
        // de quinte (1.5, structurante) que ces deux templates, par symétrie.
        {ChordQuality::Maj7Flat5, {0, 4, 6, 11}, {3, 3, 1.5, 3}},
        {ChordQuality::Maj7Sharp5, {0, 4, 8, 11}, {3, 3, 1.5, 3}},
    };
    lib.scoring_ = ScoringParams{};  // valeurs par défaut, identiques au JSON de référence
    return lib;
}

}  // namespace arranger::chord_detector
