#pragma once
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace arranger::osc_control {

// --- Commandes typées, une par adresse OSC supportée -----------------------
// Voir docs/architecture/ : ces commandes sont envoyées par le dashboard
// PySide6 (RPi5 #2) vers le moteur (RPi5 #1) via OSC/UDP.

struct StartCommand {
    bool operator==(const StartCommand&) const = default;
};
struct StopCommand {
    bool operator==(const StopCommand&) const = default;
};
struct FillCommand {
    bool operator==(const FillCommand&) const = default;
};
struct BreakCommand {
    bool operator==(const BreakCommand&) const = default;
};
struct SetTempoCommand {
    double bpm;
    bool operator==(const SetTempoCommand&) const = default;
};
struct SelectStyleCommand {
    std::string style_id;
    bool operator==(const SelectStyleCommand&) const = default;
};
struct ToggleInstrumentCommand {
    std::string instrument_name;
    bool enabled;
    bool operator==(const ToggleInstrumentCommand&) const = default;
};
struct SetInstrumentVolumeCommand {
    std::string instrument_name;
    double volume;  // 1.0 = niveau d'origine ; voir PatternSequencer::set_instrument_volume
    bool operator==(const SetInstrumentVolumeCommand&) const = default;
};
struct SetMasterVolumeCommand {
    double volume;  // 1.0 = pas d'attenuation ; voir PatternSequencer::set_master_volume
    bool operator==(const SetMasterVolumeCommand&) const = default;
};
struct SetChordSustainCommand {
    bool enabled;
    bool operator==(const SetChordSustainCommand&) const = default;
};
struct MetronomeStartCommand {
    bool operator==(const MetronomeStartCommand&) const = default;
};
struct MetronomeStopCommand {
    bool operator==(const MetronomeStopCommand&) const = default;
};
struct SetMetronomeTempoCommand {
    double bpm;
    bool operator==(const SetMetronomeTempoCommand&) const = default;
};
struct SetMetronomeMeterCommand {
    int beats_per_bar;  // 3 ou 4
    bool operator==(const SetMetronomeMeterCommand&) const = default;
};
struct SelectIntroCommand {
    std::string letter;  // "A", "B", "C"... -- simple selection, ne joue rien
                          // tant que START n'a pas ete presse (voir main.cpp).
    bool operator==(const SelectIntroCommand&) const = default;
};
struct SelectMainCommand {
    std::string letter;  // "A" a "D" -- comportement contextuel cote main.cpp :
                          // simple selection avant START, sinon declenche un
                          // Fill (sur place ou de transition) puis bascule.
    bool operator==(const SelectMainCommand&) const = default;
};
struct SelectEndingCommand {
    std::string letter;  // "A", "B", "C"... -- simple selection, ne joue rien
                          // tant que STOP n'a pas ete presse (voir main.cpp).
    bool operator==(const SelectEndingCommand&) const = default;
};

using OscCommand = std::variant<StartCommand, StopCommand, FillCommand, BreakCommand,
                                 SetTempoCommand, SelectStyleCommand, ToggleInstrumentCommand,
                                 SetInstrumentVolumeCommand, SetMasterVolumeCommand, SetChordSustainCommand,
                                 MetronomeStartCommand, MetronomeStopCommand,
                                 SetMetronomeTempoCommand, SetMetronomeMeterCommand,
                                 SelectIntroCommand, SelectMainCommand, SelectEndingCommand>;

// Représentation simplifiée d'un argument OSC (nombre -> double, texte ->
// string), volontairement indépendante des types bruts de liblo pour que
// parse_osc_message reste une fonction pure testable sans réseau -- c'est
// OscServer qui fait la conversion depuis les types liblo réels.
struct OscArgument {
    std::variant<double, std::string> value;
};

// Adresses OSC reconnues :
//   /arrangeur/start                                    (aucun argument)
//   /arrangeur/stop                                      (aucun argument)
//   /arrangeur/fill                                       (aucun argument)
//   /arrangeur/break                                      (aucun argument)
//   /arrangeur/tempo                <float bpm>
//   /arrangeur/style/select         <string style_id>
//   /arrangeur/instrument/toggle    <string name> <bool/int/float enabled>
//   /arrangeur/instrument/volume    <string name> <float volume>       (1.0 = niveau d'origine)
//   /arrangeur/master_volume        <float volume>                    (1.0 = pas d'attenuation)
//   /arrangeur/chord_sustain        <bool/int/float enabled>
//   /arrangeur/metronome/start                                        (aucun argument)
//   /arrangeur/metronome/stop                                          (aucun argument)
//   /arrangeur/metronome/tempo      <float bpm>                       (borné [10,160])
//   /arrangeur/metronome/meter      <int/float beats_per_bar>         (3 ou 4)
//   /arrangeur/select_intro         <string letter>                   ("A", "B", "C"...)
//   /arrangeur/select_main          <string letter>                   ("A" a "D")
//   /arrangeur/select_ending        <string letter>                   ("A", "B", "C"...)
//
// Démarrer le métronome/l'arrangeur alors que l'autre joue déjà relève de
// l'orchestration temps réel (voir engine/app) : bascule au prochain début
// de mesure, au même tempo -- pas de ce module, qui ne fait que traduire les
// messages réseau en commandes typées.
//
// Politique délibérément différente du fail-fast utilisé ailleurs dans ce
// projet (ex. style_loader) : une commande réseau malformée ou une adresse
// inconnue est ignorée silencieusement (std::nullopt) plutôt que de lever
// une exception -- un arrangeur en plein concert ne doit jamais planter à
// cause d'un paquet UDP mal formé ou d'une version de dashboard légèrement
// différente.
[[nodiscard]] std::optional<OscCommand> parse_osc_message(const std::string& address,
                                                           const std::vector<OscArgument>& args);

}  // namespace arranger::osc_control
