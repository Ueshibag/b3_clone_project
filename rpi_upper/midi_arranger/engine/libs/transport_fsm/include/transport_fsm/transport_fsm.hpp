#pragma once
#include <map>
#include <optional>
#include <string>

#include "style_library/style.hpp"

namespace arranger::transport_fsm {

enum class TransportState { Stopped, Intro, Main, Fill, Break, Ending };

// Décide, à chaque fin de pattern (pas en plein milieu), quel pattern jouer
// ensuite selon les commandes reçues (start/stop/fill/break) -- voir
// docs/specs/spec_bibliotheque_styles.md. Ne fait ni rendu audio ni gestion
// du temps réel : c'est PatternSequencer qui joue effectivement le pattern
// choisi ici, et l'appelant (engine/app) qui sait quand un cycle se termine.
//
// Principe : "Stop" gagne toujours à la prochaine occasion, même en plein
// intro/fill/break -- on ne force jamais un détour par le corps du morceau
// juste pour honorer une demande d'arrêt, c'est le comportement réaliste
// attendu d'un arrangeur.
//
// Intro et Ending peuvent avoir plusieurs variantes (ex. "Intro A" courte,
// "Intro B/C" plus élaborées) -- contrairement au corps du morceau (Main),
// où l'on fait tourner automatiquement les variantes pour un usage mains
// libres, Intro/Ending sont typiquement un choix délibéré de l'utilisateur
// au moment de démarrer/arrêter (comme sur un vrai clavier arrangeur) :
// request_start()/request_stop() acceptent donc un index de variante
// optionnel. Sans index fourni, on retombe sur la rotation automatique
// habituelle. Le dashboard peut interroger intro_variant_count() /
// ending_variant_count() pour savoir combien de boutons afficher.
//
// Fill/Break restent volontairement en rotation automatique uniquement :
// sur un clavier arrangeur réel, chaque fill est associé contextuellement à
// la variante Main en cours, ce n'est pas un choix libre de l'utilisateur
// comme Intro/Ending.
//
// Portée actuelle : ne résout pas HarmonicRole::ChromaticApproach (voir
// voicing_engine/pattern_sequencer). Le résoudre correctement demanderait de
// connaître l'accord du cycle SUIVANT avant la fin du cycle courant, ce qui
// suppose un mécanisme de pré-lecture/anticipation non conçu ici -- à
// traiter comme un incrément futur dédié plutôt qu'une solution partielle.
class TransportFSM {
public:
    explicit TransportFSM(const style_library::Style& style);

    // Commandes utilisateur (typiquement déclenchées depuis le dashboard via
    // OSC). N'ont d'effet qu'au prochain appel à advance_to_next_pattern() --
    // jamais en plein milieu d'un pattern en cours. Un pattern "main" peut
    // représenter PLUSIEURS mesures (ex. 4, 8, voire 12 pour un style blues
    // 12 mesures -- voir rpi_upper/midi_arranger/styles/*/patterns/*.mid) :
    // STOP/FILL/BREAK n'interrompent donc jamais un pattern en cours de
    // route, même long -- choix délibéré, pas une limitation à corriger
    // (couper en plein milieu casserait la ligne de basse/batterie en
    // cours). Décision confirmée explicitement suite à un signalement
    // utilisateur sur STOP qui "laissait jouer plusieurs mesures".
    //
    // `intro_variant`/`ending_variant` : index dans style.sections["intro"]
    // ou ["ending"] (0-based). std::nullopt = rotation automatique habituelle.
    // Lève std::out_of_range si l'index dépasse le nombre de variantes
    // disponibles (y compris si la section n'existe pas du tout, count()==0)
    // -- validé immédiatement, que la commande soit honorée tout de suite ou non.
    void request_start(std::optional<std::size_t> intro_variant = std::nullopt);
    void request_stop(std::optional<std::size_t> ending_variant = std::nullopt);
    void request_fill();   // n'a d'effet que si l'on est en train de jouer le corps (Main)
    void request_break();  // idem

    [[nodiscard]] TransportState state() const { return state_; }
    [[nodiscard]] bool is_stopped() const { return state_ == TransportState::Stopped; }

    // Nombre de variantes d'intro/ending réellement définies dans le style
    // chargé -- 0 si la section est absente. Sert au dashboard à afficher
    // dynamiquement le bon nombre de boutons ("Intro 1", "Intro 2"...).
    [[nodiscard]] std::size_t intro_variant_count() const;
    [[nodiscard]] std::size_t ending_variant_count() const;

    // À appeler quand le pattern actuellement en cours de lecture arrive à sa
    // fin : décide et renvoie l'id du pattern à jouer pour le prochain cycle,
    // en tenant compte des commandes reçues depuis le dernier appel. Chaîne
    // vide si le transport reste à l'arrêt (rien à jouer).
    [[nodiscard]] std::string advance_to_next_pattern();

private:
    const style_library::Style& style_;
    TransportState state_ = TransportState::Stopped;

    bool start_requested_ = false;
    bool stop_requested_ = false;
    bool fill_requested_ = false;
    bool break_requested_ = false;
    std::optional<std::size_t> pending_intro_variant_;
    std::optional<std::size_t> pending_ending_variant_;

    std::map<std::string, std::size_t> variant_index_;  // rotation par section

    // Dernier pattern "main" réellement joué (persiste durant Fill/Break,
    // qui reviennent tous deux à Main -- une demande de stop honorée
    // pendant un Fill doit quand même pouvoir utiliser la fin dédiée de la
    // variante main en cours, voir Style::tag_endings). Vide tant qu'aucun
    // main n'a encore joué (ex. stop pendant l'intro).
    std::string current_main_pattern_;

    [[nodiscard]] bool has_section(const std::string& section_name) const;
    [[nodiscard]] std::size_t section_variant_count(const std::string& section_name) const;
    [[nodiscard]] std::string pick_variant(const std::string& section_name);

    // Comme pick_variant("main"), mais mémorise aussi le choix dans
    // current_main_pattern_ -- point de passage unique pour tous les
    // retours vers Main, afin que try_consume_stop() sache toujours quelle
    // variante vient d'être jouée.
    [[nodiscard]] std::string pick_main();

    // Si un stop est en attente : consomme la demande, transitionne vers
    // Ending (variante explicite ou rotation) ou Stopped si pas de section
    // ending, et renvoie l'id de pattern à utiliser (ou "" si Stopped direct).
    // std::nullopt si aucun stop n'était en attente -- l'appelant poursuit
    // alors sa logique normale pour l'état courant.
    [[nodiscard]] std::optional<std::string> try_consume_stop();
};

}  // namespace arranger::transport_fsm
