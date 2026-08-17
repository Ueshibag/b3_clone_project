// validate_style.cpp
//
// Step 7 de docs/midi_arranger/sty_conversion_workflow.md : verifie qu'un
// style charge correctement, sans avoir a le jouer (voir style_player_cli
// pour l'ecoute complete, step 8).
//
// Compilation (autonome, sans toucher au CMake principal -- meme approche
// que celle utilisee plus tot dans le projet pour tester le hot-swap).
// Sortie dans /tmp, PAS a la racine du depot -- un executable compile est
// un artefact, pas du code source, et /tmp evite tout risque de commit
// accidentel (pas besoin de s'en souvenir dans .gitignore) :
//
//   g++ -std=c++20 \
//       -I rpi_upper/midi_arranger/engine/libs/style_library/include \
//       validate_style.cpp \
//       rpi_upper/midi_arranger/engine/libs/style_library/src/*.cpp \
//       -o /tmp/validate_style
//
// Usage :
//   /tmp/validate_style rpi_upper/midi_arranger/styles/BarryDisco
//
#include "style_library/style_loader.hpp"

#include <iostream>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <dossier_du_style>\n";
        return 1;
    }

    try {
        auto style = arranger::style_library::StyleLoader::load_from_directory(argv[1]);
        std::cout << "OK: " << style.name << " (" << style.id << ")\n";
        std::cout << "  " << style.instruments.size() << " instrument(s)\n";
        for (const auto& [name, cfg] : style.instruments) {
            std::cout << "    - " << name << " (canal " << static_cast<int>(cfg.channel) << ")\n";
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "ECHEC: " << e.what() << "\n";
        return 1;
    }
}
