#include <fstream>

#include <gtest/gtest.h>

#include "style_overrides/style_overrides.hpp"

using namespace arranger::style_overrides;
namespace ca = cadenza::arranger;
namespace fs = std::filesystem;

namespace {

fs::path write_temp_json(const std::string& content) {
    const fs::path path = fs::temp_directory_path() /
        ("style_overrides_test_" + std::to_string(std::rand()) + ".json");
    std::ofstream(path) << content;
    return path;
}

ca::Style build_two_section_style() {
    ca::Style style;
    for (const std::string& section_name : {"mainA", "mainB"}) {
        ca::Section section;
        section.name = section_name;

        ca::Part chord1;  // canal 14, celebre "ElClenGu" mais program=50 (cas reel)
        chord1.name = "pad";
        chord1.midiChannel = 14;
        chord1.instrument = "Electric Clean Guitar";
        chord1.program = 50;
        chord1.bankMsb = 0;
        chord1.bankLsb = 0;
        section.parts.push_back(chord1);

        ca::Part bass;  // canal non touche par les tests, doit rester intact
        bass.name = "bass";
        bass.midiChannel = 11;
        bass.program = 17;
        bass.bankMsb = 8;
        section.parts.push_back(bass);

        style.sections.push_back(section);
    }
    return style;
}

}  // namespace

TEST(ApplyInstrumentOverrides, FichierAbsentNaAucunEffet) {
    auto style = build_two_section_style();
    const int n = apply_instrument_overrides(style, "/chemin/qui/nexiste/pas/style_meta.json");
    EXPECT_EQ(n, 0);
    EXPECT_EQ(style.sections[0].parts[0].program, 50);  // inchange
}

TEST(ApplyInstrumentOverrides, CasReelChicago12barCanal14) {
    // Reproduit exactement le cas trouve a l'ecoute : canal 14 etiquete
    // "Electric Clean Guitar" mais program=50 (Strings) -- corrige vers
    // une vraie guitare electrique (program 27).
    auto path = write_temp_json(R"({
        "name": "Chicago 12 Bar", "family": "Blues & Soul",
        "instrument_overrides": {
            "14": {"program": 27, "bankMsb": 0, "bankLsb": 0}
        }
    })");
    auto style = build_two_section_style();

    const int n = apply_instrument_overrides(style, path);

    EXPECT_EQ(n, 1);
    for (const auto& section : style.sections) {
        for (const auto& part : section.parts) {
            if (part.midiChannel == 14) {
                EXPECT_EQ(part.program, 27);
                EXPECT_EQ(part.bankMsb, 0);
                EXPECT_EQ(part.bankLsb, 0);
            } else if (part.midiChannel == 11) {
                // Canal non liste dans instrument_overrides : intact.
                EXPECT_EQ(part.program, 17);
                EXPECT_EQ(part.bankMsb, 8);
            }
        }
    }
    fs::remove(path);
}

TEST(ApplyInstrumentOverrides, ChampPartielNeTouchePasLesAutres) {
    // Seul "program" fourni -- bankMsb/bankLsb doivent garder leur valeur
    // d'origine, pas etre remis a zero/vide.
    auto path = write_temp_json(R"({"instrument_overrides": {"14": {"program": 27}}})");
    auto style = build_two_section_style();

    apply_instrument_overrides(style, path);

    const auto& part = style.sections[0].parts[0];
    EXPECT_EQ(part.program, 27);
    EXPECT_EQ(part.bankMsb, 0);   // valeur d'origine, non touchee
    EXPECT_EQ(part.bankLsb, 0);   // valeur d'origine, non touchee
    fs::remove(path);
}

TEST(ApplyInstrumentOverrides, CanalAbsentDeLaTableResteIntact) {
    auto path = write_temp_json(R"({"instrument_overrides": {"14": {"program": 27}}})");
    auto style = build_two_section_style();

    apply_instrument_overrides(style, path);

    const auto& bass = style.sections[0].parts[1];  // canal 11, jamais mentionne
    EXPECT_EQ(bass.midiChannel, 11);
    EXPECT_EQ(bass.program, 17);
    EXPECT_EQ(bass.bankMsb, 8);
    fs::remove(path);
}

TEST(ApplyInstrumentOverrides, SAppliqueAToutesLesSectionsPasUneSeule) {
    auto path = write_temp_json(R"({"instrument_overrides": {"14": {"program": 27}}})");
    auto style = build_two_section_style();

    apply_instrument_overrides(style, path);

    EXPECT_EQ(style.sections[0].parts[0].program, 27);  // mainA
    EXPECT_EQ(style.sections[1].parts[0].program, 27);  // mainB aussi
    fs::remove(path);
}

TEST(ApplyInstrumentOverrides, JsonMalformeNeFaitPasPlanterEtNAppliqueRien) {
    auto path = write_temp_json("{ceci n'est pas du JSON valide");
    auto style = build_two_section_style();

    const int n = apply_instrument_overrides(style, path);

    EXPECT_EQ(n, 0);
    EXPECT_EQ(style.sections[0].parts[0].program, 50);  // inchange
    fs::remove(path);
}

TEST(ApplyInstrumentOverrides, CleInstrumentOverridesAbsenteNaAucunEffet) {
    // style_meta.json existant mais ne contenant que name/family (cas
    // largement majoritaire -- ne doit jamais lever d'erreur).
    auto path = write_temp_json(R"({"name": "Chicago 12 Bar", "family": "Blues & Soul"})");
    auto style = build_two_section_style();

    const int n = apply_instrument_overrides(style, path);

    EXPECT_EQ(n, 0);
    EXPECT_EQ(style.sections[0].parts[0].program, 50);
    fs::remove(path);
}

TEST(ApplyInstrumentOverrides, CanalHorsBornesEstIgnoreSansPlanter) {
    auto path = write_temp_json(R"({"instrument_overrides": {"99": {"program": 27}}})");
    auto style = build_two_section_style();

    const int n = apply_instrument_overrides(style, path);

    EXPECT_EQ(n, 0);
    fs::remove(path);
}

TEST(ApplyInstrumentOverrides, ValeurHorsBornesEstIgnoreeSansPlanter) {
    auto path = write_temp_json(R"({"instrument_overrides": {"14": {"program": 200}}})");
    auto style = build_two_section_style();

    apply_instrument_overrides(style, path);

    EXPECT_EQ(style.sections[0].parts[0].program, 50);  // valeur invalide ignoree, inchangee
    fs::remove(path);
}
