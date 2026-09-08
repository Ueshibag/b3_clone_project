#include "osc_control/osc_command.hpp"

namespace arranger::osc_control {

namespace {

std::optional<double> as_double(const OscArgument& arg) {
    if (const auto* d = std::get_if<double>(&arg.value)) return *d;
    return std::nullopt;
}

std::optional<std::string> as_string(const OscArgument& arg) {
    if (const auto* s = std::get_if<std::string>(&arg.value)) return *s;
    return std::nullopt;
}

}  // namespace

std::optional<OscCommand> parse_osc_message(const std::string& address,
                                             const std::vector<OscArgument>& args) {
    if (address == "/arrangeur/start" && args.empty()) return StartCommand{};
    if (address == "/arrangeur/stop" && args.empty()) return StopCommand{};
    if (address == "/arrangeur/fill" && args.empty()) return FillCommand{};
    if (address == "/arrangeur/break" && args.empty()) return BreakCommand{};

    if (address == "/arrangeur/tempo" && args.size() == 1) {
        if (auto bpm = as_double(args[0])) return SetTempoCommand{*bpm};
        return std::nullopt;
    }

    if (address == "/arrangeur/style/select" && args.size() == 1) {
        if (auto id = as_string(args[0])) return SelectStyleCommand{*id};
        return std::nullopt;
    }

    if (address == "/arrangeur/instrument/toggle" && args.size() == 2) {
        auto name = as_string(args[0]);
        auto enabled = as_double(args[1]);
        if (name && enabled) return ToggleInstrumentCommand{*name, *enabled != 0.0};
        return std::nullopt;
    }

    if (address == "/arrangeur/instrument/volume" && args.size() == 2) {
        auto name = as_string(args[0]);
        auto volume = as_double(args[1]);
        if (name && volume && *volume >= 0.0) return SetInstrumentVolumeCommand{*name, *volume};
        return std::nullopt;
    }

    if (address == "/arrangeur/master_volume" && args.size() == 1) {
        auto volume = as_double(args[0]);
        if (volume && *volume >= 0.0) return SetMasterVolumeCommand{*volume};
        return std::nullopt;
    }

    if (address == "/arrangeur/chord_sustain" && args.size() == 1) {
        if (auto enabled = as_double(args[0])) return SetChordSustainCommand{*enabled != 0.0};
        return std::nullopt;
    }

    if (address == "/arrangeur/metronome/start" && args.empty()) return MetronomeStartCommand{};
    if (address == "/arrangeur/metronome/stop" && args.empty()) return MetronomeStopCommand{};

    if (address == "/arrangeur/metronome/tempo" && args.size() == 1) {
        if (auto bpm = as_double(args[0])) return SetMetronomeTempoCommand{*bpm};
        return std::nullopt;
    }

    if (address == "/arrangeur/metronome/meter" && args.size() == 1) {
        if (auto beats = as_double(args[0])) {
            const int b = static_cast<int>(*beats);
            if (b == 3 || b == 4) return SetMetronomeMeterCommand{b};
        }
        return std::nullopt;
    }

    if (address == "/arrangeur/select_intro" && args.size() == 1) {
        if (auto letter = as_string(args[0])) return SelectIntroCommand{*letter};
        return std::nullopt;
    }

    if (address == "/arrangeur/select_main" && args.size() == 1) {
        if (auto letter = as_string(args[0])) return SelectMainCommand{*letter};
        return std::nullopt;
    }

    if (address == "/arrangeur/select_ending" && args.size() == 1) {
        if (auto letter = as_string(args[0])) return SelectEndingCommand{*letter};
        return std::nullopt;
    }

    return std::nullopt;  // adresse inconnue : ignorée silencieusement, voir header
}

}  // namespace arranger::osc_control
