#include "style_library/style_loader.hpp"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <sys/stat.h>

namespace arranger::style_library {

namespace {

bool file_exists(const std::string& path) {
    struct stat buffer{};
    return ::stat(path.c_str(), &buffer) == 0;
}

nlohmann::json load_json_file(const std::string& path, const std::string& context) {
    if (!file_exists(path)) {
        throw std::runtime_error(context + ": fichier manquant: " + path);
    }
    std::ifstream in(path);
    nlohmann::json j;
    try {
        in >> j;
    } catch (const nlohmann::json::parse_error& e) {
        throw std::runtime_error(context + ": JSON invalide dans " + path + ": " + e.what());
    }
    return j;
}

InstrumentConfig parse_instrument_config(const nlohmann::json& j) {
    InstrumentConfig cfg;
    cfg.channel = j.at("channel").get<std::uint8_t>();
    if (j.contains("program") && !j.at("program").is_null()) {
        cfg.program = j.at("program").get<std::uint8_t>();
    }
    if (j.contains("soundfont_preset") && !j.at("soundfont_preset").is_null()) {
        cfg.soundfont_preset = j.at("soundfont_preset").get<std::string>();
    }
    return cfg;
}

HumanizeParams parse_humanize(const nlohmann::json& j) {
    HumanizeParams h;
    static const std::set<std::string> kKnownRangeFields = {"timing_jitter_ms", "velocity_jitter"};

    if (j.contains("timing_jitter_ms")) {
        const auto& arr = j.at("timing_jitter_ms");
        h.timing_jitter_ms_min = arr.at(0).get<double>();
        h.timing_jitter_ms_max = arr.at(1).get<double>();
    }
    if (j.contains("velocity_jitter")) {
        const auto& arr = j.at("velocity_jitter");
        h.velocity_jitter_min = arr.at(0).get<double>();
        h.velocity_jitter_max = arr.at(1).get<double>();
    }
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (kKnownRangeFields.count(it.key())) continue;
        std::vector<double> values;
        if (it.value().is_array()) {
            for (const auto& v : it.value()) values.push_back(v.get<double>());
        } else {
            values.push_back(it.value().get<double>());
        }
        h.extra[it.key()] = values;
    }
    return h;
}

TrackRoles parse_track_roles(const nlohmann::json& j, const std::string& context) {
    TrackRoles roles;
    try {
        roles.mode = track_mode_from_string(j.at("mode").get<std::string>());
    } catch (const std::exception& e) {
        throw std::runtime_error(context + ": " + e.what());
    }

    if (j.contains("voicing_style")) roles.voicing_style = j.at("voicing_style").get<std::string>();

    if (j.contains("default_role")) {
        try {
            roles.default_role = role_from_string(j.at("default_role").get<std::string>());
        } catch (const std::exception& e) {
            throw std::runtime_error(context + ": " + e.what());
        }
    }

    if (j.contains("note_roles")) {
        for (auto it = j.at("note_roles").begin(); it != j.at("note_roles").end(); ++it) {
            int note_number = 0;
            try {
                note_number = std::stoi(it.key());
            } catch (const std::exception&) {
                throw std::runtime_error(context + ": clé note_roles invalide (attendu un numéro de note): " +
                                          it.key());
            }
            if (note_number < 0 || note_number > 127) {
                throw std::runtime_error(context + ": numéro de note hors plage dans note_roles: " + it.key());
            }
            HarmonicRole role;
            try {
                role = role_from_string(it.value().get<std::string>());
            } catch (const std::exception& e) {
                throw std::runtime_error(context + ": " + e.what());
            }
            roles.note_roles[static_cast<std::uint8_t>(note_number)] = role;
        }
    }

    if (j.contains("humanize")) roles.humanize = parse_humanize(j.at("humanize"));

    return roles;
}

Pattern load_pattern(const std::string& dir_path, const std::string& pattern_id, const Style& style_so_far) {
    const std::string mid_path = dir_path + "/patterns/" + pattern_id + ".mid";
    const std::string roles_path = dir_path + "/patterns/" + pattern_id + ".roles.json";
    const std::string context = "StyleLoader (pattern \"" + pattern_id + "\")";

    if (!file_exists(mid_path)) {
        throw std::runtime_error(context + ": fichier MIDI manquant: " + mid_path);
    }
    MidiFile midi = MidiFile::read(mid_path);

    nlohmann::json roles_json = load_json_file(roles_path, context);

    Pattern pattern;
    pattern.id = pattern_id;
    pattern.ticks_per_quarter_note = midi.ticks_per_quarter_note;
    for (const auto& track : midi.tracks) {
        pattern.length_ticks = std::max(pattern.length_ticks, track.length_ticks);
    }
    if (roles_json.contains("reference_chord")) {
        pattern.reference_chord = roles_json.at("reference_chord").get<std::string>();
    }

    if (!roles_json.contains("tracks")) {
        throw std::runtime_error(context + ": champ \"tracks\" manquant dans " + roles_path);
    }

    // Toutes les notes de toutes les pistes du fichier .mid, à plat : on les
    // répartit ensuite par canal MIDI plutôt que par index de piste, pour ne
    // pas dépendre de l'ordre des pistes dans le fichier -- seul le canal
    // (déclaré dans style.json pour chaque instrument) fait foi.
    std::vector<MidiNoteEvent> all_notes;
    for (const auto& track : midi.tracks) {
        for (const auto& note : track.notes) all_notes.push_back(note);
    }

    for (auto it = roles_json.at("tracks").begin(); it != roles_json.at("tracks").end(); ++it) {
        const std::string& instrument_name = it.key();

        auto instrument_it = style_so_far.instruments.find(instrument_name);
        if (instrument_it == style_so_far.instruments.end()) {
            throw std::runtime_error(context + ": instrument \"" + instrument_name +
                                      "\" référencé dans " + roles_path +
                                      " mais absent de style.json (instruments)");
        }
        const std::uint8_t channel = instrument_it->second.channel;

        PatternTrack pt;
        pt.instrument_name = instrument_name;
        try {
            pt.roles = parse_track_roles(it.value(), context + " piste \"" + instrument_name + "\"");
        } catch (const std::exception& e) {
            throw std::runtime_error(std::string(e.what()) + " (fichier " + roles_path + ")");
        }

        for (const auto& note : all_notes) {
            if (note.channel == channel) pt.midi.notes.push_back(note);
        }
        std::sort(pt.midi.notes.begin(), pt.midi.notes.end(),
                  [](const MidiNoteEvent& a, const MidiNoteEvent& b) { return a.tick_on < b.tick_on; });

        pattern.tracks.push_back(std::move(pt));
    }

    return pattern;
}

}  // namespace

Style StyleLoader::load_from_directory(const std::string& dir_path) {
    const nlohmann::json j = load_json_file(dir_path + "/style.json", "StyleLoader");

    Style style;
    try {
        style.id = j.at("id").get<std::string>();
        style.name = j.at("name").get<std::string>();
        style.family = j.value("family", "");
        style.genre = j.at("genre").get<std::string>();
        style.time_signature = j.at("time_signature").get<std::string>();

        const auto& tempo = j.at("tempo_range");
        style.tempo_range.min = tempo.at("min").get<int>();
        style.tempo_range.max = tempo.at("max").get<int>();
        style.tempo_range.default_bpm = tempo.at("default").get<int>();

        style.swing_ratio = j.value("swing_ratio", 0.5);

        for (auto it = j.at("sections").begin(); it != j.at("sections").end(); ++it) {
            std::vector<std::string> ids;
            for (const auto& id : it.value()) ids.push_back(id.get<std::string>());
            style.sections[it.key()] = std::move(ids);
        }

        for (auto it = j.at("instruments").begin(); it != j.at("instruments").end(); ++it) {
            style.instruments[it.key()] = parse_instrument_config(it.value());
        }

        if (j.contains("tag_endings")) {
            for (auto it = j.at("tag_endings").begin(); it != j.at("tag_endings").end(); ++it) {
                style.tag_endings[it.key()] = it.value().get<std::string>();
            }
        }
    } catch (const nlohmann::json::exception& e) {
        throw std::runtime_error("StyleLoader: style.json malformé dans " + dir_path + ": " + e.what());
    }

    // Collecte des ids de patterns uniques référencés par toutes les sections
    // -- et aussi par tag_endings, qui référence des patterns "ending"
    // dédiés à une variante main précise, jamais listés dans sections eux-
    // mêmes (sinon ils seraient éligibles à la rotation automatique du pool
    // ending partagé, ce qui n'est pas leur rôle).
    std::set<std::string> pattern_ids;
    for (const auto& [section_name, ids] : style.sections) {
        (void)section_name;
        for (const auto& id : ids) pattern_ids.insert(id);
    }
    for (const auto& [main_id, ending_id] : style.tag_endings) {
        (void)main_id;
        pattern_ids.insert(ending_id);
    }

    for (const auto& id : pattern_ids) {
        style.patterns[id] = load_pattern(dir_path, id, style);
    }

    return style;
}

}  // namespace arranger::style_library
