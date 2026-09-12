#include <gtest/gtest.h>

#include <algorithm>

#include "style_orchestrator/style_orchestrator.hpp"

using arranger::style_orchestrator::StyleOrchestrator;
namespace ca = cadenza::arranger;

namespace {

// Construit un style minimal mais realiste, directement en memoire (meme
// approche que pattern_sequencer_tests) -- une section "mainA" de 1 mesure
// (4/4, 480 ticks/noire = 1920 ticks/mesure), avec une partie basse
// (ChordRoot, jouee au temps 1) et une partie batterie (Absolute, jouee au
// temps 1 aussi).
std::shared_ptr<ca::Style> build_test_style() {
    auto style = std::make_shared<ca::Style>();
    style->id = "test_style";
    style->beatsPerBar = 4;
    style->beatUnit = 4;
    style->ticksPerBeat = 480;
    style->defaultTempo = 120;

    ca::Section main_a;
    main_a.name = "mainA";
    main_a.barCount = 1;

    ca::Part bass;
    bass.name = "bass";
    bass.midiChannel = 2;
    bass.percussion = false;
    ca::PatternNote bass_note;
    bass_note.tick = 0;
    bass_note.duration = 480;
    bass_note.pitch = 36;  // octave de reference (C2) -- la vraie pitch class vient de l'accord
    bass_note.velocity = 100;
    bass_note.role = ca::NoteRole::ChordRoot;
    bass.notes.push_back(bass_note);
    main_a.parts.push_back(bass);

    ca::Part drums;
    drums.name = "drums";
    drums.midiChannel = 10;
    drums.percussion = true;
    ca::PatternNote kick;
    kick.tick = 0;
    kick.duration = 60;
    kick.pitch = 36;  // grosse caisse GM
    kick.velocity = 110;
    kick.role = ca::NoteRole::Absolute;
    drums.notes.push_back(kick);
    main_a.parts.push_back(drums);

    style->sections.push_back(main_a);
    return style;
}

cadenza::midi::Chord c_major() {
    cadenza::midi::Chord c;
    c.rootPitchClass = 0;
    c.quality = cadenza::midi::ChordQuality::Major;
    return c;
}

cadenza::midi::Chord d_major() {
    cadenza::midi::Chord c;
    c.rootPitchClass = 2;
    c.quality = cadenza::midi::ChordQuality::Major;
    return c;
}

}  // namespace

TEST(StyleOrchestrator, AucuneNoteAvantChargementDuStyle) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.tick(100);
    EXPECT_TRUE(port.sent_events().empty());
}

TEST(StyleOrchestrator, TireLaNoteDeBasseAuTempsUnAvecLaBonneHauteur) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    // Le temps 1 sonne immediatement pendant set_style() -- voir
    // switch_to_section, pas besoin d'un tick() supplementaire.
    orch.set_style(build_test_style());

    bool found = false;
    for (const auto& ev : port.sent_events()) {
        if (ev.channel == 2 && ev.is_note_on) {
            EXPECT_EQ(ev.note, 36) << "Do (racine de Do majeur) attendu a l'octave de reference";
            found = true;
        }
    }
    EXPECT_TRUE(found) << "Aucun Note On trouve sur le canal basse (2)";
}

TEST(StyleOrchestrator, LaBasseSuitLaRacineDeLAccordPasUnePitchClassFixe) {
    // Meme style, mais accord de Re majeur au lieu de Do majeur -- la note
    // de basse (ChordRoot) doit sortir en Re, pas en Do.
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(d_major());
    orch.set_style(build_test_style());

    bool found = false;
    for (const auto& ev : port.sent_events()) {
        if (ev.channel == 2 && ev.is_note_on) {
            EXPECT_EQ(ev.note, 38) << "Re (racine de Re majeur) attendu, pas Do";
            found = true;
        }
    }
    EXPECT_TRUE(found);
}

TEST(StyleOrchestrator, LaBatterieResteAbsolueQuelQueSoitLAccord) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(d_major());  // n'importe quel accord -- ne doit rien changer pour la batterie
    orch.set_style(build_test_style());

    bool found = false;
    for (const auto& ev : port.sent_events()) {
        if (ev.channel == 10 && ev.is_note_on) {
            EXPECT_EQ(ev.note, 36) << "La grosse caisse (role Absolute) ne doit jamais etre transposee";
            found = true;
        }
    }
    EXPECT_TRUE(found);
}

TEST(StyleOrchestrator, NoteOffEnvoyeApresExpirationDeLaDuree) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_test_style());  // Note On de la grosse caisse (duree 60 ticks) au tick absolu 0

    orch.tick(58);  // tick absolu 58 -- pas encore expiree (58 < 60)
    bool note_off_too_early = std::any_of(port.sent_events().begin(), port.sent_events().end(),
        [](const auto& ev) { return ev.channel == 10 && !ev.is_note_on; });
    EXPECT_FALSE(note_off_too_early);

    orch.tick(2);  // tick absolu 60 -- duree (60) atteinte
    bool note_off_found = std::any_of(port.sent_events().begin(), port.sent_events().end(),
        [](const auto& ev) { return ev.channel == 10 && !ev.is_note_on; });
    EXPECT_TRUE(note_off_found);
}

namespace {

// Style avec une seule note de basse TENUE toute la mesure (duree = 1
// mesure entiere), pour tester la re-harmonisation immediate au changement
// d'accord en cours de tenue -- pas au prochain motif.
std::shared_ptr<ca::Style> build_sustained_bass_style(
    ca::YamahaRetriggerRule rule = ca::YamahaRetriggerRule::Unknown) {
    auto style = std::make_shared<ca::Style>();
    style->id = "sustain_test";
    style->beatsPerBar = 4;
    style->beatUnit = 4;
    style->ticksPerBeat = 480;

    ca::Section main_a;
    main_a.name = "mainA";
    main_a.barCount = 1;

    ca::Part bass;
    bass.name = "bass";
    bass.midiChannel = 2;
    if (rule != ca::YamahaRetriggerRule::Unknown) {
        ca::YamahaChannelPolicy policy;
        policy.retriggerRule = rule;
        bass.yamahaPolicy = policy;
    }
    ca::PatternNote note;
    note.tick = 0;
    note.duration = 1920;  // toute la mesure (4 x 480)
    note.pitch = 36;
    note.velocity = 100;
    note.role = ca::NoteRole::ChordRoot;
    bass.notes.push_back(note);
    main_a.parts.push_back(bass);

    style->sections.push_back(main_a);
    return style;
}

}  // namespace

TEST(StyleOrchestrator, ReharmoniseImmediatementUneNoteTenueQuandLAccordChange) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_sustained_bass_style());  // Note On Do (36) au tick 0

    orch.tick(480);  // avance d'un temps -- la note tient toujours (duree 1920)
    const auto count_before = port.sent_events().size();

    orch.set_chord(d_major());  // changement d'accord EN COURS DE TENUE
    orch.tick(1);  // le prochain tick doit re-harmoniser IMMEDIATEMENT

    // Doit voir un Note Off sur l'ancienne hauteur (36) puis un Note On sur
    // la nouvelle (38 = Re), sans attendre la fin du motif.
    bool saw_note_off_old = false, saw_note_on_new = false;
    for (std::size_t i = count_before; i < port.sent_events().size(); ++i) {
        const auto& ev = port.sent_events()[i];
        if (ev.channel == 2 && !ev.is_note_on && ev.note == 36) saw_note_off_old = true;
        if (ev.channel == 2 && ev.is_note_on && ev.note == 38) saw_note_on_new = true;
    }
    EXPECT_TRUE(saw_note_off_old) << "Note Off attendu sur l'ancienne hauteur (Do, 36)";
    EXPECT_TRUE(saw_note_on_new) << "Note On attendu sur la nouvelle hauteur (Re, 38)";
}

TEST(StyleOrchestrator, RegleYamahaStopCoupeLaNoteAuLieuDeLaReharmoniser) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_sustained_bass_style(ca::YamahaRetriggerRule::Stop));

    orch.tick(480);
    orch.set_chord(d_major());
    orch.tick(1);

    // Doit voir un Note Off, mais AUCUN Note On sur la nouvelle hauteur --
    // la regle Stop coupe, elle ne re-harmonise pas.
    bool saw_note_off_old = false, saw_note_on_new = false;
    for (const auto& ev : port.sent_events()) {
        if (ev.channel == 2 && !ev.is_note_on && ev.note == 36) saw_note_off_old = true;
        if (ev.channel == 2 && ev.is_note_on && ev.note == 38) saw_note_on_new = true;
    }
    EXPECT_TRUE(saw_note_off_old);
    EXPECT_FALSE(saw_note_on_new) << "La regle Stop ne doit jamais re-harmoniser";
}

TEST(StyleOrchestrator, RegleYamahaRetriggerToRootIgnoreLeRoleDOrigine) {
    // Meme note (role ChordRoot), mais avec RetriggerToRoot -- doit se
    // re-harmoniser EN RACINE, peu importe le role d'origine (ici deja
    // ChordRoot, donc le resultat est le meme que le cas normal -- le test
    // verifie surtout l'absence de crash/comportement degrade avec cette
    // regle specifique).
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_sustained_bass_style(ca::YamahaRetriggerRule::RetriggerToRoot));

    orch.tick(480);
    orch.set_chord(d_major());
    orch.tick(1);

    bool saw_note_on_new = std::any_of(port.sent_events().begin(), port.sent_events().end(),
        [](const auto& ev) { return ev.channel == 2 && ev.is_note_on && ev.note == 38; });
    EXPECT_TRUE(saw_note_on_new);
}

TEST(StyleOrchestrator, NeReharmonisePasSiLAccordNaPasChange) {
    // Meme accord applique deux fois -- ne doit declencher AUCUNE
    // re-harmonisation (chord_dirty_ ne doit s'activer que sur un vrai
    // changement, voir set_chord).
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_sustained_bass_style());

    orch.tick(480);
    const auto count_before = port.sent_events().size();
    orch.set_chord(c_major());  // meme accord
    orch.tick(1);

    EXPECT_EQ(port.sent_events().size(), count_before)
        << "Aucun evenement ne devrait etre envoye si l'accord n'a pas reellement change";
}

TEST(StyleOrchestrator, NeReharmonisePasLaBatterieMemeAvecUnRoleChordRoot) {
    // Cas volontairement inhabituel (une batterie ne devrait normalement
    // pas avoir de role ChordRoot) -- verifie que le garde-fou
    // "part.percussion" protege quand meme, meme si le role du pattern
    // suggererait une transposition.
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());

    auto style = std::make_shared<ca::Style>();
    style->beatsPerBar = 4; style->beatUnit = 4; style->ticksPerBeat = 480;
    ca::Section sec; sec.name = "mainA"; sec.barCount = 1;
    ca::Part drums; drums.name = "drums"; drums.midiChannel = 10; drums.percussion = true;
    ca::PatternNote note; note.tick = 0; note.duration = 1920; note.pitch = 36;
    note.velocity = 100; note.role = ca::NoteRole::ChordRoot;  // inhabituel mais teste le garde-fou
    drums.notes.push_back(note);
    sec.parts.push_back(drums);
    style->sections.push_back(sec);

    orch.set_style(style);
    orch.tick(480);
    const auto count_before = port.sent_events().size();
    orch.set_chord(d_major());
    orch.tick(1);

    EXPECT_EQ(port.sent_events().size(), count_before)
        << "Une partie percussion ne doit jamais etre re-harmonisee, quel que soit son role";
}

namespace {

// Deux sections d'1 mesure chacune (1920 ticks), pour tester les
// transitions -- "mainA" (basse continue) et "fillAA" (batterie seule).
std::shared_ptr<ca::Style> build_two_section_style() {
    auto style = std::make_shared<ca::Style>();
    style->beatsPerBar = 4; style->beatUnit = 4; style->ticksPerBeat = 480;

    ca::Section main_a;
    main_a.name = "mainA";
    main_a.barCount = 1;
    ca::Part bass; bass.name = "bass"; bass.midiChannel = 2;
    ca::PatternNote bass_note;
    bass_note.tick = 0; bass_note.duration = 100; bass_note.pitch = 36;
    bass_note.velocity = 100; bass_note.role = ca::NoteRole::ChordRoot;
    bass.notes.push_back(bass_note);
    main_a.parts.push_back(bass);
    style->sections.push_back(main_a);

    ca::Section fill_aa;
    fill_aa.name = "fillAA";
    fill_aa.barCount = 1;
    ca::Part drums; drums.name = "drums"; drums.midiChannel = 10; drums.percussion = true;
    ca::PatternNote drum_note;
    drum_note.tick = 0; drum_note.duration = 100; drum_note.pitch = 40;
    drum_note.velocity = 110; drum_note.role = ca::NoteRole::Absolute;
    drums.notes.push_back(drum_note);
    fill_aa.parts.push_back(drums);
    style->sections.push_back(fill_aa);

    return style;
}

// Style avec 3 sections MAIN (A/B/C) et leurs fills de transition directs
// (fillAB, fillBC) -- necessaire pour tester la mise en file d'attente
// d'une requete pendant qu'un Fill precedent joue deja (build_two_section_
// style, avec seulement mainA/fillAA, ne permet pas de modeliser une
// vraie chaine de transitions).
std::shared_ptr<ca::Style> build_three_main_style() {
    auto style = std::make_shared<ca::Style>();
    style->beatsPerBar = 4; style->beatUnit = 4; style->ticksPerBeat = 480;

    auto add_section = [&](const std::string& name) {
        ca::Section section;
        section.name = name;
        section.barCount = 1;
        ca::Part bass; bass.name = "bass"; bass.midiChannel = 2;
        ca::PatternNote note;
        note.tick = 0; note.duration = 100; note.pitch = 36;
        note.velocity = 100; note.role = ca::NoteRole::ChordRoot;
        bass.notes.push_back(note);
        section.parts.push_back(bass);
        style->sections.push_back(section);
    };
    add_section("mainA");
    add_section("mainB");
    add_section("mainC");
    add_section("fillAB");
    add_section("fillBC");

    return style;
}

}  // namespace

TEST(StyleOrchestrator, RequestSectionNAttendPasLaFinDeMesureImmediatement) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_two_section_style());  // demarre sur "mainA"
    ASSERT_EQ(orch.current_section(), "mainA");

    orch.request_section("fillAA");
    // request_section ne change RIEN avant la prochaine limite de mesure --
    // on est encore en plein milieu de la mesure "mainA".
    orch.tick(500);
    EXPECT_EQ(orch.current_section(), "mainA")
        << "request_section ne doit pas changer de section avant la fin de la mesure";
}

TEST(StyleOrchestrator, RequestSectionSApplideALaLimiteDeMesure) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_two_section_style());
    orch.request_section("fillAA");

    // 1920 ticks = 1 mesure entiere -- doit basculer exactement a ce moment.
    orch.tick(1920);
    EXPECT_EQ(orch.current_section(), "fillAA");
}

TEST(StyleOrchestrator, OneShotRevientAutomatiquementApresSaDuree) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_two_section_style());  // demarre sur "mainA"

    orch.request_section("fillAA", /*once=*/true, /*return_to=*/"mainA");
    orch.tick(1920);  // bascule vers fillAA (1 mesure)
    ASSERT_EQ(orch.current_section(), "fillAA");

    orch.tick(1920);  // fillAA fait 1 mesure -- doit revenir a mainA maintenant
    EXPECT_EQ(orch.current_section(), "mainA");
}

TEST(StyleOrchestrator, CancelSectionRequestAnnuleUneRequeteEnAttente) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_two_section_style());

    orch.request_section("fillAA");
    orch.cancel_section_request();
    orch.tick(1920);  // la limite de mesure est franchie, mais la requete a ete annulee

    EXPECT_EQ(orch.current_section(), "mainA") << "La requete annulee ne doit jamais s'appliquer";
}

TEST(StyleOrchestrator, RequestStopArreteALaLimiteDeMesureEtDeClencheLeCallback) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_two_section_style());

    bool stop_callback_called = false;
    orch.set_on_stop_requested([&] { stop_callback_called = true; });

    orch.request_stop_at_bar_boundary();
    orch.tick(500);
    EXPECT_FALSE(orch.stopped()) << "Ne doit pas s'arreter avant la limite de mesure";

    orch.tick(1420);  // atteint la limite de mesure (1920 au total)
    EXPECT_TRUE(orch.stopped());
    EXPECT_TRUE(stop_callback_called);
}

TEST(StyleOrchestrator, AucuneNouvelleNoteApresUnArretJusquAUnNouveauSetSection) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_two_section_style());
    orch.request_stop_at_bar_boundary();
    orch.tick(1920);  // s'arrete
    ASSERT_TRUE(orch.stopped());
    const auto count_after_stop = port.sent_events().size();

    orch.tick(1920);  // encore une mesure entiere qui s'ecoule, arrete
    EXPECT_EQ(port.sent_events().size(), count_after_stop)
        << "Aucune nouvelle note ne doit sortir une fois arrete";

    orch.set_section("mainA");  // relance explicitement
    EXPECT_FALSE(orch.stopped());
}

TEST(StyleOrchestrator, OnSectionChangedRecoitLeNomDeLaNouvelleSection) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_two_section_style());

    std::string last_changed;
    orch.set_on_section_changed([&](const std::string& name) { last_changed = name; });

    orch.request_section("fillAA");
    orch.tick(1920);
    EXPECT_EQ(last_changed, "fillAA");
}

TEST(StyleOrchestrator, InstrumentDesactiveNeJoueRien) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_instrument_enabled("bass", false);
    orch.set_style(build_test_style());  // le temps 1 sonne pendant set_style()

    bool bass_note_found = std::any_of(port.sent_events().begin(), port.sent_events().end(),
        [](const auto& ev) { return ev.channel == 2 && ev.is_note_on; });
    EXPECT_FALSE(bass_note_found) << "Un instrument desactive ne doit jamais jouer";

    // La batterie, elle, n'est pas coupee -- doit toujours sonner.
    bool drums_found = std::any_of(port.sent_events().begin(), port.sent_events().end(),
        [](const auto& ev) { return ev.channel == 10 && ev.is_note_on; });
    EXPECT_TRUE(drums_found);
}

TEST(StyleOrchestrator, VolumeInstrumentEtMasterSeMultiplient) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_instrument_volume("bass", 0.5);
    orch.set_master_volume(0.5);
    orch.set_style(build_test_style());  // note de basse velocite 100 avant reduction

    // 100 * 0.5 * 0.5 = 25 (pas d'humanisation ici, donc pas de jitter --
    // humanize_amount_ vaut 0 par defaut).
    bool found = false;
    for (const auto& ev : port.sent_events()) {
        if (ev.channel == 2 && ev.is_note_on) {
            EXPECT_EQ(ev.velocity, 25);
            found = true;
        }
    }
    EXPECT_TRUE(found);
}

TEST(StyleOrchestrator, SetStyleSurUnOrchestrateurDesactiveNeJoueRienImmediatement) {
    // Bug reel trouve en cablant main.cpp : set_style() tirait le temps 1
    // de la premiere section immediatement, meme avant tout StartCommand
    // -- l'arrangeur aurait fait du bruit des le lancement du programme.
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_enabled(false);  // etat "arrete", avant meme le premier StartCommand
    orch.set_chord(c_major());
    orch.set_style(build_test_style());

    EXPECT_TRUE(port.sent_events().empty())
        << "Aucune note ne doit sortir tant que l'orchestrateur est desactive";
}

TEST(StyleOrchestrator, SetEnabledTrueRattrapeLeTempsUnManqueApresUnChargementADesactive) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_enabled(false);
    orch.set_chord(c_major());
    orch.set_style(build_test_style());
    ASSERT_TRUE(port.sent_events().empty());

    orch.set_enabled(true);  // equivalent du premier StartCommand

    bool found = false;
    for (const auto& ev : port.sent_events()) {
        if (ev.channel == 2 && ev.is_note_on) found = true;
    }
    EXPECT_TRUE(found) << "Le temps 1 manque doit se rattraper des que l'orchestrateur redevient actif";
}

TEST(StyleOrchestrator, SetEnabledTrueDeclencheOnSectionChangedSurLeRattrapage) {
    // Bug reel trouve sur materiel : le dashboard affichait la section en
    // cours vide apres un premier StartCommand (jamais mise a jour) --
    // set_enabled(true) tirait deja les notes du rattrapage mais ne
    // prevenait jamais on_section_changed_, contrairement a
    // switch_to_section qui le fait systematiquement.
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_enabled(false);
    orch.set_chord(c_major());
    orch.set_style(build_test_style());

    std::string last_changed;
    orch.set_on_section_changed([&](const std::string& name) { last_changed = name; });
    ASSERT_TRUE(last_changed.empty()) << "Rien ne doit se declencher tant que desactive";

    orch.set_enabled(true);  // equivalent du premier StartCommand

    EXPECT_FALSE(last_changed.empty())
        << "on_section_changed doit se declencher au rattrapage, pas seulement via switch_to_section";
}

TEST(StyleOrchestrator, SansAccordTenuSeulLaRacineEtLaPercussionContinuent) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_chord_held(false);  // aucun accord confiant au clavier
    orch.set_style(build_test_style());  // basse (ChordRoot) + batterie (Absolute)

    bool bass_found = false, drums_found = false;
    for (const auto& ev : port.sent_events()) {
        if (ev.channel == 2 && ev.is_note_on) bass_found = true;
        if (ev.channel == 10 && ev.is_note_on) drums_found = true;
    }
    EXPECT_TRUE(bass_found) << "La racine (basse) doit continuer meme sans accord tenu";
    EXPECT_TRUE(drums_found) << "La percussion doit toujours continuer";
}

TEST(StyleOrchestrator, SansAccordTenuUneNoteDeCouleurEstSuspendue) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_chord_held(false);

    auto style = std::make_shared<ca::Style>();
    style->beatsPerBar = 4; style->beatUnit = 4; style->ticksPerBeat = 480;
    ca::Section sec; sec.name = "mainA"; sec.barCount = 1;
    ca::Part piano; piano.name = "piano"; piano.midiChannel = 4;
    ca::PatternNote note; note.tick = 0; note.duration = 100; note.pitch = 64;
    note.velocity = 100; note.role = ca::NoteRole::Chord3;  // necessite de connaitre l'accord
    piano.notes.push_back(note);
    sec.parts.push_back(piano);
    style->sections.push_back(sec);

    orch.set_style(style);

    bool piano_found = std::any_of(port.sent_events().begin(), port.sent_events().end(),
        [](const auto& ev) { return ev.channel == 4 && ev.is_note_on; });
    EXPECT_FALSE(piano_found) << "Une note de tierce doit etre suspendue sans accord tenu";
}

TEST(StyleOrchestrator, CurrentBeatInBarSuitLaPositionReelleEnTicks) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_test_style());  // 480 ticks/temps, 4/4 -> 1920 ticks/mesure
    EXPECT_EQ(orch.current_beat_in_bar(), 0);

    orch.tick(480);  // avance d'exactement un temps
    EXPECT_EQ(orch.current_beat_in_bar(), 1);

    orch.tick(480 * 3);  // avance de 3 temps de plus -> retour au temps 0 (mesure suivante)
    EXPECT_EQ(orch.current_beat_in_bar(), 0);
}

TEST(StyleOrchestrator, TicksUntilNextBarDecroitPuisRepasseAZero) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_test_style());  // 1920 ticks/mesure
    EXPECT_EQ(orch.ticks_until_next_bar(), 0) << "Au tout debut, deja exactement sur une limite de mesure";

    orch.tick(500);
    EXPECT_EQ(orch.ticks_until_next_bar(), 1420);

    orch.tick(1420);  // atteint exactement la limite de mesure suivante
    EXPECT_EQ(orch.ticks_until_next_bar(), 0) << "Pile sur la limite -- 0, pas besoin d'attendre une mesure de plus";
}

TEST(StyleOrchestrator, RequestPendantUnFillEnCoursEstMiseEnFileEtNInterrompRienImmediatement) {
    // Reproduit exactement le scenario de conception : MainA joue, un clic
    // sur MainB declenche fillAB (transition), et PENDANT que fillAB joue
    // encore, un second clic sur MainC est enregistre. La requete vers C
    // ne doit RIEN changer avant que fillAB ait naturellement fini.
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_three_main_style());  // demarre sur "mainA"
    ASSERT_EQ(orch.current_section(), "mainA");

    orch.request_section("fillAB", /*once=*/true, /*return_to=*/"mainB");
    orch.tick(1920);  // bascule vers fillAB
    ASSERT_EQ(orch.current_section(), "fillAB");

    // Deuxieme demande PENDANT que fillAB joue encore (avant sa propre fin).
    orch.request_section("fillBC", /*once=*/true, /*return_to=*/"mainC");

    // fillAB ne doit PAS etre interrompu par cette nouvelle demande : il
    // doit terminer sa propre mesure normalement, atterrir sur mainB.
    orch.tick(1920);
    EXPECT_EQ(orch.current_section(), "mainB")
        << "fillAB doit terminer naturellement sur mainB avant tout enchainement vers C";
}

TEST(StyleOrchestrator, RequeteEnFileSApplideApresLeRetourNaturelDuFillPrecedent) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_three_main_style());

    orch.request_section("fillAB", /*once=*/true, /*return_to=*/"mainB");
    orch.tick(1920);  // -> fillAB
    orch.request_section("fillBC", /*once=*/true, /*return_to=*/"mainC");
    orch.tick(1920);  // fillAB termine naturellement -> mainB (verifie ci-dessus)
    ASSERT_EQ(orch.current_section(), "mainB");

    // La requete mise en file doit s'appliquer a la limite de mesure SUIVANTE.
    orch.tick(1920);
    EXPECT_EQ(orch.current_section(), "fillBC")
        << "La requete mise en file doit s'appliquer une fois mainB atteint";

    orch.tick(1920);  // fillBC termine naturellement -> mainC
    EXPECT_EQ(orch.current_section(), "mainC");
}

TEST(StyleOrchestrator, SeuleLaRequeteLaPlusRecenteEstConserveeEnFile) {
    // Si l'utilisateur enchaine plusieurs clics avant la fin du Fill en
    // cours, seule la DERNIERE demande doit survivre -- pas une file de
    // plusieurs requetes empilees.
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_three_main_style());

    orch.request_section("fillAB", /*once=*/true, /*return_to=*/"mainB");
    orch.tick(1920);  // -> fillAB

    orch.request_section("mainA");         // premiere demande en file (ecrasee ensuite)
    orch.request_section("fillBC", /*once=*/true, /*return_to=*/"mainC");  // la derniere doit gagner

    orch.tick(1920);  // fillAB -> mainB (naturel)
    ASSERT_EQ(orch.current_section(), "mainB");
    orch.tick(1920);  // applique la requete en file -- doit etre fillBC, pas mainA
    EXPECT_EQ(orch.current_section(), "fillBC");
}

TEST(StyleOrchestrator, ArretMisEnFilePendantUnFillNInterromptRienImmediatement) {
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_three_main_style());

    bool stop_callback_called = false;
    orch.set_on_stop_requested([&] { stop_callback_called = true; });

    orch.request_section("fillAB", /*once=*/true, /*return_to=*/"mainB");
    orch.tick(1920);  // -> fillAB
    orch.request_stop_at_bar_boundary();

    orch.tick(1920);  // fillAB doit terminer naturellement sur mainB, PAS s'arreter ici
    EXPECT_EQ(orch.current_section(), "mainB");
    EXPECT_FALSE(orch.stopped()) << "L'arret ne doit pas couper court le Fill en cours";
    EXPECT_FALSE(stop_callback_called);

    orch.tick(1920);  // l'arret mis en file s'applique maintenant
    EXPECT_TRUE(orch.stopped());
    EXPECT_TRUE(stop_callback_called);
}

TEST(StyleOrchestrator, RequeteEnFileAbandonneeSiLeRetourNaturelEstUnArretComplet) {
    // Cas limite volontairement simplifie (voir commentaire dans
    // handle_bar_boundary) : si le Fill/Ending en cours se termine par un
    // arret complet (pas de return_to), toute requete mise en file est
    // abandonnee plutot que de "ressusciter" la lecture.
    arranger::midi_io::FakeMidiPort port;
    StyleOrchestrator orch(port);
    orch.set_chord(c_major());
    orch.set_style(build_three_main_style());

    orch.request_section("fillAB", /*once=*/true, /*return_to=*/"");  // pas de retour -> arret naturel
    orch.tick(1920);  // -> fillAB
    orch.request_section("mainC");  // mise en file pendant fillAB

    orch.tick(1920);  // fillAB termine sans retour -> arret complet
    EXPECT_TRUE(orch.stopped());

    orch.tick(1920);  // la requete en file ne doit PAS ressusciter la lecture
    EXPECT_TRUE(orch.stopped()) << "Une requete en file ne doit pas annuler un arret naturel deja engage";
}
