#include "style_orchestrator/style_orchestrator.hpp"

#include <algorithm>
#include <cmath>

#include "Arranger/RuntimePlayback.h"
#include "MusicalTiming.h"

namespace arranger::style_orchestrator {

namespace ca = cadenza::arranger;

StyleOrchestrator::StyleOrchestrator(midi_io::MidiPort& port) : port_(port) {
    chord_.rootPitchClass = 0;
    chord_.quality = cadenza::midi::ChordQuality::Major;
}

cadenza::arranger::TransposeContext StyleOrchestrator::make_context() const {
    return ca::makeStylePlaybackContext(chord_, key_tonic_pc_, global_transpose_);
}

void StyleOrchestrator::set_style(std::shared_ptr<const ca::Style> style) {
    all_notes_off();
    apply_style_replacement(std::move(style));
}

void StyleOrchestrator::apply_style_replacement(std::shared_ptr<const ca::Style> style) {
    style_ = std::move(style);
    current_section_cache_ = nullptr;
    section_caches_.clear();
    section_name_.clear();
    section_length_ticks_ = 0;
    last_fired_tick_in_section_ = -1;
    current_once_ = false;
    current_return_.clear();
    bars_until_return_ = 0;
    has_pending_ = false;
    pending_stop_ = false;
    stopped_ = false;
    absolute_tick_ = 0;

    if (!style_) return;

    section_caches_ = build_section_playback_caches(*style_);
    if (!style_->sections.empty())
        section_name_ = style_->sections.front().name;

    // Reutilise switch_to_section (pas de logique dupliquee) -- s'occupe
    // aussi de tirer le temps 1 de la section de depart immediatement, voir
    // son commentaire.
    switch_to_section(section_name_, false, "");
}

std::vector<StyleOrchestrator::SectionPlaybackCache> StyleOrchestrator::build_section_playback_caches(
    const ca::Style& style) {
    std::vector<SectionPlaybackCache> caches;
    caches.reserve(style.sections.size());

    for (const auto& section : style.sections) {
        SectionPlaybackCache cache;
        cache.section = &section;

        std::size_t pattern_sequence = 0;
        std::size_t automation_sequence = 0;
        for (std::size_t part_index = 0; part_index < section.parts.size(); ++part_index) {
            const auto& part = section.parts[part_index];
            cache.max_humanize_late_ticks = std::max(
                cache.max_humanize_late_ticks, ca::humanizeProfileForPart(part, 100).maxLateTicks);

            for (const auto& note : part.notes) {
                cache.pattern_events.push_back(
                    TimedPatternEvent{note.tick, pattern_sequence++, part_index, &part, &note});
            }
            for (const auto& ev : part.automation) {
                cache.automation_events.push_back(
                    TimedAutomationEvent{ev.tick, automation_sequence++, &part, &ev});
            }
        }

        std::stable_sort(cache.pattern_events.begin(), cache.pattern_events.end(),
            [](const TimedPatternEvent& a, const TimedPatternEvent& b) { return a.tick < b.tick; });
        std::stable_sort(cache.automation_events.begin(), cache.automation_events.end(),
            [](const TimedAutomationEvent& a, const TimedAutomationEvent& b) { return a.tick < b.tick; });

        caches.push_back(std::move(cache));
    }
    return caches;
}

void StyleOrchestrator::select_section_cache(const ca::Section* section) {
    current_section_cache_ = nullptr;
    if (section == nullptr) return;
    for (const auto& cache : section_caches_) {
        if (cache.section == section) {
            current_section_cache_ = &cache;
            return;
        }
    }
}

void StyleOrchestrator::switch_to_section(const std::string& name, bool once,
                                          const std::string& return_to) {
    if (!style_) return;

    const auto* sec = style_->findSection(name);
    if (!sec && !style_->sections.empty())
        section_name_ = style_->sections.front().name;
    else if (sec)
        section_name_ = name;

    const auto* picked = style_->findSection(section_name_);
    if (picked) {
        section_length_ticks_ = picked->barCount *
            cadenza::ticksPerBar(style_->ticksPerBeat, style_->beatsPerBar, style_->beatUnit);
        select_section_cache(picked);
        apply_section_channel_setup(*picked);
    }
    current_once_ = once;
    current_return_ = return_to;
    bars_until_return_ = (once && picked) ? std::max(1, picked->barCount) : 0;
    last_fired_tick_in_section_ = -1;

    // Le "temps 1" d'une section doit sonner immediatement (pas attendre le
    // prochain tick(), voir plus bas pourquoi), mais SEULEMENT si
    // l'orchestrateur est actif -- sinon set_style() ferait sonner la
    // grosse caisse du premier motif avant meme un premier StartCommand.
    // Voir set_enabled() : le passage a enabled=true declenche ce meme tir
    // s'il n'a pas encore eu lieu, pour ne jamais perdre le premier temps.
    if (enabled_ && picked && current_section_cache_) {
        reset_part_controllers();
        fire_pattern_notes_at_tick(0);
        fire_automation_at_tick(0);
        last_fired_tick_in_section_ = 0;
    }
}

void StyleOrchestrator::set_section(const std::string& name, bool once, const std::string& return_to) {
    has_pending_ = false;
    pending_stop_ = false;
    stopped_ = false;
    switch_to_section(name, once, return_to);
}

void StyleOrchestrator::request_section(const std::string& name, bool once, const std::string& return_to) {
    if (current_once_) {
        // Un one-shot (Fill/Intro/Ending) joue deja -- mise en file plutot
        // qu'ecrasement direct de pending_* (voir header pour le
        // raisonnement complet).
        queued_section_ = name;
        queued_once_ = once;
        queued_return_ = return_to;
        queued_stop_ = false;
        has_queued_ = true;
        return;
    }
    pending_section_ = name;
    pending_once_ = once;
    pending_return_ = return_to;
    pending_stop_ = false;
    has_pending_ = true;
    stopped_ = false;  // une requete de section relance implicitement la lecture
}

void StyleOrchestrator::request_stop_at_bar_boundary() {
    if (current_once_) {
        has_queued_ = true;
        queued_stop_ = true;
        return;
    }
    has_pending_ = false;
    pending_stop_ = true;
}

void StyleOrchestrator::cancel_section_request() {
    has_pending_ = false;
    pending_stop_ = false;
    has_queued_ = false;
}

void StyleOrchestrator::set_chord(const cadenza::midi::Chord& chord) {
    if (chord_.rootPitchClass != chord.rootPitchClass || chord_.quality != chord.quality)
        chord_dirty_ = true;
    chord_ = chord;
}

int StyleOrchestrator::current_beat_in_bar() const {
    if (!style_ || style_->ticksPerBeat <= 0 || style_->beatsPerBar <= 0) return -1;
    const int beat = (absolute_tick_ / style_->ticksPerBeat) % style_->beatsPerBar;
    return beat < 0 ? beat + style_->beatsPerBar : beat;
}

int StyleOrchestrator::ticks_until_next_bar() const {
    if (!style_) return 0;
    const int bar_ticks = cadenza::ticksPerBar(style_->ticksPerBeat, style_->beatsPerBar, style_->beatUnit);
    if (bar_ticks <= 0) return 0;
    const int into_bar = ((absolute_tick_ % bar_ticks) + bar_ticks) % bar_ticks;
    return into_bar == 0 ? 0 : bar_ticks - into_bar;
}

void StyleOrchestrator::set_humanize_amount(int amount_0_to_100) {
    humanize_amount_ = std::clamp(amount_0_to_100, 0, 100);
}

void StyleOrchestrator::set_enabled(bool enabled) {
    const bool was_disabled = !enabled_;
    enabled_ = enabled;

    // Rattrape le temps 1 manque si le style/la section ont ete charges
    // pendant que l'orchestrateur etait desactive (voir switch_to_section,
    // qui ne tire jamais rien tant que enabled_ est faux) -- sans ca, le
    // tout premier StartCommand ne jouerait rien avant le prochain
    // croisement de mesure, puisque tick() ne visite que les ticks APRES
    // la derniere position connue.
    if (was_disabled && enabled_ && current_section_cache_ && last_fired_tick_in_section_ == -1) {
        reset_part_controllers();
        fire_pattern_notes_at_tick(0);
        fire_automation_at_tick(0);
        last_fired_tick_in_section_ = 0;
        // Bug reel trouve sur materiel : le dashboard n'affichait jamais la
        // section en cours apres un StartCommand (restait vide) car ce
        // rattrapage ne prevenait jamais l'appelant -- seul switch_to_section
        // le faisait, jamais appele ici puisque set_style() a deja tourne
        // (desactive) avant ce premier set_enabled(true).
        if (on_section_changed_) on_section_changed_(section_name_);
    }
}

void StyleOrchestrator::set_instrument_enabled(const std::string& instrument_name, bool enabled) {
    instrument_enabled_[instrument_name] = enabled;
}

bool StyleOrchestrator::instrument_enabled(const std::string& instrument_name) const {
    auto it = instrument_enabled_.find(instrument_name);
    return it == instrument_enabled_.end() ? true : it->second;
}

void StyleOrchestrator::set_instrument_volume(const std::string& instrument_name, double volume) {
    instrument_volume_[instrument_name] = std::max(0.0, volume);
}

double StyleOrchestrator::instrument_volume(const std::string& instrument_name) const {
    auto it = instrument_volume_.find(instrument_name);
    return it == instrument_volume_.end() ? 1.0 : it->second;
}

void StyleOrchestrator::set_master_volume(double volume) {
    master_volume_ = std::max(0.0, volume);
}

void StyleOrchestrator::all_notes_off() {
    for (const auto& a : active_)
        port_.send_output({a.channel, a.note, 0, false});
    active_.clear();
}

void StyleOrchestrator::apply_section_channel_setup(const ca::Section& section) {
    // Envoie la voix/le kit tels qu'enregistres dans le .STY (banque MSB/LSB
    // + programme), pas forces sur la banque GM 0 -- voir le commentaire
    // equivalent dans StyleEngine.cpp::applySectionChannelSetup : une
    // soundfont XG/GS (Timbres of Heaven, GeneralUser GS en mode XG) rend
    // alors la vraie sonorite Yamaha d'origine ; une soundfont GM pure
    // retombe simplement sur la voix GM correspondant au meme programme.
    for (const auto& setup : ca::playbackSetupsForSection(section)) {
        const std::uint8_t channel = static_cast<std::uint8_t>(setup.cadenzaChannel);
        if (setup.bankMsb) port_.send_control_change(channel, 0, static_cast<std::uint8_t>(*setup.bankMsb));
        if (setup.bankLsb) port_.send_control_change(channel, 32, static_cast<std::uint8_t>(*setup.bankLsb));
        if (setup.program)
            port_.send_program_change(channel, static_cast<std::uint8_t>(*setup.program));
        else if (setup.percussion)
            port_.send_program_change(channel, 0);
        if (setup.volume) port_.send_control_change(channel, 7, static_cast<std::uint8_t>(*setup.volume));
        if (setup.pan) port_.send_control_change(channel, 10, static_cast<std::uint8_t>(*setup.pan));
        if (setup.reverb) port_.send_control_change(channel, 91, static_cast<std::uint8_t>(*setup.reverb));
        if (setup.chorus) port_.send_control_change(channel, 93, static_cast<std::uint8_t>(*setup.chorus));

        // Repart d'un etat neutre (expression/pitch bend/sustain) : une
        // nouvelle section ne doit jamais heriter d'un swell ou d'un bend
        // reste bloque de la section precedente.
        port_.send_control_change(channel, 11, 127);
        port_.send_control_change(channel, 1, 0);
        port_.send_control_change(channel, 64, 0);
        // Pitch bend centre (8192) -- pas de méthode dediee sur MidiPort
        // (aucun style vendorise n'utilise encore l'automation pitch-bend
        // dans nos tests reels ; a ajouter a MidiPort si besoin plus tard).
    }
}

void StyleOrchestrator::reset_part_controllers() {
    if (!current_section_cache_ || !current_section_cache_->section) return;
    for (const auto& part : current_section_cache_->section->parts) {
        const std::uint8_t channel = static_cast<std::uint8_t>(ca::playbackChannelForPart(part));
        port_.send_control_change(channel, 11, 127);
        port_.send_control_change(channel, 1, 0);
        port_.send_control_change(channel, 64, 0);
    }
}

bool StyleOrchestrator::handle_bar_boundary() {
    bool changed = false, stop = false;

    if (pending_stop_) {
        pending_stop_ = false;
        stop = true;
    } else if (has_pending_) {
        has_pending_ = false;
        // Nettoyer l'ancienne section AVANT switch_to_section : elle tire
        // deja le temps 1 de la nouvelle section (voir son commentaire),
        // qui ne doit pas etre efface par le nettoyage ci-dessous --
        // bug reel trouve en testant : le premier temps de la nouvelle
        // section etait coupe immediatement (Note On puis Note Off sans
        // intervalle) parce que ce nettoyage s'executait APRES.
        for (const auto& a : active_) port_.send_output({a.channel, a.note, 0, false});
        active_.clear();
        switch_to_section(pending_section_, pending_once_, pending_return_);
        changed = true;
    } else if (current_once_ && --bars_until_return_ <= 0) {
        if (current_return_.empty()) {
            current_once_ = false;
            stop = true;
            // Retour naturel = arret complet (ex. fin d'ENDING) : toute
            // requete en file est abandonnee plutot que de "ressusciter"
            // la lecture apres un arret deja engage -- cas volontairement
            // non gere autrement, cf. discussion de conception (les
            // scenarios explicitement couverts sont tous des transitions
            // pendant une lecture active, pas apres un arret naturel).
            has_queued_ = false;
        } else {
            for (const auto& a : active_) port_.send_output({a.channel, a.note, 0, false});
            active_.clear();
            switch_to_section(current_return_, false, "");
            changed = true;
            // Promeut une requete mise en file pendant que ce one-shot
            // jouait (voir request_section()/request_stop_at_bar_boundary())
            // -- s'applique au PROCHAIN appel de handle_bar_boundary (pas
            // immediatement ici), exactement comme n'importe quelle
            // requete pending_* normale : le retour naturel de ce
            // one-shot (MAIN, souvent) joue au moins une mesure avant
            // d'enchainer.
            if (has_queued_) {
                has_queued_ = false;
                if (queued_stop_) {
                    pending_stop_ = true;
                    has_pending_ = false;
                } else {
                    pending_section_ = queued_section_;
                    pending_once_ = queued_once_;
                    pending_return_ = queued_return_;
                    pending_stop_ = false;
                    has_pending_ = true;
                }
            }
        }
    }

    if (stop) {
        for (const auto& a : active_) port_.send_output({a.channel, a.note, 0, false});
        active_.clear();
        stopped_ = true;
        if (on_stop_requested_) on_stop_requested_();
    }
    if (changed && on_section_changed_) on_section_changed_(section_name_);
    return stop;
}

void StyleOrchestrator::fire_pattern_notes_at_tick(int tick_in_section) {
    const auto* cache = current_section_cache_;
    if (cache == nullptr) return;

    const ca::TransposeContext ctx = make_context();
    const int humanize = humanize_amount_;
    const int sec_len = section_length_ticks_;
    const int first_possible_tick =
        humanize > 0 ? tick_in_section - cache->max_humanize_late_ticks : tick_in_section;

    const auto first = std::lower_bound(cache->pattern_events.begin(), cache->pattern_events.end(),
        first_possible_tick,
        [](const TimedPatternEvent& ev, int tick) { return ev.tick < tick; });
    const auto last = std::upper_bound(first, cache->pattern_events.end(), tick_in_section,
        [](int tick, const TimedPatternEvent& ev) { return tick < ev.tick; });

    auto event_is_due = [&](const TimedPatternEvent& ev, std::uint32_t& seed_out,
                            ca::HumanizeProfile& profile_out) {
        if (ev.part == nullptr || ev.note == nullptr) return false;
        profile_out = ca::humanizeProfileForPart(*ev.part, humanize);
        seed_out = ca::humanizeSeed(ev.note->tick, ev.note->pitch,
                                    static_cast<int>(ev.part_index), humanize_loop_counter_);
        int late = ca::humanizeLateTicks(seed_out, profile_out.maxLateTicks);
        if (sec_len > 0) late = std::min(late, std::max(0, sec_len - 1 - ev.note->tick));
        return ev.note->tick + late == tick_in_section;
    };

    auto fire_event = [&](const TimedPatternEvent& ev, std::uint32_t seed, const ca::HumanizeProfile& hp) {
        const auto& part = *ev.part;
        const auto& note = *ev.note;

        if (!instrument_enabled(part.name)) return;  // instrument coupe (dashboard) -- rien a jouer
        if (!chord_held_ && note.role != ca::NoteRole::Absolute && note.role != ca::NoteRole::ChordRoot)
            return;  // aucun accord tenu avec confiance -- suspend tout sauf racine/percussion

        auto maybe_midi = ca::playbackNoteForPart(part, note, ctx);
        if (!maybe_midi) return;

        const std::uint8_t midi = static_cast<std::uint8_t>(*maybe_midi);
        const std::uint8_t channel = static_cast<std::uint8_t>(ca::playbackChannelForPart(part));

        // Volume instrument x volume master AVANT l'humanisation -- meme
        // ordre que l'ancien pipeline (pattern_sequencer::render() puis
        // humanize_engine::humanize() en aval, voir docstring de la classe).
        const double scale = instrument_volume(part.name) * master_volume_;
        const int scaled_velocity = std::clamp(
            static_cast<int>(std::lround(note.velocity * scale)), 1, 127);
        const std::uint8_t velocity =
            static_cast<std::uint8_t>(ca::humanizeVelocity(scaled_velocity, seed, hp.velocityJitter));

        port_.send_output({channel, midi, velocity, true});
        active_.push_back(ActiveNote{channel, midi, std::max(1, note.duration), velocity, &part, &note});
    };

    // Sans humanisation : ordre naturel suffit. Avec humanisation, un
    // evenement "en retard" (late > 0) peut se retrouver au meme tick
    // qu'un evenement suivant deja a l'heure -- on les traite par ordre de
    // sequence d'origine pour rester deterministe (meme logique que
    // StyleEngine::firePatternNotesAtTick).
    if (humanize <= 0) {
        for (auto it = first; it != last; ++it) {
            std::uint32_t seed = 0;
            ca::HumanizeProfile hp;
            if (event_is_due(*it, seed, hp)) fire_event(*it, seed, hp);
        }
        return;
    }

    std::size_t last_sequence = 0;
    bool have_last_sequence = false;
    for (;;) {
        const TimedPatternEvent* next = nullptr;
        std::uint32_t next_seed = 0;
        ca::HumanizeProfile next_profile;

        for (auto it = first; it != last; ++it) {
            if (have_last_sequence && it->sequence <= last_sequence) continue;
            std::uint32_t seed = 0;
            ca::HumanizeProfile hp;
            if (!event_is_due(*it, seed, hp)) continue;
            if (next == nullptr || it->sequence < next->sequence) {
                next = &*it;
                next_seed = seed;
                next_profile = hp;
            }
        }
        if (next == nullptr) break;
        fire_event(*next, next_seed, next_profile);
        last_sequence = next->sequence;
        have_last_sequence = true;
    }
}

void StyleOrchestrator::fire_automation_at_tick(int tick_in_section) {
    const auto* cache = current_section_cache_;
    if (cache == nullptr) return;

    const auto first = std::lower_bound(cache->automation_events.begin(), cache->automation_events.end(),
        tick_in_section, [](const TimedAutomationEvent& ev, int tick) { return ev.tick < tick; });
    const auto last = std::upper_bound(first, cache->automation_events.end(), tick_in_section,
        [](int tick, const TimedAutomationEvent& ev) { return tick < ev.tick; });

    for (auto it = first; it != last; ++it) {
        if (it->part == nullptr || it->event == nullptr) continue;
        const std::uint8_t channel = static_cast<std::uint8_t>(ca::playbackChannelForPart(*it->part));
        if (it->event->type == ca::AutomationEvent::kPitchBend) {
            // Pitch bend : pas encore de methode dediee sur MidiPort (voir
            // apply_section_channel_setup) -- aucun style teste jusqu'ici
            // n'en emet, a ajouter le jour ou l'un le fait.
            continue;
        }
        port_.send_control_change(channel, static_cast<std::uint8_t>(it->event->type),
                                  static_cast<std::uint8_t>(it->event->value));
    }
}

void StyleOrchestrator::advance_active_notes(int ticks_advanced) {
    if (ticks_advanced <= 0 || active_.empty()) return;
    for (auto& a : active_) a.ticks_remaining -= ticks_advanced;

    active_.erase(std::remove_if(active_.begin(), active_.end(), [&](const ActiveNote& a) {
        if (a.ticks_remaining <= 0) {
            port_.send_output({a.channel, a.note, 0, false});
            return true;
        }
        return false;
    }), active_.end());
}

void StyleOrchestrator::revoice_active_notes() {
    if (active_.empty() || !style_) return;

    const ca::TransposeContext ctx = make_context();
    const int sustain_threshold = std::max(1, style_->ticksPerBeat);

    for (auto& a : active_) {
        if (a.part == nullptr || a.src == nullptr) continue;
        if (a.part->percussion || ca::playbackChannelForPart(*a.part) == 10) continue;  // jamais de batterie
        if (a.src->role == ca::NoteRole::Absolute) continue;
        if (a.ticks_remaining < sustain_threshold) continue;

        const auto rule = a.part->yamahaPolicy
            ? a.part->yamahaPolicy->retriggerRule
            : ca::YamahaRetriggerRule::Unknown;

        if (rule == ca::YamahaRetriggerRule::Stop) {
            port_.send_output({a.channel, a.note, 0, false});
            a.ticks_remaining = 0;  // elague au prochain advance_active_notes
            continue;
        }

        std::optional<int> target;
        if (rule == ca::YamahaRetriggerRule::PitchShiftToRoot
            || rule == ca::YamahaRetriggerRule::RetriggerToRoot) {
            ca::PatternNote as_root = *a.src;
            as_root.role = ca::NoteRole::ChordRoot;
            target = ca::playbackNoteForPart(*a.part, as_root, ctx);
        } else {
            target = ca::playbackNoteForPart(*a.part, *a.src, ctx);
        }

        if (!target || *target == a.note) continue;

        port_.send_output({a.channel, a.note, 0, false});
        port_.send_output({a.channel, static_cast<std::uint8_t>(*target), a.velocity, true});
        a.note = static_cast<std::uint8_t>(*target);
    }
}

void StyleOrchestrator::tick(int ticks_advanced) {
    if (!enabled_) return;

    advance_active_notes(ticks_advanced);

    if (chord_dirty_) {
        chord_dirty_ = false;
        revoice_active_notes();
    }

    if (!style_ || section_name_.empty() || section_length_ticks_ <= 0) return;

    // Un arret deja traite (voir handle_bar_boundary) ne doit jamais
    // reprendre tout seul au prochain croisement de limite de mesure --
    // sans ce garde-fou, rien n'empechait le tir normal de reprendre des
    // le prochain appel a tick(), puisque section_name_/section_length_ticks_
    // restent valides apres un arret (juste plus alimentes en nouvelles
    // notes). Seul un set_section/request_section explicite (qui remet
    // stopped_ a false) doit relancer la lecture.
    if (stopped_) return;

    // Implementation simplifiee : avance tick par tick, un a la fois.
    // Suffisant pour ticks_advanced petit (appel frequent depuis la boucle
    // temps reel) ; a optimiser si jamais ticks_advanced devient grand
    // (rattrapage apres une pause longue). absolute_tick_ est notre propre
    // position interne (contrairement a StyleEngine, qui recoit une
    // position absolue via son propre Transport, non vendorise ici -- voir
    // README de cadenza_core).
    for (int i = 0; i < ticks_advanced; ++i) {
        const int t = ++absolute_tick_;
        const int bar_ticks = style_ ? cadenza::ticksPerBar(
            style_->ticksPerBeat, style_->beatsPerBar, style_->beatUnit) : 0;

        if (bar_ticks > 0 && t > 0 && (t % bar_ticks) == 0 && handle_bar_boundary())
            return;

        const int sec_len = section_length_ticks_;
        if (sec_len <= 0) continue;
        const int tick_in_section = ((t % sec_len) + sec_len) % sec_len;
        if (tick_in_section == last_fired_tick_in_section_) continue;

        if (tick_in_section == 0) {
            reset_part_controllers();
            ++humanize_loop_counter_;
        }
        fire_pattern_notes_at_tick(tick_in_section);
        fire_automation_at_tick(tick_in_section);
        last_fired_tick_in_section_ = tick_in_section;
    }
}

}  // namespace arranger::style_orchestrator
