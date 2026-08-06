#include <gtest/gtest.h>

#include "metronome/bar_timing.hpp"

using namespace arranger::metronome;
using Clock = std::chrono::steady_clock;

TEST(NextBarBoundary, RenvoieReferenceStartSiNowAnterieur) {
    auto ref = Clock::now();
    auto now = ref - std::chrono::milliseconds(500);
    EXPECT_EQ(next_bar_boundary(ref, 120.0, 4, now), ref);
}

TEST(NextBarBoundary, RenvoieNowSiExactementSurUneMesure) {
    // 120 bpm, 4 temps -> 2000ms par mesure. now = ref + 4000ms = debut de la 3e mesure.
    auto ref = Clock::now();
    auto now = ref + std::chrono::milliseconds(4000);
    EXPECT_EQ(next_bar_boundary(ref, 120.0, 4, now), now);
}

TEST(NextBarBoundary, RenvoieLeDebutDeLaMesureSuivanteSiEnPleinMilieu) {
    // 120 bpm, 4 temps -> 2000ms/mesure. now = ref + 2500ms (en pleine 2e mesure)
    // -> prochaine mesure a ref + 4000ms.
    auto ref = Clock::now();
    auto now = ref + std::chrono::milliseconds(2500);
    auto result = next_bar_boundary(ref, 120.0, 4, now);
    auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(result - ref).count();
    EXPECT_EQ(diff, 4000);
}

TEST(NextBarBoundary, FonctionneEnMesureA3Temps) {
    // 120 bpm, 3 temps -> 1500ms/mesure. now = ref + 1600ms -> prochaine mesure a 3000ms.
    auto ref = Clock::now();
    auto now = ref + std::chrono::milliseconds(1600);
    auto result = next_bar_boundary(ref, 120.0, 3, now);
    auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(result - ref).count();
    EXPECT_EQ(diff, 3000);
}

TEST(NextBarBoundary, TempoInvalideLeveUneException) {
    auto ref = Clock::now();
    EXPECT_THROW((void)next_bar_boundary(ref, 0.0, 4, ref), std::invalid_argument);
    EXPECT_THROW((void)next_bar_boundary(ref, -10.0, 4, ref), std::invalid_argument);
}

TEST(NextBarBoundary, BeatsParMesureInvalideLeveUneException) {
    auto ref = Clock::now();
    EXPECT_THROW((void)next_bar_boundary(ref, 120.0, 0, ref), std::invalid_argument);
}

// --- current_beat_index ------------------------------------------------------

TEST(CurrentBeatIndex, RenvoieZeroAvantLaReference) {
    auto ref = Clock::now();
    auto now = ref - std::chrono::milliseconds(500);
    EXPECT_EQ(current_beat_index(ref, 120.0, 4, now), 0);
}

TEST(CurrentBeatIndex, RenvoieZeroExactementSurLaReference) {
    auto ref = Clock::now();
    EXPECT_EQ(current_beat_index(ref, 120.0, 4, ref), 0);
}

TEST(CurrentBeatIndex, ProgresseTempsParTemps) {
    // 120 bpm -> 500ms/temps. now=ref+1200ms -> 2 temps ecoules -> index 2.
    auto ref = Clock::now();
    auto now = ref + std::chrono::milliseconds(1200);
    EXPECT_EQ(current_beat_index(ref, 120.0, 4, now), 2);
}

TEST(CurrentBeatIndex, ReboucleAuDebutDeLaMesureSuivante) {
    // 120 bpm, 4/4 -> 500ms/temps. now=ref+2500ms -> 5 temps ecoules (0,1,2,3,4)
    // -> 5 mod 4 = 1 (on est sur le 2e temps de la 2e mesure).
    auto ref = Clock::now();
    auto now = ref + std::chrono::milliseconds(2500);
    EXPECT_EQ(current_beat_index(ref, 120.0, 4, now), 1);
}

TEST(CurrentBeatIndex, FonctionneEnMesureA3Temps) {
    // 120 bpm, 3/4 -> 500ms/temps. now=ref+1600ms -> 3 temps ecoules -> 3 mod 3 = 0.
    auto ref = Clock::now();
    auto now = ref + std::chrono::milliseconds(1600);
    EXPECT_EQ(current_beat_index(ref, 120.0, 3, now), 0);
}

TEST(CurrentBeatIndex, TempoOuMesureInvalideLeveUneException) {
    auto ref = Clock::now();
    EXPECT_THROW((void)current_beat_index(ref, 0.0, 4, ref), std::invalid_argument);
    EXPECT_THROW((void)current_beat_index(ref, 120.0, 0, ref), std::invalid_argument);
}
