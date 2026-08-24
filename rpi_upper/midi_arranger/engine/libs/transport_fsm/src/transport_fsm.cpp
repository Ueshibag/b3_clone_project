#include "transport_fsm/transport_fsm.hpp"

#include <stdexcept>

namespace arranger::transport_fsm {

TransportFSM::TransportFSM(const style_library::Style& style) : style_(style) {}

bool TransportFSM::has_section(const std::string& section_name) const {
    auto it = style_.sections.find(section_name);
    return it != style_.sections.end() && !it->second.empty();
}

std::size_t TransportFSM::section_variant_count(const std::string& section_name) const {
    auto it = style_.sections.find(section_name);
    return it == style_.sections.end() ? 0 : it->second.size();
}

std::size_t TransportFSM::intro_variant_count() const { return section_variant_count("intro"); }
std::size_t TransportFSM::ending_variant_count() const { return section_variant_count("ending"); }

std::string TransportFSM::pick_variant(const std::string& section_name) {
    const auto& ids = style_.sections.at(section_name);
    std::size_t& idx = variant_index_[section_name];
    const std::string& chosen = ids[idx % ids.size()];
    ++idx;
    return chosen;
}

std::string TransportFSM::pick_main() {
    current_main_pattern_ = pick_variant("main");
    return current_main_pattern_;
}

void TransportFSM::request_start(std::optional<std::size_t> intro_variant) {
    if (intro_variant.has_value()) {
        const std::size_t count = intro_variant_count();
        if (*intro_variant >= count) {
            throw std::out_of_range(
                "TransportFSM::request_start: intro_variant hors limites (" +
                std::to_string(*intro_variant) + " >= " + std::to_string(count) + " disponible(s))");
        }
    }
    // N'a de sens que si le transport est actuellement à l'arrêt.
    if (state_ == TransportState::Stopped) {
        start_requested_ = true;
        pending_intro_variant_ = intro_variant;
    }
}

void TransportFSM::request_stop(std::optional<std::size_t> ending_variant) {
    if (ending_variant.has_value()) {
        const std::size_t count = ending_variant_count();
        if (*ending_variant >= count) {
            throw std::out_of_range(
                "TransportFSM::request_stop: ending_variant hors limites (" +
                std::to_string(*ending_variant) + " >= " + std::to_string(count) + " disponible(s))");
        }
    }
    // Toujours honoré tant qu'on ne joue pas déjà rien : "Stop" gagne à la
    // prochaine occasion, quel que soit l'état courant (intro, fill...).
    if (state_ != TransportState::Stopped) {
        stop_requested_ = true;
        pending_ending_variant_ = ending_variant;
    }
}

void TransportFSM::request_fill() {
    // N'a de sens qu'en train de jouer le corps du morceau -- ignoré sinon,
    // plutôt que mis en attente indéfiniment (évite un déclenchement
    // surprenant bien plus tard, dans un contexte différent).
    if (state_ == TransportState::Main) fill_requested_ = true;
}

void TransportFSM::request_break() {
    if (state_ == TransportState::Main) break_requested_ = true;
}

std::optional<std::string> TransportFSM::try_consume_stop() {
    if (!stop_requested_) return std::nullopt;

    stop_requested_ = false;
    fill_requested_ = false;
    break_requested_ = false;

    // Fin dédiée à la variante main en cours (voir Style::tag_endings) --
    // prioritaire sur le pool ending partagé, mais un choix EXPLICITE de
    // variante ending demandé par l'utilisateur reste prioritaire sur elle
    // (une décision délibérée de l'utilisateur ne doit jamais être
    // court-circuitée par un comportement automatique).
    if (!pending_ending_variant_.has_value() && !current_main_pattern_.empty()) {
        auto it = style_.tag_endings.find(current_main_pattern_);
        if (it != style_.tag_endings.end()) {
            state_ = TransportState::Ending;
            return it->second;
        }
    }

    if (has_section("ending")) {
        state_ = TransportState::Ending;
        if (pending_ending_variant_.has_value()) {
            const std::string id = style_.sections.at("ending").at(*pending_ending_variant_);
            pending_ending_variant_.reset();
            return id;
        }
        return pick_variant("ending");
    }

    pending_ending_variant_.reset();
    state_ = TransportState::Stopped;
    return std::string();  // engagé (nullopt != ""), signifie "silence, à l'arrêt"
}

std::string TransportFSM::advance_to_next_pattern() {
    switch (state_) {
        case TransportState::Stopped: {
            if (!start_requested_) return "";
            start_requested_ = false;

            if (has_section("intro")) {
                state_ = TransportState::Intro;
                if (pending_intro_variant_.has_value()) {
                    const std::string id = style_.sections.at("intro").at(*pending_intro_variant_);
                    pending_intro_variant_.reset();
                    return id;
                }
                return pick_variant("intro");
            }

            pending_intro_variant_.reset();
            state_ = TransportState::Main;
            return pick_main();
        }

        case TransportState::Intro: {
            if (auto result = try_consume_stop()) return *result;
            state_ = TransportState::Main;
            return pick_main();
        }

        case TransportState::Main: {
            if (auto result = try_consume_stop()) return *result;
            if (fill_requested_ && has_section("fill")) {
                fill_requested_ = false;
                state_ = TransportState::Fill;
                return pick_variant("fill");
            }
            if (break_requested_ && has_section("break")) {
                break_requested_ = false;
                state_ = TransportState::Break;
                return pick_variant("break");
            }
            return pick_main();
        }

        case TransportState::Fill: {
            // Un fill ne dure qu'un cycle. Une demande d'arrêt reçue pendant
            // le fill est honorée directement ici (pas de détour forcé par
            // le corps du morceau juste pour "faire les choses dans l'ordre").
            if (auto result = try_consume_stop()) return *result;
            state_ = TransportState::Main;
            return pick_main();
        }

        case TransportState::Break: {
            if (auto result = try_consume_stop()) return *result;
            state_ = TransportState::Main;
            return pick_main();
        }

        case TransportState::Ending: {
            // L'ending se joue une fois puis on s'arrête pour de bon.
            state_ = TransportState::Stopped;
            return "";
        }
    }
    return "";  // inatteignable, silence les avertisseurs -Wreturn-type
}

}  // namespace arranger::transport_fsm
