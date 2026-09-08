#include <gtest/gtest.h>

#include "osc_control/osc_command.hpp"

using namespace arranger::osc_control;

TEST(ParseOscMessage, CommandesSansArgument) {
    EXPECT_EQ(parse_osc_message("/arrangeur/start", {}), OscCommand{StartCommand{}});
    EXPECT_EQ(parse_osc_message("/arrangeur/stop", {}), OscCommand{StopCommand{}});
    EXPECT_EQ(parse_osc_message("/arrangeur/fill", {}), OscCommand{FillCommand{}});
    EXPECT_EQ(parse_osc_message("/arrangeur/break", {}), OscCommand{BreakCommand{}});
}

TEST(ParseOscMessage, Tempo) {
    auto result = parse_osc_message("/arrangeur/tempo", {OscArgument{132.0}});
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, OscCommand{SetTempoCommand{132.0}});
}

TEST(ParseOscMessage, SelectionDeStyle) {
    auto result = parse_osc_message("/arrangeur/style/select", {OscArgument{std::string("jazz_swing_medium")}});
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, OscCommand{SelectStyleCommand{"jazz_swing_medium"}});
}

TEST(ParseOscMessage, ToggleInstrument) {
    auto result = parse_osc_message("/arrangeur/instrument/toggle",
                                     {OscArgument{std::string("piano")}, OscArgument{0.0}});
    ASSERT_TRUE(result.has_value());
    OscCommand expected1(ToggleInstrumentCommand{"piano", false});
    EXPECT_EQ(*result, expected1);

    auto result2 = parse_osc_message("/arrangeur/instrument/toggle",
                                      {OscArgument{std::string("bass")}, OscArgument{1.0}});
    ASSERT_TRUE(result2.has_value());
    OscCommand expected2(ToggleInstrumentCommand{"bass", true});
    EXPECT_EQ(*result2, expected2);
}

TEST(ParseOscMessage, VolumeInstrument) {
    auto result = parse_osc_message("/arrangeur/instrument/volume",
                                     {OscArgument{std::string("guitar")}, OscArgument{0.7}});
    ASSERT_TRUE(result.has_value());
    OscCommand expected(SetInstrumentVolumeCommand{"guitar", 0.7});
    EXPECT_EQ(*result, expected);
}

TEST(ParseOscMessage, VolumeNegativeRenvoieNullopt) {
    auto result = parse_osc_message("/arrangeur/instrument/volume",
                                     {OscArgument{std::string("guitar")}, OscArgument{-0.5}});
    EXPECT_FALSE(result.has_value());
}

TEST(ParseOscMessage, VolumeMaster) {
    auto result = parse_osc_message("/arrangeur/master_volume", {OscArgument{0.9}});
    ASSERT_TRUE(result.has_value());
    OscCommand expected(SetMasterVolumeCommand{0.9});
    EXPECT_EQ(*result, expected);
}

TEST(ParseOscMessage, VolumeMasterNegativeRenvoieNullopt) {
    auto result = parse_osc_message("/arrangeur/master_volume", {OscArgument{-1.0}});
    EXPECT_FALSE(result.has_value());
}

TEST(ParseOscMessage, ChordSustain) {
    auto result = parse_osc_message("/arrangeur/chord_sustain", {OscArgument{1.0}});
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, OscCommand{SetChordSustainCommand{true}});
}

TEST(ParseOscMessage, CommandesMetronomeSansArgument) {
    EXPECT_EQ(parse_osc_message("/arrangeur/metronome/start", {}), OscCommand{MetronomeStartCommand{}});
    EXPECT_EQ(parse_osc_message("/arrangeur/metronome/stop", {}), OscCommand{MetronomeStopCommand{}});
}

TEST(ParseOscMessage, TempoMetronome) {
    auto result = parse_osc_message("/arrangeur/metronome/tempo", {OscArgument{90.0}});
    ASSERT_TRUE(result.has_value());
    OscCommand expected(SetMetronomeTempoCommand{90.0});
    EXPECT_EQ(*result, expected);
}

TEST(ParseOscMessage, MesureMetronomeValide) {
    auto result3 = parse_osc_message("/arrangeur/metronome/meter", {OscArgument{3.0}});
    ASSERT_TRUE(result3.has_value());
    OscCommand expected3(SetMetronomeMeterCommand{3});
    EXPECT_EQ(*result3, expected3);

    auto result4 = parse_osc_message("/arrangeur/metronome/meter", {OscArgument{4.0}});
    ASSERT_TRUE(result4.has_value());
    OscCommand expected4(SetMetronomeMeterCommand{4});
    EXPECT_EQ(*result4, expected4);
}

TEST(ParseOscMessage, MesureMetronomeInvalideRenvoieNullopt) {
    EXPECT_FALSE(parse_osc_message("/arrangeur/metronome/meter", {OscArgument{5.0}}).has_value());
    EXPECT_FALSE(parse_osc_message("/arrangeur/metronome/meter", {OscArgument{2.0}}).has_value());
}

TEST(ParseOscMessage, SelectionIntro) {
    auto cmd = parse_osc_message("/arrangeur/select_intro", {OscArgument{std::string("B")}});
    ASSERT_TRUE(cmd.has_value());
    EXPECT_EQ(*cmd, OscCommand{SelectIntroCommand{"B"}});
}

TEST(ParseOscMessage, SelectionMain) {
    auto cmd = parse_osc_message("/arrangeur/select_main", {OscArgument{std::string("D")}});
    ASSERT_TRUE(cmd.has_value());
    EXPECT_EQ(*cmd, OscCommand{SelectMainCommand{"D"}});
}

TEST(ParseOscMessage, SelectionEnding) {
    auto cmd = parse_osc_message("/arrangeur/select_ending", {OscArgument{std::string("C")}});
    ASSERT_TRUE(cmd.has_value());
    EXPECT_EQ(*cmd, OscCommand{SelectEndingCommand{"C"}});
}

TEST(ParseOscMessage, SelectionSansArgumentRenvoieNullopt) {
    EXPECT_FALSE(parse_osc_message("/arrangeur/select_intro", {}).has_value());
    EXPECT_FALSE(parse_osc_message("/arrangeur/select_main", {}).has_value());
    EXPECT_FALSE(parse_osc_message("/arrangeur/select_ending", {}).has_value());
}

TEST(ParseOscMessage, AdresseInconnueRenvoieNullopt) {
    EXPECT_FALSE(parse_osc_message("/arrangeur/inexistant", {}).has_value());
}

TEST(ParseOscMessage, NombreDArgumentsIncorrectRenvoieNullopt) {
    EXPECT_FALSE(parse_osc_message("/arrangeur/tempo", {}).has_value());
    EXPECT_FALSE(parse_osc_message("/arrangeur/tempo", {OscArgument{1.0}, OscArgument{2.0}}).has_value());
    EXPECT_FALSE(parse_osc_message("/arrangeur/start", {OscArgument{1.0}}).has_value());
}

TEST(ParseOscMessage, TypeDArgumentIncorrectRenvoieNullopt) {
    // /tempo attend un nombre, pas une chaîne.
    EXPECT_FALSE(parse_osc_message("/arrangeur/tempo", {OscArgument{std::string("vite")}}).has_value());
    // /style/select attend une chaîne, pas un nombre.
    EXPECT_FALSE(parse_osc_message("/arrangeur/style/select", {OscArgument{1.0}}).has_value());
}
