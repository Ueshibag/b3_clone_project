# cadenza_core (vendored, GPLv3) -- see README.md and NOTICE in this
# directory. Mirrors upstream Cadenza's own add_library(cadenza_core ...)
# file list exactly (https://github.com/Piskocis/Cadenza, CMakeLists.txt).
#
# Pure C++20, no JUCE, no FluidSynth dependency -- confirmed by building
# this exact file set standalone on Linux (GCC 13.3.0) with zero Windows-
# specific code found anywhere in Source/ (verified: no windows.h, no
# _WIN32, no __declspec references in this tree).

add_library(cadenza_core STATIC
    Source/ApplicationState.cpp
    Source/BridgeRouter.cpp
    Source/Json/Json.cpp
    Source/Midi/ChordRecognizer.cpp
    Source/Midi/ChordTypes.cpp
    Source/Midi/ArrangerMidiRouter.cpp
    Source/Midi/LiveMelodyVoice.cpp
    Source/Midi/RightHand.cpp
    Source/Midi/MidiControlMap.cpp
    Source/Midi/GmInstruments.cpp
    Source/Arranger/Style.cpp
    Source/Arranger/PatternNoteMerge.cpp
    Source/Arranger/StyleLibraryIndex.cpp
    Source/Arranger/StyleLoader.cpp
    Source/Arranger/StyParser.cpp
    Source/Arranger/PatternTransposer.cpp
    Source/Arranger/DrumKeyMap.cpp
    Source/Arranger/StyleRecorder.cpp
    Source/Arranger/RuntimePlayback.cpp
    Source/Arranger/PlaybackDiagnostics.cpp
    Source/Arranger/Song.cpp
    Source/Arranger/SongLoader.cpp
    Source/Arranger/SongPlayer.cpp
    Source/Arranger/SectionButtons.cpp
    Source/Arranger/SectionFlow.cpp
    Source/Arranger/SectionChangeQueue.cpp
    Source/Arranger/StyleChangeQueue.cpp
    Source/Audio/MidiChannel.cpp
    Source/Audio/MixerModel.cpp
    Source/Audio/MasterCompressor.cpp
    Source/Audio/PolishedMaster.cpp
    Source/Audio/VoiceMap.cpp
    Source/Audio/Transport.cpp
    Source/Audio/TransportCommandMailbox.cpp
    Source/Audio/ChordAnalysis.cpp
    Source/Settings/SettingsStore.cpp
    Source/UI/StylePartBarWorkflow.cpp
    Source/UI/StylePartNoteWorkflow.cpp
    Source/UI/StylePartPianoRollGeometry.cpp
    Source/UI/FirstLaunchChecklist.cpp
)

target_include_directories(cadenza_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

target_compile_features(cadenza_core PUBLIC cxx_std_20)

# sty-to-cstyle -- utilise par scripts/generate_styles_catalog.py pour
# extraire canaux/percussion/instruments d'un .sty brut, sans passer par
# l'ancien workflow de conversion manuel (retire du depot, voir
# decisions.md pour l'historique). Pur C++, ne
# depend que de cadenza_core (comme a l'origine, voir CMakeLists.txt de
# Cadenza upstream).
add_executable(sty-to-cstyle
    tools/sty-converter/main.cpp
)
target_link_libraries(sty-to-cstyle PRIVATE cadenza_core)
