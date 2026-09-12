#include "style_overrides/style_overrides.hpp"

#include <fstream>
#include <iostream>
#include <map>

#include <nlohmann/json.hpp>

namespace arranger::style_overrides {

namespace {

// Applique un seul champ optionnel (program/bankMsb/bankLsb) si present et
// valide dans l'objet JSON de surcharge -- avertit et ignore ce champ
// precis (sans abandonner les autres) si la valeur est hors 0..127 ou
// n'est pas un entier.
void apply_optional_field(const nlohmann::json& override_obj, const char* key,
                           std::optional<int>& target, int channel) {
    if (!override_obj.contains(key)) return;
    const auto& value = override_obj.at(key);
    if (!value.is_number_integer()) {
        std::cerr << "style_meta.json: instrument_overrides[\"" << channel << "\"][\"" << key
                  << "\"] n'est pas un entier -- ignore.\n";
        return;
    }
    const int v = value.get<int>();
    if (v < 0 || v > 127) {
        std::cerr << "style_meta.json: instrument_overrides[\"" << channel << "\"][\"" << key
                  << "\"]=" << v << " hors 0..127 -- ignore.\n";
        return;
    }
    target = v;
}

}  // namespace

int apply_instrument_overrides(cadenza::arranger::Style& style,
                                const std::filesystem::path& style_meta_path) {
    std::ifstream file(style_meta_path);
    if (!file.is_open()) return 0;  // pas de style_meta.json : aucun effet, silencieux

    nlohmann::json root;
    try {
        file >> root;
    } catch (const nlohmann::json::parse_error& e) {
        std::cerr << "style_meta.json (" << style_meta_path.string()
                  << ") : JSON malforme, aucune surcharge appliquee (" << e.what() << ")\n";
        return 0;
    }

    if (!root.contains("instrument_overrides") || !root.at("instrument_overrides").is_object()) {
        return 0;  // cle absente ou pas un objet : aucun effet, silencieux
    }

    // channel -> champs a surcharger, valides une seule fois (pas a
    // chaque part rencontree plus bas).
    struct Override { std::optional<int> program, bankMsb, bankLsb; };
    std::map<int, Override> overrides_by_channel;

    for (const auto& [channel_str, override_obj] : root.at("instrument_overrides").items()) {
        int channel = 0;
        try {
            size_t pos = 0;
            channel = std::stoi(channel_str, &pos);
            if (pos != channel_str.size()) throw std::invalid_argument("trailing chars");
        } catch (const std::exception&) {
            std::cerr << "style_meta.json: cle instrument_overrides[\"" << channel_str
                      << "\"] n'est pas un numero de canal valide -- ignoree.\n";
            continue;
        }
        if (channel < 1 || channel > 16) {
            std::cerr << "style_meta.json: canal " << channel
                      << " hors 1..16 -- entree ignoree.\n";
            continue;
        }
        if (!override_obj.is_object()) {
            std::cerr << "style_meta.json: instrument_overrides[\"" << channel_str
                      << "\"] n'est pas un objet -- ignoree.\n";
            continue;
        }
        Override ov;
        apply_optional_field(override_obj, "program", ov.program, channel);
        apply_optional_field(override_obj, "bankMsb", ov.bankMsb, channel);
        apply_optional_field(override_obj, "bankLsb", ov.bankLsb, channel);
        overrides_by_channel[channel] = ov;
    }

    if (overrides_by_channel.empty()) return 0;

    for (auto& section : style.sections) {
        for (auto& part : section.parts) {
            const auto it = overrides_by_channel.find(part.midiChannel);
            if (it == overrides_by_channel.end()) continue;
            const Override& ov = it->second;
            if (ov.program) part.program = *ov.program;
            if (ov.bankMsb) part.bankMsb = *ov.bankMsb;
            if (ov.bankLsb) part.bankLsb = *ov.bankLsb;
        }
    }

    return static_cast<int>(overrides_by_channel.size());
}

}  // namespace arranger::style_overrides
