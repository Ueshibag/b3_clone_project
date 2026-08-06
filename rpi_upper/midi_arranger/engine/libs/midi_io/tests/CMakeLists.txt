# NOTE : AlsaSequencerPort n'est volontairement PAS testé ici -- il nécessite
# un vrai sous-système ALSA (/dev/snd/seq), absent de tout environnement de
# CI/sandbox. Voir le commentaire de la classe pour la stratégie de
# validation manuelle sur le RPi5 cible.
add_executable(midi_io_tests
    test_alsa_event_parser.cpp
    test_input_dispatch.cpp
    test_midi_port.cpp
    test_event_conversion.cpp
)
target_link_libraries(midi_io_tests PRIVATE midi_io GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(midi_io_tests)
