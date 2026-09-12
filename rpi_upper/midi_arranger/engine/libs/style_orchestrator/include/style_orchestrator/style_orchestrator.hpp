#pragma once
// style_orchestrator.hpp
//
// Notre propre orchestrateur temps réel, jouant un cadenza::arranger::Style
// (voir third_party/cadenza_core) via notre propre midi_io::MidiPort --
// remplace transport_fsm + pattern_sequencer + humanize_engine +
// audio_bridge::RealtimeNoteScheduler (voir decisions.md pour le choix
// d'integrer cadenza_core, et pourquoi ce remplacement va plus loin qu'un
// simple ajout de bibliotheque).
//
// Reproduit fidelement l'algorithme de cadenza::arranger::StyleEngine (voir
// third_party/cadenza_core/Source/Arranger/StyleEngine.cpp/.h, NON
// vendorise ici -- couple a leur propre AudioEngine/JUCE, pas portable tel
// quel, voir README de cadenza_core) mais SANS ses mecanismes de
// thread-safety internes (files atomiques, verrous non-bloquants
// try_to_lock) : ce projet utilise un modele plus simple -- un seul mutex
// partage (voir main.cpp, `shared.mutex`), deja tenu par l'appelant a
// chaque fois qu'il touche a transport_fsm/pattern_sequencer aujourd'hui.
// Cette classe suit la meme convention : AUCUNE methode ici n'est
// thread-safe par elle-meme, l'appelant doit tenir son propre mutex autour
// de tout appel (y compris tick()), exactement comme pour l'ancien
// pattern_sequencer/transport_fsm qu'elle remplace.
//
// Musicalite : c'est ICI, dans tick(), que vit le comportement que
// StyleEngine apporte et que notre ancien pattern_sequencer n'avait pas --
// re-harmonisation IMMEDIATE des notes tenues des que l'accord change en
// cours de motif (pas seulement au prochain motif), en respectant la regle
// de rearticulation Yamaha (Stop/PitchShift/PitchShiftToRoot/Retrigger/
// RetriggerToRoot) propre a chaque partie -- voir revoice_active_notes().

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Arranger/Style.h"
#include "Arranger/PatternTransposer.h"
#include "midi_io/midi_port.hpp"

namespace arranger::style_orchestrator {

class StyleOrchestrator {
public:
    explicit StyleOrchestrator(midi_io::MidiPort& port);

    // Remplace le style courant. Envoie le Program Change/Bank Select/etc.
    // de chaque partie de la section de depart (voir apply_section_channel_setup),
    // coupe toute note active, reinitialise la position dans la section.
    void set_style(std::shared_ptr<const cadenza::arranger::Style> style);

    // Changement de section IMMEDIAT (pas d'attente de fin de mesure) --
    // reserve a un changement de style ou un arret/redemarrage complet,
    // jamais pendant une lecture en cours (voir request_section pour ca).
    void set_section(const std::string& name, bool once = false,
                     const std::string& return_to = "");

    // Change de section au PROCHAIN changement de mesure (musicalement
    // correct pendant la lecture -- un FILL ou un changement de MAIN ne
    // doit jamais couper une mesure en cours). `once=true` + `return_to`
    // non vide : joue cette section une fois puis revient automatiquement
    // (fills/intro/ending) -- meme semantique que l'ancien
    // transport_fsm::request_one_shot.
    //
    // Si un one-shot est DEJA en train de jouer (current_once_), cette
    // requete est MISE EN FILE plutot qu'appliquee a la prochaine limite
    // de mesure -- elle n'est promue en pending_* qu'une fois ce one-shot
    // naturellement termine (voir decision utilisateur : un nouveau Fill
    // n'interrompt jamais un Fill en cours). Une seule requete en file a
    // la fois, la plus recente ecrase la precedente si l'utilisateur
    // enchaine plusieurs appuis avant que le premier Fill ne finisse.
    void request_section(const std::string& name, bool once = false,
                         const std::string& return_to = "");

    // Demande un arret net a la prochaine fin de mesure (pas immediat --
    // pour une transition musicalement propre, meme principe que
    // request_section). Meme mise en file que request_section() si un
    // one-shot est deja en train de jouer -- l'arret est repousse a sa
    // fin naturelle plutot que de le couper court.
    void request_stop_at_bar_boundary();

    // Annule une requete request_section/request_stop_at_bar_boundary en
    // attente (ex. l'utilisateur relache FILL avant la fin de la mesure).
    void cancel_section_request();

    [[nodiscard]] const std::string& current_section() const { return section_name_; }

    // Temps courant dans la mesure (0-indexe, 0 = premier temps) --
    // deduit directement de la position en ticks que tick() utilise deja
    // en interne pour le tir des notes, pas re-derive du temps reel comme
    // l'ancien metronome::current_beat_index(loop_start, tempo, ...) --
    // plus precis (aucun risque de derive entre affichage et lecture
    // reelle). -1 si aucun style/aucune mesure valide n'est chargee.
    [[nodiscard]] int current_beat_in_bar() const;

    // Nombre de ticks restants avant la prochaine limite de mesure (0 si
    // on est exactement dessus). Sert a calculer une bascule differee
    // synchronisee (ex. arrangeur -> metronome, voir main.cpp) sans avoir
    // besoin d'une reference "debut de boucle" en temps reel -- deduit
    // directement de la position en ticks, comme current_beat_in_bar().
    // 0 si aucun style/aucune mesure valide n'est chargee.
    [[nodiscard]] int ticks_until_next_bar() const;

    // Appele (synchronement, depuis tick()) quand une section change --
    // au demarrage, a une limite de mesure sur requete, ou au retour
    // automatique d'un one-shot. Voir main.cpp pour le branchement vers
    // osc_control::OscStatusSender::send_transport_state -- meme role que
    // l'ancien transport_fsm.
    void set_on_section_changed(std::function<void(const std::string&)> callback) {
        on_section_changed_ = std::move(callback);
    }

    // Appele (synchronement, depuis tick()) quand un arret a ete demande
    // (request_stop_at_bar_boundary(), ou fin d'un one-shot sans
    // return_to) ET que la limite de mesure a ete atteinte. N'arrete PAS
    // le tir de nouvelles notes de motif tout seul -- c'est a l'appelant
    // (main.cpp) de repasser en mode Idle sur ce signal, exactement comme
    // l'ancien `shared.transport->is_stopped()`. tick() cesse de tirer de
    // nouvelles notes des que ce callback a ete declenche, jusqu'au
    // prochain set_section/request_section (voir stopped()).
    void set_on_stop_requested(std::function<void()> callback) {
        on_stop_requested_ = std::move(callback);
    }

    // true entre le moment ou un arret a ete traite (voir
    // set_on_stop_requested) et le prochain set_section/request_section.
    [[nodiscard]] bool stopped() const { return stopped_; }

    // Met a jour l'accord courant. Si different du precedent, les notes
    // tenues eligibles sont re-harmonisees des le PROCHAIN tick() (pas
    // besoin d'attendre la fin du motif) -- voir docstring de la classe.
    void set_chord(const cadenza::midi::Chord& chord);

    // Reflete si un accord est actuellement tenu avec confiance au clavier
    // (voir chord_detector::reconcile_chord -- l'ancien pattern_sequencer
    // suspendait deja les pistes harmoniques tant qu'aucun accord n'etait
    // confiant, tout en laissant la batterie/le mouvement de racine de la
    // basse continuer). true par defaut : tant que main.cpp n'appelle pas
    // explicitement set_chord_held(false), tout se comporte comme avant.
    // Quand false : seules les notes de role Absolute ou ChordRoot
    // continuent a sonner -- tout ce qui a besoin de connaitre la
    // tierce/quinte/septieme/couleur de l'accord (non fiable sans accord
    // confiant) est suspendu, quel que soit l'instrument qui le porte
    // (pas une liste de noms d'instruments -- plus robuste).
    void set_chord_held(bool held) { chord_held_ = held; }
    [[nodiscard]] bool chord_held() const { return chord_held_; }

    void set_global_transpose(int semitones) { global_transpose_ = semitones; }
    void set_key_tonic(int pitch_class) { key_tonic_pc_ = pitch_class; }
    void set_humanize_amount(int amount_0_to_100);

    // Passe a actif/inactif. Le passage false -> true tire immediatement le
    // temps 1 de la section courante si ce n'est pas deja fait (ex. le
    // style/la section ont ete charges pendant que l'orchestrateur etait
    // desactive, voir set_style()/switch_to_section()) -- sans ca, le tout
    // premier temps apres un StartCommand serait perdu (le prochain tick()
    // ne visite que les ticks APRES la derniere position connue).
    void set_enabled(bool enabled);
    [[nodiscard]] bool enabled() const { return enabled_; }

    // Meme semantique que l'ancien pattern_sequencer::set_instrument_enabled/
    // set_instrument_volume/set_master_volume (voir sa docstring) --
    // instrument_name correspond a Part::name. volume/master_volume
    // multiplient la velocite AVANT l'humanisation (meme ordre que
    // l'ancien pipeline : pattern_sequencer::render() appliquait le volume
    // dans son rendu, humanize_engine::humanize() s'appliquait ensuite
    // en aval -- voir fire_pattern_notes_at_tick).
    void set_instrument_enabled(const std::string& instrument_name, bool enabled);
    [[nodiscard]] bool instrument_enabled(const std::string& instrument_name) const;
    void set_instrument_volume(const std::string& instrument_name, double volume);
    [[nodiscard]] double instrument_volume(const std::string& instrument_name) const;
    void set_master_volume(double volume);
    [[nodiscard]] double master_volume() const { return master_volume_; }

    // Coupe toute note active immediatement (Note Off), vide la file de
    // notes tenues. N'attend pas la fin de mesure -- pour un arret
    // d'urgence (bouton STOP), voir request_stop_at_bar_boundary() pour
    // l'equivalent musicalement propre.
    void all_notes_off();

    // Avance l'horloge interne de `ticks_advanced` ticks depuis le dernier
    // appel -- a appeler aussi souvent que possible depuis la boucle
    // temps reel de main.cpp (le pas exact n'importe pas, seule
    // l'accumulation compte : plusieurs ticks peuvent etre traites en un
    // seul appel si la boucle a ete retardee). Deroule dans l'ordre :
    //   1. vieillissement des notes actives, Note Off de celles expirees
    //   2. re-harmonisation immediate si l'accord a change depuis le
    //      dernier tick (voir set_chord)
    //   3. pour chaque tick reellement traverse : gestion de fin de
    //      mesure (changement de section en attente, retour de one-shot),
    //      puis notes de motif + automation dues a cet instant precis
    void tick(int ticks_advanced);

private:
    struct ActiveNote {
        std::uint8_t channel;
        std::uint8_t note;
        int ticks_remaining;
        std::uint8_t velocity;
        const cadenza::arranger::Part* part;
        const cadenza::arranger::PatternNote* src;
    };

    struct TimedPatternEvent {
        int tick;
        std::size_t sequence;
        std::size_t part_index;
        const cadenza::arranger::Part* part;
        const cadenza::arranger::PatternNote* note;
    };

    struct TimedAutomationEvent {
        int tick;
        std::size_t sequence;
        const cadenza::arranger::Part* part;
        const cadenza::arranger::AutomationEvent* event;
    };

    struct SectionPlaybackCache {
        const cadenza::arranger::Section* section = nullptr;
        std::vector<TimedPatternEvent> pattern_events;
        std::vector<TimedAutomationEvent> automation_events;
        int max_humanize_late_ticks = 0;
    };

    void apply_style_replacement(std::shared_ptr<const cadenza::arranger::Style> style);
    void switch_to_section(const std::string& name, bool once, const std::string& return_to);
    void select_section_cache(const cadenza::arranger::Section* section);
    void apply_section_channel_setup(const cadenza::arranger::Section& section);
    void reset_part_controllers();

    [[nodiscard]] bool handle_bar_boundary();
    void fire_pattern_notes_at_tick(int tick_in_section);
    void fire_automation_at_tick(int tick_in_section);
    void advance_active_notes(int ticks_advanced);
    void revoice_active_notes();

    static std::vector<SectionPlaybackCache> build_section_playback_caches(
        const cadenza::arranger::Style& style);

    cadenza::midi::Chord make_context_chord() const { return chord_; }
    cadenza::arranger::TransposeContext make_context() const;

    midi_io::MidiPort& port_;

    std::shared_ptr<const cadenza::arranger::Style> style_;
    std::vector<SectionPlaybackCache> section_caches_;
    const SectionPlaybackCache* current_section_cache_ = nullptr;

    std::string section_name_;
    int section_length_ticks_ = 0;
    int last_fired_tick_in_section_ = -1;
    int absolute_tick_ = 0;  // position interne, incrementee par tick() -- voir docstring de tick()

    bool current_once_ = false;
    std::string current_return_;
    int bars_until_return_ = 0;

    bool has_pending_ = false;
    std::string pending_section_;
    bool pending_once_ = false;
    std::string pending_return_;
    bool pending_stop_ = false;
    bool stopped_ = false;

    // File d'attente (UNE seule requete a la fois, la plus recente
    // l'emporte) pour toute requete recue PENDANT qu'un one-shot (Fill/
    // Intro/Ending) est deja en train de jouer (current_once_) -- voir
    // decision utilisateur : une nouvelle demande de section n'interrompt
    // jamais un one-shot en cours, elle attend sa fin naturelle. Sans
    // cette file, request_section() ecraserait pending_* directement, et
    // has_pending_ passe AVANT current_once_ dans handle_bar_boundary(),
    // ce qui aurait coupe le one-shot en cours a la toute prochaine limite
    // de mesure au lieu d'attendre son propre retour naturel.
    bool has_queued_ = false;
    std::string queued_section_;
    bool queued_once_ = false;
    std::string queued_return_;
    bool queued_stop_ = false;  // true : la requete en file est un arret, pas une section

    std::function<void(const std::string&)> on_section_changed_;
    std::function<void()> on_stop_requested_;

    cadenza::midi::Chord chord_;
    bool chord_dirty_ = false;

    int global_transpose_ = 0;
    int key_tonic_pc_ = 0;
    int humanize_amount_ = 0;
    bool enabled_ = true;
    int humanize_loop_counter_ = 0;

    std::unordered_map<std::string, bool> instrument_enabled_;
    std::unordered_map<std::string, double> instrument_volume_;
    double master_volume_ = 1.0;
    bool chord_held_ = true;

    std::vector<ActiveNote> active_;
};

}  // namespace arranger::style_orchestrator
