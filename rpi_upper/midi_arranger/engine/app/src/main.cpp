// Point d'entrée du moteur d'arrangeur (tourne sur RPi5 #1, à côté de
// setBfree). Assemble les modules de engine/libs/ en une boucle temps réel
// unique :
//
//   MIDI in (clavier inférieur) --> chord_detector --> chord_bridge
//                                        |          (cadenza::midi::Chord)
//   OSC in (dashboard) --> [état partagé, protégé par mutex]
//                                        |
//                              style_orchestrator (cadenza_core :
//                                StyParser / PatternTransposer / RuntimePlayback)
//                                        |         (mutuellement exclusif)
//                                        |                    |
//                                        +------> MIDI out <---- metronome
//
// Détection d'accord (chord_detector) inchangée depuis avant l'intégration
// de cadenza_core -- déjà testée/validée (corpus de 288 cas, conciliation
// double-clavier, mode sustain), seul le RENDU du pattern (transposition/
// voicing/séquencement de sections) utilise cadenza_core désormais, via
// notre propre style_orchestrator (StyleEngine de Cadenza n'est pas
// portable tel quel, couplé à leur AudioEngine/JUCE -- voir
// libs/style_orchestrator et third_party/cadenza_core/README.md). Voir
// docs/midi_arranger/decisions.md pour le choix et la portée de cette
// intégration.
//
// Arrangeur et métronome sont mutuellement exclusifs (voir docs/specs/) :
// démarrer l'un coupe l'autre net (pas d'ending gracieux), à la prochaine
// mesure, au même tempo -- voir la logique de bascule dans la boucle
// principale.
//
// Changement de style à chaud (SelectStyleCommand) : style/orchestrator
// sont détenus par des unique_ptr/shared_ptr, reconstruits ensemble et
// échangés atomiquement sous shared.mutex -- jamais mutés en place, pour
// éviter toute référence pendante. La boucle temps réel tient ce même
// mutex chaque fois qu'elle déréférence ces pointeurs (pas seulement pour
// les champs de SharedState), afin qu'aucune des deux threads ne puisse
// lire un objet en cours de remplacement par l'autre.
//
// Simplification assumée, préexistante à cet incrément : `port` lui-même
// n'est pas protégé par ce mutex (appelé depuis les deux threads sans
// verrou dédié) -- à durcir si ça devient un problème observable, hors
// périmètre de cet incrément.
//
// Usage :
//   arranger_engine --style <dossier_contenant_un_.sty> --upper-channel <canal> [--osc-port 9000]
//                    [--lower-channel 1] [--status-host <ip>] [--status-port 9001]
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <type_traits>
#include <variant>

#include "chord_detector/chord_analyzer.hpp"
#include "chord_detector/dual_keyboard.hpp"
#include "chord_detector/note_hold_tracker.hpp"
#include "metronome/bar_timing.hpp"
#include "metronome/metronome.hpp"
#include "midi_io/alsa_sequencer_port.hpp"
#include "midi_io/input_dispatch.hpp"
#include "osc_control/osc_server.hpp"
#include "osc_control/osc_status_sender.hpp"
#include "style_orchestrator/chord_bridge.hpp"
#include "style_orchestrator/style_orchestrator.hpp"
#include "Arranger/StyParser.h"

using namespace arranger;
using Clock = std::chrono::steady_clock;

namespace {

std::atomic<bool> g_running{true};
void handle_signal(int) { g_running = false; }

struct Config {
    std::string style_dir;
    int osc_port = 9000;
    std::uint8_t lower_channel = 1;
    std::uint8_t upper_channel = 0;
    bool upper_channel_set = false;
    std::string status_host = "127.0.0.1";
    int status_port = 9001;
    std::uint8_t metronome_accent_note = metronome::Metronome::kAccentNote;
    std::uint8_t metronome_regular_note = metronome::Metronome::kRegularNote;
};

Config parse_args(int argc, char** argv) {
    Config cfg;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) throw std::runtime_error("Argument manquant après " + arg);
            return argv[++i];
        };
        if (arg == "--style") cfg.style_dir = next();
        else if (arg == "--osc-port") cfg.osc_port = std::stoi(next());
        else if (arg == "--lower-channel") cfg.lower_channel = static_cast<std::uint8_t>(std::stoi(next()));
        else if (arg == "--upper-channel") {
            cfg.upper_channel = static_cast<std::uint8_t>(std::stoi(next()));
            cfg.upper_channel_set = true;
        }
        else if (arg == "--status-host") cfg.status_host = next();
        else if (arg == "--status-port") cfg.status_port = std::stoi(next());
        else if (arg == "--metronome-accent-note")
            cfg.metronome_accent_note = static_cast<std::uint8_t>(std::stoi(next()));
        else if (arg == "--metronome-regular-note")
            cfg.metronome_regular_note = static_cast<std::uint8_t>(std::stoi(next()));
        else throw std::runtime_error("Argument inconnu: " + arg);
    }
    if (cfg.style_dir.empty()) throw std::runtime_error("--style <dossier> est requis");
    if (!cfg.upper_channel_set) {
        throw std::runtime_error("--upper-channel <canal> est requis (les accords peuvent "
                                  "apparaître sur l'un ou l'autre clavier, voir docs/specs/)");
    }
    if (cfg.upper_channel == cfg.lower_channel) {
        throw std::runtime_error("--upper-channel et --lower-channel doivent être différents");
    }
    return cfg;
}

enum class PlaybackMode { Idle, Arranger, Metronome };

// État partagé entre le thread OSC (liblo) et la boucle temps réel
// principale -- protégé par un mutex, volontairement simple (pas de
// structure lock-free) car les commandes utilisateur sont rares comparées
// au taux de rafraîchissement de la boucle temps réel.
//
// style/orchestrator vivent ici (pas en variables locales de main())
// precisement parce qu'ils doivent pouvoir etre remplaces ensemble, sous ce
// meme mutex, depuis le thread OSC (SelectStyleCommand).
struct SharedState {
    std::mutex mutex;
    double arranger_tempo_bpm = 120.0;

    PlaybackMode mode = PlaybackMode::Idle;

    // Bascule en attente (arrangeur<->métronome), déclenchée par une
    // commande mais différée jusqu'au prochain début de mesure -- voir
    // metronome::next_bar_boundary.
    std::optional<Clock::time_point> pending_switch_time;
    std::optional<PlaybackMode> pending_switch_target;
    double pending_switch_tempo = 0.0;

    std::shared_ptr<const cadenza::arranger::Style> style;
    std::unique_ptr<style_orchestrator::StyleOrchestrator> orchestrator;
};

// Trouve la premiere section dont le nom commence par `prefix` (insensible
// a la casse) -- utilise pour retrouver les sections Ending/Fill/Break
// d'un style sans connaitre leur nom exact (convention Yamaha : "endingA",
// "fillAB", "fillBA", "break"...). nullptr si aucune ne correspond (~2%
// des styles de la bibliotheque de test de l'auteur de cadenza_core
// n'ont pas toutes les sections attendues -- voir IMPLEMENTED.md).
const cadenza::arranger::Section* find_section_by_prefix(
    const cadenza::arranger::Style& style, const std::string& prefix) {
    auto to_lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
        return s;
    };
    const std::string lower_prefix = to_lower(prefix);
    for (const auto& section : style.sections) {
        if (to_lower(section.name).rfind(lower_prefix, 0) == 0) return &section;
    }
    return nullptr;
}

// Cherche un fill lie a la section actuelle (convention Yamaha "fillXY" --
// transition section X vers Y, ex. "fillBA" pour un fill menant de B vers
// A) : essaie d'abord "fill" + derniere lettre de la section courante
// (ex. "fillB..." si on est sur "mainB"), sinon retombe sur le premier
// "fill*" disponible plutot que de ne rien jouer du tout.
const cadenza::arranger::Section* find_fill_section(
    const cadenza::arranger::Style& style, const std::string& current_section_name) {
    if (!current_section_name.empty()) {
        const std::string preferred = "fill" + std::string(1, current_section_name.back());
        if (const auto* sec = find_section_by_prefix(style, preferred)) return sec;
    }
    return find_section_by_prefix(style, "fill");
}

}  // namespace

// Trouve le premier fichier .sty/.STY dans un dossier de style (convention
// "un dossier par style", voir rpi_upper/midi_arranger/styles/) -- le
// dossier peut aussi contenir d'anciens fichiers intermediaires (sortie.csv,
// full.mid...) laisses par l'ancien workflow de conversion manuel, retire
// du depot (voir decisions.md pour l'historique) ; on ne s'interesse qu'au
// .sty lui-meme, plus jamais aux fichiers intermediaires depuis
// l'integration de cadenza_core (StyParser lit directement le .sty).
std::filesystem::path find_sty_file(const std::filesystem::path& style_dir) {
    for (const auto& entry : std::filesystem::directory_iterator(style_dir)) {
        if (!entry.is_regular_file()) continue;
        auto ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
        if (ext == ".sty") return entry.path();
    }
    throw std::runtime_error("Aucun fichier .sty trouvé dans " + style_dir.string());
}

// Charge un style directement depuis son .sty (StyParser, cadenza_core) --
// remplace l'ancien style_library::StyleLoader::load_from_directory. Lance
// std::runtime_error si le parsing echoue (StyParser lui-meme ne lance
// jamais -- voir StyParseResult::ok/error -- convertit ici en exception
// pour rester coherent avec le reste de ce fichier, qui traite tout
// echec de chargement par exception). id/name pris du nom du DOSSIER
// (convention "un dossier par style" deja en place, ex. "BarryDisco"),
// pas de la valeur par defaut generique de StyParser ("Imported Style")
// -- constate en testant : sans cette option, le nom affiche ne
// reflete jamais l'identite reelle du style.
std::shared_ptr<cadenza::arranger::Style> load_style_from_directory(const std::filesystem::path& style_dir) {
    const auto sty_path = find_sty_file(style_dir);
    cadenza::arranger::StyParseOptions options;
    options.overrideId = style_dir.filename().string();
    options.overrideName = style_dir.filename().string();
    auto result = cadenza::arranger::parseStyFile(sty_path.string(), options);
    if (!result.ok) {
        throw std::runtime_error("Échec du chargement de " + sty_path.string() + ": " + result.error);
    }
    return std::make_shared<cadenza::arranger::Style>(std::move(result.style));
}

int main(int argc, char** argv) {
    // Sortie non bufferisee : sans ca, std::cout/cerr redige vers un
    // FICHIER (comme le fait runb3.sh, `>> "$ARRANGER_LOG_FILE" 2>&1`) sont
    // bufferises en bloc par la libc (pas ligne par ligne comme sur un vrai
    // terminal) -- rien n'apparait dans le fichier de log tant que le
    // tampon ne s'est pas rempli ou que le process ne s'arrete pas. Trouve
    // en essayant de diagnostiquer un probleme reel sur materiel : le log
    // etait systematiquement vide alors que le moteur tournait et
    // repondait correctement aux commandes OSC.
    std::cout.setf(std::ios::unitbuf);
    std::cerr.setf(std::ios::unitbuf);

    Config config;
    try {
        config = parse_args(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "Erreur: " << e.what() << "\n";
        std::cerr << "Usage: arranger_engine --style <dossier_contenant_un_.sty> --upper-channel <canal> "
                     "[--osc-port 9000] [--lower-channel 1] [--status-host <ip>] [--status-port 9001] "
                     "[--metronome-accent-note 56] [--metronome-regular-note 37]\n";
        return 1;
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    try {
        // Dossier parent de --style : c'est la ou SelectStyleCommand ira
        // chercher un style par son id (ex. styles_root/BarryDisco).
        const std::filesystem::path styles_root =
            std::filesystem::path(config.style_dir).parent_path();

        SharedState shared;
        shared.style = load_style_from_directory(config.style_dir);
        std::cout << "Style chargé: " << shared.style->name << " (" << shared.style->id << ")\n";
        shared.arranger_tempo_bpm = shared.style->defaultTempo;

        // --- MIDI temps réel (nécessite un vrai sous-système ALSA -- voir
        // AlsaSequencerPort pour la stratégie de validation manuelle).
        midi_io::AlsaSequencerPort port("arranger_engine");

        // Deux trackers independants : les accords peuvent apparaitre sur
        // l'un OU l'autre clavier selon la partition (main gauche en
        // accords/main droite en melodie, ou l'inverse avec basse a gauche)
        // -- voir chord_detector::reconcile_chord pour la conciliation.
        // Detection d'accord INCHANGEE (deja testee/validee -- corpus de
        // 288 cas, conciliation double-clavier, mode sustain) -- seule la
        // partie "rendu du pattern" beneficie de cadenza_core, voir
        // decisions.md et style_orchestrator/chord_bridge.hpp pour la
        // conversion vers cadenza::midi::Chord.
        chord_detector::NoteHoldTracker lower_chord_tracker(
            chord_detector::ChordAnalyzer(chord_detector::ChordTemplateLibrary::built_in_default()));
        chord_detector::NoteHoldTracker upper_chord_tracker(
            chord_detector::ChordAnalyzer(chord_detector::ChordTemplateLibrary::built_in_default()));

        shared.orchestrator = std::make_unique<style_orchestrator::StyleOrchestrator>(port);
        metronome::Metronome metronome_engine(metronome::Metronome::kDefaultTempoBpm,
                                               config.metronome_accent_note, config.metronome_regular_note);
        osc_control::OscStatusSender status_sender(config.status_host, config.status_port);

        // Desactive AVANT set_style() : sans ca, l'orchestrateur ferait
        // sonner le temps 1 de la premiere section immediatement au
        // lancement du programme, avant meme un premier StartCommand --
        // bug reel trouve en cablant cette integration, voir
        // StyleOrchestrator::set_enabled/switch_to_section. set_style()
        // envoie quand meme deja le Program Change/Bank Select/etc. de
        // chaque partie (voir apply_section_channel_setup) -- remplace
        // l'ancien audio_bridge::configure_instruments, plus besoin d'un
        // appel separe.
        shared.orchestrator->set_enabled(false);
        shared.orchestrator->set_style(shared.style);
        shared.orchestrator->set_on_section_changed(
            [&status_sender](const std::string& name) { status_sender.send_transport_state(name); });
        shared.orchestrator->set_on_stop_requested([&shared, &status_sender] {
            shared.mode = PlaybackMode::Idle;
            status_sender.send_transport_state("");  // eteint l'afficheur de section cote dashboard
        });

        // --- Serveur OSC : traduit les commandes du dashboard en actions.
        // Le handler s'exécute sur le thread interne de liblo -- protégé par
        // le mutex partagé.
        osc_control::OscServer osc_server(
            config.osc_port, [&](const osc_control::OscCommand& command) {
                std::lock_guard<std::mutex> lock(shared.mutex);
                std::visit(
                    [&](auto&& cmd) {
                        using T = std::decay_t<decltype(cmd)>;

                        if constexpr (std::is_same_v<T, osc_control::StartCommand>) {
                            if (shared.mode == PlaybackMode::Metronome) {
                                // Bascule différée au prochain début de mesure du métronome,
                                // au tempo hérité du métronome (voir décision utilisateur).
                                auto boundary = metronome::next_bar_boundary(
                                    metronome_engine.bar_reference_time(), metronome_engine.tempo_bpm(),
                                    metronome::beats_per_bar(metronome_engine.meter()), Clock::now());
                                shared.pending_switch_time = boundary;
                                shared.pending_switch_target = PlaybackMode::Arranger;
                                shared.pending_switch_tempo = metronome_engine.tempo_bpm();
                            } else if (shared.mode == PlaybackMode::Idle) {
                                std::cout << "StartCommand recu (Idle -> Arranger)\n";
                                shared.orchestrator->set_enabled(true);
                                shared.mode = PlaybackMode::Arranger;
                            }
                            // Déjà en mode Arranger : rien à faire (StartCommand est déjà
                            // un no-op si on joue déjà -- StyleOrchestrator::set_enabled
                            // sur un orchestrateur deja actif ne fait rien de plus).
                        } else if constexpr (std::is_same_v<T, osc_control::StopCommand>) {
                            // Arret gracieux : joue la section Ending une fois puis
                            // s'arrete (return_to vide -- un one-shot sans retour
                            // s'arrete tout seul, voir StyleOrchestrator::
                            // handle_bar_boundary). Repli sur un arret immediat a la
                            // prochaine mesure si le style n'a pas de section Ending
                            // (StyParser peut produire un style incomplet -- voir
                            // IMPLEMENTED.md, ~98% de conversion propre, pas 100%).
                            if (const auto* ending = find_section_by_prefix(*shared.style, "ending")) {
                                shared.orchestrator->request_section(ending->name, /*once=*/true, /*return_to=*/"");
                            } else {
                                shared.orchestrator->request_stop_at_bar_boundary();
                            }
                        } else if constexpr (std::is_same_v<T, osc_control::FillCommand>) {
                            const std::string return_to = shared.orchestrator->current_section();
                            if (const auto* fill = find_fill_section(*shared.style, return_to)) {
                                shared.orchestrator->request_section(fill->name, /*once=*/true, return_to);
                            }
                            // Pas de section fill trouvee dans ce style : no-op.
                        } else if constexpr (std::is_same_v<T, osc_control::BreakCommand>) {
                            const std::string return_to = shared.orchestrator->current_section();
                            if (const auto* brk = find_section_by_prefix(*shared.style, "break")) {
                                shared.orchestrator->request_section(brk->name, /*once=*/true, return_to);
                            }
                            // Pas de section break dans ce style : no-op.
                        } else if constexpr (std::is_same_v<T, osc_control::SetTempoCommand>) {
                            shared.arranger_tempo_bpm = cmd.bpm;
                        } else if constexpr (std::is_same_v<T, osc_control::ToggleInstrumentCommand>) {
                            shared.orchestrator->set_instrument_enabled(cmd.instrument_name, cmd.enabled);
                        } else if constexpr (std::is_same_v<T, osc_control::SetInstrumentVolumeCommand>) {
                            shared.orchestrator->set_instrument_volume(cmd.instrument_name, cmd.volume);
                        } else if constexpr (std::is_same_v<T, osc_control::SetMasterVolumeCommand>) {
                            shared.orchestrator->set_master_volume(cmd.volume);
                        } else if constexpr (std::is_same_v<T, osc_control::SetChordSustainCommand>) {
                            lower_chord_tracker.set_sustain_mode(cmd.enabled);
                            upper_chord_tracker.set_sustain_mode(cmd.enabled);
                        } else if constexpr (std::is_same_v<T, osc_control::SelectStyleCommand>) {
                            if (cmd.style_id == shared.style->id) {
                                std::cout << "Style déjà actif: " << cmd.style_id << " (rien à faire)\n";
                            } else {
                                try {
                                    const std::filesystem::path new_style_path = styles_root / cmd.style_id;
                                    auto new_style = load_style_from_directory(new_style_path);
                                    auto new_orchestrator =
                                        std::make_unique<style_orchestrator::StyleOrchestrator>(port);

                                    // Coupe net l'arrangeur en cours si actif -- continuer a
                                    // jouer l'ancien style avec le nouvel orchestrateur n'aurait
                                    // pas de sens. Le metronome, lui, n'est pas concerne par
                                    // un changement de style : on ne le touche pas.
                                    if (shared.mode == PlaybackMode::Arranger) {
                                        shared.orchestrator->all_notes_off();
                                        shared.mode = PlaybackMode::Idle;
                                    }
                                    // Desactive tant qu'on n'est pas revenu en mode Arranger --
                                    // meme raison que le chargement initial, voir plus bas.
                                    new_orchestrator->set_enabled(false);
                                    new_orchestrator->set_style(new_style);
                                    new_orchestrator->set_on_section_changed(
                                        [&status_sender](const std::string& name) {
                                            status_sender.send_transport_state(name);
                                        });
                                    new_orchestrator->set_on_stop_requested(
                                        [&shared, &status_sender] {
                                            shared.mode = PlaybackMode::Idle;
                                            status_sender.send_transport_state("");
                                        });

                                    shared.style = std::move(new_style);
                                    shared.orchestrator = std::move(new_orchestrator);
                                    shared.arranger_tempo_bpm = shared.style->defaultTempo;

                                    std::cout << "Style changé à chaud: " << shared.style->name
                                              << " (" << shared.style->id << ")\n";
                                } catch (const std::exception& e) {
                                    std::cerr << "Échec du changement de style vers \"" << cmd.style_id
                                              << "\": " << e.what() << " -- style précédent conservé.\n";
                                }
                            }
                        } else if constexpr (std::is_same_v<T, osc_control::MetronomeStartCommand>) {
                            if (shared.mode == PlaybackMode::Arranger) {
                                // Deduit de la position en ticks de l'orchestrateur
                                // (voir StyleOrchestrator::ticks_until_next_bar), pas
                                // d'une reference "debut de boucle" en temps reel --
                                // ce concept n'existe plus depuis le passage au rendu
                                // tick-par-tick (voir decisions.md).
                                const double tempo_bpm = shared.arranger_tempo_bpm;
                                const double ms_per_tick =
                                    60000.0 / tempo_bpm / shared.style->ticksPerBeat;
                                const auto boundary = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                    std::chrono::duration<double, std::milli>(
                                        shared.orchestrator->ticks_until_next_bar() * ms_per_tick));
                                shared.pending_switch_time = boundary;
                                shared.pending_switch_target = PlaybackMode::Metronome;
                                shared.pending_switch_tempo = tempo_bpm;
                            } else if (shared.mode == PlaybackMode::Idle) {
                                metronome_engine.start(Clock::now());
                                // Channel Volume (CC7) forcé au maximum sur le
                                // canal du métronome : la vélocité des clics
                                // (Metronome::kAccentNote/kRegularNote) ne
                                // suffit pas seule à garantir le volume
                                // maximal si le synthé (FluidSynth) applique
                                // encore sa valeur GM par défaut pour ce
                                // canal (100/127, PAS 127 -- un plafond
                                // invisible qui s'ajoute à la vélocité, sans
                                // rapport avec le potentiomètre MASTER du
                                // dashboard) -- voir bug rapporté : métronome
                                // insuffisant même MASTER poussé à fond.
                                port.send_control_change(metronome::Metronome::kMidiChannel, 7, 127);
                                shared.mode = PlaybackMode::Metronome;
                            }
                        } else if constexpr (std::is_same_v<T, osc_control::MetronomeStopCommand>) {
                            if (shared.mode == PlaybackMode::Metronome) {
                                if (auto off = metronome_engine.stop()) port.send_output(*off);
                                shared.mode = PlaybackMode::Idle;
                            }
                        } else if constexpr (std::is_same_v<T, osc_control::SetMetronomeTempoCommand>) {
                            metronome_engine.set_tempo_bpm(cmd.bpm);
                        } else if constexpr (std::is_same_v<T, osc_control::SetMetronomeMeterCommand>) {
                            metronome_engine.set_meter(cmd.beats_per_bar == 3 ? metronome::Meter::ThreeFour
                                                                               : metronome::Meter::FourFour);
                        }
                    },
                    command);
            });

        std::cout << "Serveur OSC en écoute sur le port " << config.osc_port << "\n";
        std::cout << "Statut envoyé vers " << config.status_host << ":" << config.status_port << "\n";
        std::cout << "Prêt. En attente de /arrangeur/start ou /arrangeur/metronome/start...\n";

        // Accumulateur de ticks (temps reel ecoule -> ticks pour
        // StyleOrchestrator::tick(), voir remplacement de l'ancien modele
        // "rendu du motif entier a la limite de mesure" par un modele
        // tick-par-tick, decisions.md). tick_accumulator porte les ticks
        // fractionnaires d'un tour de boucle a l'autre (la troncature
        // entiere seule perdrait du temps a chaque tour, un ecart
        // cumulatif au tempo sur une session longue).
        Clock::time_point last_tick_time = Clock::now();
        double tick_accumulator = 0.0;
        int last_reported_beat = -1;  // pour n'envoyer le statut que si le temps change
        // Dernier symbole d'accord envoyé au dashboard -- sert à ne pas
        // spammer l'OSC à chaque tour de boucle (voir plus bas). Chaîne
        // vide = état initial, cohérent avec l'affichage "éteint" par
        // défaut côté dashboard (main_window.py), donc pas d'envoi inutile
        // au démarrage.
        std::string last_sent_chord;
        // Accord par défaut tant qu'aucun accord n'a encore été détecté au
        // clavier : batterie/basse peuvent tout de même démarrer (chord_held
        // sera false, donc piano/guitare/cordes resteront suspendus jusqu'à
        // la première détection réelle -- voir docs/specs/ §8).
        const chord_detector::Chord default_chord{0, chord_detector::ChordQuality::Maj, 0, 0.0};

        while (g_running) {
            const Clock::time_point now = Clock::now();

            // 1. Ingestion MIDI temps réel -> détecteurs d'accords (toujours
            // actif, même en mode métronome, pour ne rien perdre au retour).
            // Les deux claviers sont dispatchés en parallèle -- voir
            // chord_detector::reconcile_chord pour la conciliation.
            while (auto event = port.poll_input()) {
                midi_io::dispatch_input_event(*event, config.lower_channel, lower_chord_tracker);
                midi_io::dispatch_input_event(*event, config.upper_channel, upper_chord_tracker);
            }
            // Les deux `poll()` DOIVENT être appelés à chaque tour, que leur
            // retour soit utilisé ou non : ils font avancer l'état interne
            // (fenêtre de stabilisation, held, last_confirmed_at). On ignore
            // volontairement leur valeur de retour ici -- voir ci-dessous
            // pourquoi on ne s'y fie plus pour décider d'un envoi OSC.
            (void)lower_chord_tracker.poll(now);
            (void)upper_chord_tracker.poll(now);
            {
                // Réconciliation recalculée à CHAQUE tour (et pas seulement
                // quand l'un des deux poll() signale un changement) : depuis
                // que last_confirmed_at peut être rafraîchi par un tracker
                // sans qu'un ChordChangedEvent soit émis (rejouer un accord
                // déjà "tenu" en mémoire via sustain_mode -- voir
                // note_hold_tracker.cpp), le résultat de reconcile_chord()
                // peut changer (départage par fraîcheur) même quand ni
                // lower_chord_tracker.poll() ni upper_chord_tracker.poll()
                // n'ont individuellement signalé de changement. On compare
                // donc directement le texte à afficher plutôt que de se fier
                // aux événements individuels -- l'appel est bon marché (pas
                // de MIDI ni d'I/O), donc le faire à chaque tour est sans
                // impact mesurable sur la boucle temps réel.
                auto combined = chord_detector::reconcile_chord(
                    lower_chord_tracker.current_chord(), lower_chord_tracker.is_chord_held(),
                    lower_chord_tracker.last_confirmed_at(),
                    upper_chord_tracker.current_chord(), upper_chord_tracker.is_chord_held(),
                    upper_chord_tracker.last_confirmed_at());
                // Pour l'affichage dashboard, on ne veut QUE les accords
                // reellement tenus (confiants) -- chaine vide sinon (voir
                // reconcile_chord : held=false si aucun accord confiant).
                const std::string chord_to_display =
                    combined.held && combined.chord ? combined.chord->to_string() : "";
                if (chord_to_display != last_sent_chord) {
                    status_sender.send_current_chord(chord_to_display);
                    last_sent_chord = chord_to_display;
                }

                // Alimente l'orchestrateur avec l'accord reconcilie -- meme
                // logique que l'ancien pattern_sequencer::render(chord,
                // chord_held) : accord par defaut (Do majeur) si rien n'est
                // tenu (racine/batterie continuent quand meme, voir
                // set_chord_held), sinon l'accord reellement detecte.
                {
                    std::lock_guard<std::mutex> lock(shared.mutex);
                    const chord_detector::Chord chord = combined.chord.value_or(default_chord);
                    shared.orchestrator->set_chord(style_orchestrator::to_cadenza_chord(chord));
                    shared.orchestrator->set_chord_held(combined.held);
                }
            }

            // 2. Bascule différée arrangeur<->métronome, si son heure est arrivée.
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                if (shared.pending_switch_time && now >= *shared.pending_switch_time) {
                    if (shared.mode == PlaybackMode::Arranger) {
                        // Coupe net (pas d'ending) et annule tout ce qui restait en
                        // file pour l'arrangeur.
                        shared.orchestrator->all_notes_off();
                    } else if (shared.mode == PlaybackMode::Metronome) {
                        if (auto off = metronome_engine.stop()) port.send_output(*off);
                    }

                    if (*shared.pending_switch_target == PlaybackMode::Metronome) {
                        metronome_engine.set_tempo_bpm(shared.pending_switch_tempo);
                        metronome_engine.start(*shared.pending_switch_time);
                        // Voir le commentaire jumeau plus haut (démarrage
                        // immédiat depuis Idle) -- même raison, même correctif,
                        // pour ce second point d'entrée dans le mode Metronome
                        // (bascule différée, alignée sur la mesure, depuis
                        // Arranger).
                        port.send_control_change(metronome::Metronome::kMidiChannel, 7, 127);
                        shared.mode = PlaybackMode::Metronome;
                    } else {
                        shared.arranger_tempo_bpm = shared.pending_switch_tempo;
                        shared.orchestrator->set_enabled(true);
                        shared.mode = PlaybackMode::Arranger;
                    }

                    shared.pending_switch_time.reset();
                    shared.pending_switch_target.reset();
                }
            }

            // 3. Rendu tick-par-tick de l'arrangeur (remplace l'ancien modele
            // "calculer le motif entier a la limite de mesure suivante",
            // voir decisions.md pour l'integration de cadenza_core/
            // style_orchestrator). L'accord courant est deja pousse a
            // l'orchestrateur a l'etape 1 ci-dessus (a chaque tour) -- ici
            // on avance juste son horloge du nombre de ticks reellement
            // ecoules, ce qui suffit a declencher notes de motif,
            // transitions de section et re-harmonisation immediate des
            // notes tenues (voir StyleOrchestrator::tick).
            PlaybackMode mode_snapshot;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                mode_snapshot = shared.mode;
            }

            if (mode_snapshot == PlaybackMode::Arranger) {
                std::lock_guard<std::mutex> lock(shared.mutex);
                // Meme garde que l'ancien code : une bascule a pu survenir
                // entre le snapshot ci-dessus et ici.
                if (shared.mode == PlaybackMode::Arranger) {
                    const double tempo_bpm = shared.arranger_tempo_bpm;
                    const double elapsed_ms =
                        std::chrono::duration<double, std::milli>(now - last_tick_time).count();
                    last_tick_time = now;

                    const double ticks_per_ms = (shared.style->ticksPerBeat * tempo_bpm) / 60000.0;
                    tick_accumulator += elapsed_ms * ticks_per_ms;
                    const int whole_ticks = static_cast<int>(tick_accumulator);
                    tick_accumulator -= whole_ticks;

                    if (whole_ticks > 0) shared.orchestrator->tick(whole_ticks);
                    status_sender.send_tempo(tempo_bpm);
                }
            } else if (mode_snapshot == PlaybackMode::Metronome) {
                // Le potentiomètre MASTER (ARRANGER-VOLUME, dashboard) ne
                // pilotait jusqu'ici que le volume maître de l'arrangeur
                // (StyleOrchestrator::master_volume_, PatternSequencer::
                // master_volume_ avant l'integration de cadenza_core),
                // lequel n'affecte QUE les pistes de l'arrangeur (basse/
                // batterie/piano/guitare/cordes). Le métronome est une classe
                // volontairement indépendante (voir metronome.hpp : "cette
                // classe ne connaît rien de style_orchestrator/l'ancien
                // transport_fsm/pattern_sequencer"),
                // ses clics étaient donc envoyés à vélocité FIXE
                // (Metronome::kAccentNote/kRegularNote), insensibles à ce
                // potentiomètre -- même au maximum, le métronome restait à
                // son volume de base (bug rapporté). On applique ici le même
                // master_volume, sans que Metronome lui-même n'ait besoin
                // d'en savoir quoi que ce soit (l'indépendance architecturale
                // de la classe reste intacte, c'est l'orchestrateur qui
                // combine les deux) -- clampé à [1,127] pour ne jamais
                // produire un Note On de vélocité 0 (silencieux/ambigu avec
                // un Note Off en MIDI).
                double master_volume;
                {
                    std::lock_guard<std::mutex> lock(shared.mutex);
                    master_volume = shared.orchestrator->master_volume();
                }
                for (auto click : metronome_engine.tick(now)) {
                    if (click.is_note_on) {
                        click.velocity = static_cast<std::uint8_t>(std::clamp(
                            static_cast<int>(std::lround(click.velocity * master_volume)), 1, 127));
                    }
                    port.send_output(click);
                }
            } else {
                // Idle (ou Arranger juste quitte sur cette meme iteration,
                // voir mode_snapshot potentiellement perime) : garde
                // l'horloge de ticks synchronisee sur le temps reel plutot
                // que de la laisser deriver -- sinon un long passage hors
                // Arranger produirait un enorme bond de ticks (rattrapage
                // brutal, motif entier joue d'un coup) au prochain retour
                // en mode Arranger.
                last_tick_time = now;
                tick_accumulator = 0.0;
            }

            // 4. Suivi du temps courant dans la mesure (pilote les 4 LEDs du
            // dashboard) -- même calcul pour les deux modes (voir
            // metronome::current_beat_index), n'envoie que si ça change.
            // Relit shared.mode a neuf (pas mode_snapshot, capture avant
            // l'etape 3 -- qui peut avoir bascule le mode a Idle dans la
            // meme iteration, ex. fin d'Ending) : sinon cette etape agirait
            // sur un mode perime et enverrait un vrai temps juste apres
            // l'extinction demandee ci-dessus, l'ecrasant silencieusement.
            PlaybackMode mode_for_beat;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                mode_for_beat = shared.mode;
            }

            if (mode_for_beat == PlaybackMode::Arranger) {
                // Deduit directement de la position en ticks de
                // l'orchestrateur (voir StyleOrchestrator::current_beat_in_bar)
                // -- plus precis que l'ancien calcul par reference temps
                // reel (metronome::current_beat_index), puisque c'est
                // exactement la meme position que celle utilisee pour le
                // tir des notes, jamais de risque de derive entre les deux.
                int beat;
                {
                    std::lock_guard<std::mutex> lock(shared.mutex);
                    beat = shared.orchestrator->current_beat_in_bar();
                }
                if (beat != last_reported_beat) {
                    status_sender.send_current_beat(beat);
                    last_reported_beat = beat;
                }
            } else if (mode_for_beat == PlaybackMode::Metronome) {
                const int beat = metronome::current_beat_index(
                    metronome_engine.bar_reference_time(), metronome_engine.tempo_bpm(),
                    metronome::beats_per_bar(metronome_engine.meter()), now);
                if (beat != last_reported_beat) {
                    status_sender.send_current_beat(beat);
                    last_reported_beat = beat;
                }
            } else if (last_reported_beat != -1) {
                // Idle : eteint les 4 LEDs de battement, une seule fois
                // (jusqu'au prochain vrai demarrage qui remettra a jour
                // last_reported_beat avec un temps reel).
                status_sender.send_current_beat(-1);
                last_reported_beat = -1;
            }

            // Note : plus d'étape "émission des Note On/Off en attente" ici
            // -- StyleOrchestrator::tick() (étape 3) envoie déjà chaque
            // événement directement via le MidiPort au moment où il est dû,
            // pas de file d'attente séparée à vider (contrairement à
            // l'ancien RealtimeNoteScheduler).

            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }

        std::cout << "\nArrêt demandé, extinction des notes actives...\n";
        shared.orchestrator->all_notes_off();
        if (auto off = metronome_engine.stop()) port.send_output(*off);

    } catch (const std::exception& e) {
        std::cerr << "Erreur fatale: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
