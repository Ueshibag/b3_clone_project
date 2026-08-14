// Point d'entrée du moteur d'arrangeur (tourne sur RPi5 #1, à côté de
// setBfree). Assemble les modules de engine/libs/ en une boucle temps réel
// unique :
//
//   MIDI in (clavier inférieur) --> chord_detector
//                                        |
//   OSC in (dashboard) --> [état partagé, protégé par mutex]
//                                        |
//              transport_fsm --> pattern_sequencer --> humanize_engine
//                                        |         (mutuellement exclusif)
//                                        |                    |
//                                        +------> audio_bridge <---- metronome
//                                                       |
//                                                   MIDI out
//
// Arrangeur et métronome sont mutuellement exclusifs (voir docs/specs/) :
// démarrer l'un coupe l'autre net (pas d'ending gracieux), à la prochaine
// mesure, au même tempo -- voir la logique de bascule dans la boucle
// principale.
//
// Changement de style à chaud (SelectStyleCommand) : style/sequencer/
// transport sont détenus par des unique_ptr, reconstruits ensemble et
// échangés atomiquement sous shared.mutex -- jamais mutés en place, pour
// éviter toute référence pendante. La boucle temps réel tient ce même
// mutex chaque fois qu'elle déréférence ces pointeurs (pas seulement pour
// les champs de SharedState), afin qu'aucune des deux threads ne puisse
// lire un objet en cours de remplacement par l'autre.
//
// Simplification assumée, préexistante à cet incrément : `scheduler` et
// `port` eux-mêmes ne sont pas protégés par ce mutex (appelés depuis les
// deux threads sans verrou dédié) -- à durcir si ça devient un problème
// observable, hors périmètre de cet incrément.
//
// Usage :
//   arranger_engine --style <dossier_style> --upper-channel <canal> [--osc-port 9000]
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

#include "audio_bridge/instrument_setup.hpp"
#include "audio_bridge/realtime_note_scheduler.hpp"
#include "chord_detector/chord_analyzer.hpp"
#include "chord_detector/dual_keyboard.hpp"
#include "chord_detector/note_hold_tracker.hpp"
#include "humanize_engine/humanize_engine.hpp"
#include "metronome/bar_timing.hpp"
#include "metronome/metronome.hpp"
#include "midi_io/alsa_sequencer_port.hpp"
#include "midi_io/input_dispatch.hpp"
#include "osc_control/osc_server.hpp"
#include "osc_control/osc_status_sender.hpp"
#include "pattern_sequencer/pattern_sequencer.hpp"
#include "style_library/style_loader.hpp"
#include "transport_fsm/transport_fsm.hpp"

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

// Extrait le nombre de temps par mesure depuis "4/4", "3/4"... (le
// numérateur seul nous intéresse ici, pas la valeur de la noire).
int beats_from_time_signature(const std::string& time_signature) {
    auto slash = time_signature.find('/');
    if (slash == std::string::npos) return 4;  // repli raisonnable
    try {
        return std::stoi(time_signature.substr(0, slash));
    } catch (const std::exception&) {
        return 4;
    }
}

enum class PlaybackMode { Idle, Arranger, Metronome };

// État partagé entre le thread OSC (liblo) et la boucle temps réel
// principale -- protégé par un mutex, volontairement simple (pas de
// structure lock-free) car les commandes utilisateur sont rares comparées
// au taux de rafraîchissement de la boucle temps réel.
//
// style/sequencer/transport vivent ici (pas en variables locales de main())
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

    // Référence temporelle nécessaire pour calculer le prochain début de
    // mesure de l'arrangeur (mis à jour à chaque rendu de pattern).
    Clock::time_point current_pattern_loop_start;

    std::unique_ptr<style_library::Style> style;
    std::unique_ptr<pattern_sequencer::PatternSequencer> sequencer;
    std::unique_ptr<transport_fsm::TransportFSM> transport;
};

}  // namespace

int main(int argc, char** argv) {
    Config config;
    try {
        config = parse_args(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "Erreur: " << e.what() << "\n";
        std::cerr << "Usage: arranger_engine --style <dossier> --upper-channel <canal> "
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
        shared.style = std::make_unique<style_library::Style>(
            style_library::StyleLoader::load_from_directory(config.style_dir));
        std::cout << "Style chargé: " << shared.style->name << " (" << shared.style->id << ")\n";
        shared.arranger_tempo_bpm = shared.style->tempo_range.default_bpm;

        // --- MIDI temps réel (nécessite un vrai sous-système ALSA -- voir
        // AlsaSequencerPort pour la stratégie de validation manuelle).
        midi_io::AlsaSequencerPort port("arranger_engine");

        // Deux trackers independants : les accords peuvent apparaitre sur
        // l'un OU l'autre clavier selon la partition (main gauche en
        // accords/main droite en melodie, ou l'inverse avec basse a gauche)
        // -- voir chord_detector::reconcile_chord pour la conciliation.
        chord_detector::NoteHoldTracker lower_chord_tracker(
            chord_detector::ChordAnalyzer(chord_detector::ChordTemplateLibrary::built_in_default()));
        chord_detector::NoteHoldTracker upper_chord_tracker(
            chord_detector::ChordAnalyzer(chord_detector::ChordTemplateLibrary::built_in_default()));

        shared.sequencer = std::make_unique<pattern_sequencer::PatternSequencer>(*shared.style);
        shared.transport = std::make_unique<transport_fsm::TransportFSM>(*shared.style);
        humanize_engine::HumanizeEngine humanizer;
        audio_bridge::RealtimeNoteScheduler scheduler(port);
        metronome::Metronome metronome_engine(metronome::Metronome::kDefaultTempoBpm,
                                               config.metronome_accent_note, config.metronome_regular_note);
        osc_control::OscStatusSender status_sender(config.status_host, config.status_port);

        audio_bridge::configure_instruments(*shared.style, port);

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
                                shared.transport->request_start();
                                shared.mode = PlaybackMode::Arranger;
                            }
                            // Déjà en mode Arranger : rien à faire (StartCommand est déjà
                            // un no-op dans transport_fsm si on joue déjà).
                        } else if constexpr (std::is_same_v<T, osc_control::StopCommand>) {
                            shared.transport->request_stop();  // arrêt gracieux normal (ending), inchangé
                        } else if constexpr (std::is_same_v<T, osc_control::FillCommand>) {
                            shared.transport->request_fill();
                        } else if constexpr (std::is_same_v<T, osc_control::BreakCommand>) {
                            shared.transport->request_break();
                        } else if constexpr (std::is_same_v<T, osc_control::SetTempoCommand>) {
                            shared.arranger_tempo_bpm = cmd.bpm;
                        } else if constexpr (std::is_same_v<T, osc_control::ToggleInstrumentCommand>) {
                            shared.sequencer->set_instrument_enabled(cmd.instrument_name, cmd.enabled);
                        } else if constexpr (std::is_same_v<T, osc_control::SetInstrumentVolumeCommand>) {
                            shared.sequencer->set_instrument_volume(cmd.instrument_name, cmd.volume);
                        } else if constexpr (std::is_same_v<T, osc_control::SetMasterVolumeCommand>) {
                            shared.sequencer->set_master_volume(cmd.volume);
                        } else if constexpr (std::is_same_v<T, osc_control::SetChordSustainCommand>) {
                            lower_chord_tracker.set_sustain_mode(cmd.enabled);
                            upper_chord_tracker.set_sustain_mode(cmd.enabled);
                        } else if constexpr (std::is_same_v<T, osc_control::SelectStyleCommand>) {
                            if (cmd.style_id == shared.style->id) {
                                std::cout << "Style déjà actif: " << cmd.style_id << " (rien à faire)\n";
                            } else {
                                try {
                                    const std::filesystem::path new_style_path = styles_root / cmd.style_id;
                                    auto new_style = std::make_unique<style_library::Style>(
                                        style_library::StyleLoader::load_from_directory(new_style_path.string()));
                                    auto new_sequencer = std::make_unique<pattern_sequencer::PatternSequencer>(*new_style);
                                    auto new_transport = std::make_unique<transport_fsm::TransportFSM>(*new_style);

                                    // Coupe net l'arrangeur en cours si actif -- continuer a
                                    // jouer l'ancien style avec le nouveau sequencer n'aurait
                                    // pas de sens. Le metronome, lui, n'est pas concerne par
                                    // un changement de style : on ne le touche pas.
                                    if (shared.mode == PlaybackMode::Arranger) {
                                        scheduler.all_notes_off();
                                        shared.mode = PlaybackMode::Idle;
                                    }

                                    shared.style = std::move(new_style);
                                    shared.sequencer = std::move(new_sequencer);
                                    shared.transport = std::move(new_transport);
                                    shared.arranger_tempo_bpm = shared.style->tempo_range.default_bpm;

                                    audio_bridge::configure_instruments(*shared.style, port);

                                    std::cout << "Style changé à chaud: " << shared.style->name
                                              << " (" << shared.style->id << ")\n";
                                } catch (const std::exception& e) {
                                    std::cerr << "Échec du changement de style vers \"" << cmd.style_id
                                              << "\": " << e.what() << " -- style précédent conservé.\n";
                                }
                            }
                        } else if constexpr (std::is_same_v<T, osc_control::MetronomeStartCommand>) {
                            if (shared.mode == PlaybackMode::Arranger) {
                                const int beats_per_bar = beats_from_time_signature(shared.style->time_signature);
                                auto boundary = metronome::next_bar_boundary(
                                    shared.current_pattern_loop_start, shared.arranger_tempo_bpm,
                                    beats_per_bar, Clock::now());
                                shared.pending_switch_time = boundary;
                                shared.pending_switch_target = PlaybackMode::Metronome;
                                shared.pending_switch_tempo = shared.arranger_tempo_bpm;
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

        Clock::time_point next_loop_boundary = Clock::now();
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
            }

            // 2. Bascule différée arrangeur<->métronome, si son heure est arrivée.
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                if (shared.pending_switch_time && now >= *shared.pending_switch_time) {
                    if (shared.mode == PlaybackMode::Arranger) {
                        // Coupe net (pas d'ending) et annule tout ce qui restait en
                        // file pour l'arrangeur -- voir RealtimeNoteScheduler::all_notes_off.
                        scheduler.all_notes_off();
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
                        shared.transport->request_start();
                        shared.mode = PlaybackMode::Arranger;
                        next_loop_boundary = *shared.pending_switch_time;  // rendu immédiat au prochain tour
                    }

                    shared.pending_switch_time.reset();
                    shared.pending_switch_target.reset();
                }
            }

            // 3. Logique propre au mode actif -- tout le pipeline de rendu
            // (pattern_id jusqu'a l'enqueue) reste sous verrou : style/
            // sequencer/transport peuvent etre remplaces par le thread OSC
            // (SelectStyleCommand) a tout instant, il ne faut jamais les
            // dereferencer hors verrou.
            PlaybackMode mode_snapshot;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                mode_snapshot = shared.mode;
            }

            if (mode_snapshot == PlaybackMode::Arranger && now >= next_loop_boundary) {
                std::lock_guard<std::mutex> lock(shared.mutex);
                // Une bascule a pu survenir entre le snapshot ci-dessus et
                // ici (rare vu la frequence de boucle) -- on ne re-agit que
                // si on est toujours effectivement en mode Arranger.
                if (shared.mode == PlaybackMode::Arranger) {
                    const std::string pattern_id = shared.transport->advance_to_next_pattern();
                    const double tempo_bpm = shared.arranger_tempo_bpm;

                    if (!pattern_id.empty()) {
                        const style_library::Pattern& pattern = shared.style->pattern(pattern_id);
                        auto combined = chord_detector::reconcile_chord(
                            lower_chord_tracker.current_chord(), lower_chord_tracker.is_chord_held(),
                            lower_chord_tracker.last_confirmed_at(),
                            upper_chord_tracker.current_chord(), upper_chord_tracker.is_chord_held(),
                            upper_chord_tracker.last_confirmed_at());
                        const chord_detector::Chord chord = combined.chord.value_or(default_chord);
                        const bool chord_held = combined.held;

                        auto rendered = shared.sequencer->render(pattern_id, tempo_bpm, chord, chord_held);

                        std::map<std::string, style_library::HumanizeParams> humanize_params;
                        for (const auto& track : pattern.tracks) {
                            humanize_params[track.instrument_name] = track.roles.humanize;
                        }
                        auto humanized = humanizer.humanize(rendered, humanize_params);

                        scheduler.enqueue_render(humanized, now);
                        shared.current_pattern_loop_start = now;

                        status_sender.send_transport_state(pattern_id);
                        status_sender.send_tempo(tempo_bpm);

                        const double ms_per_tick = 60000.0 / tempo_bpm / pattern.ticks_per_quarter_note;
                        next_loop_boundary =
                            now + std::chrono::duration_cast<Clock::duration>(
                                      std::chrono::duration<double, std::milli>(pattern.length_ticks * ms_per_tick));
                    } else {
                        // Plus rien a jouer (Ending termine) -- repasser a Idle,
                        // sinon l'etape 4 ci-dessous continuerait a calculer un
                        // temps courant a partir d'une reference figee, qui
                        // boucle indefiniment par calcul modulo (LEDs de battement
                        // qui ne s'arretent jamais cote dashboard).
                        if (shared.transport->is_stopped()) {
                            status_sender.send_transport_state("");  // eteint l'afficheur de section cote dashboard
                            shared.mode = PlaybackMode::Idle;
                        }
                        next_loop_boundary = now + std::chrono::milliseconds(50);
                    }
                }
            } else if (mode_snapshot == PlaybackMode::Metronome) {
                // Le potentiomètre MASTER (ARRANGER-VOLUME, dashboard) ne
                // pilotait jusqu'ici que PatternSequencer::master_volume_,
                // lequel n'affecte QUE les pistes de l'arrangeur (basse/
                // batterie/piano/guitare/cordes) -- voir
                // PatternSequencer::render(). Le métronome est une classe
                // volontairement indépendante (voir metronome.hpp : "cette
                // classe ne connaît rien de transport_fsm/pattern_sequencer"),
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
                    master_volume = shared.sequencer->master_volume();
                }
                for (auto click : metronome_engine.tick(now)) {
                    if (click.is_note_on) {
                        click.velocity = static_cast<std::uint8_t>(std::clamp(
                            static_cast<int>(std::lround(click.velocity * master_volume)), 1, 127));
                    }
                    port.send_output(click);
                }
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
                Clock::time_point loop_start;
                double tempo_bpm;
                int beats_per_bar;
                {
                    std::lock_guard<std::mutex> lock(shared.mutex);
                    loop_start = shared.current_pattern_loop_start;
                    tempo_bpm = shared.arranger_tempo_bpm;
                    beats_per_bar = beats_from_time_signature(shared.style->time_signature);
                }
                const int beat = metronome::current_beat_index(loop_start, tempo_bpm, beats_per_bar, now);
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

            // 5. Émission des Note On/Off dont l'heure est arrivée (arrangeur).
            scheduler.tick(now);

            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }

        std::cout << "\nArrêt demandé, extinction des notes actives...\n";
        scheduler.all_notes_off();
        if (auto off = metronome_engine.stop()) port.send_output(*off);

    } catch (const std::exception& e) {
        std::cerr << "Erreur fatale: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
