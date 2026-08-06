#include <gtest/gtest.h>
#include <lo/lo.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "osc_control/osc_server.hpp"

using namespace arranger::osc_control;

namespace {

// Collecteur thread-safe : le handler d'OscServer est appelé depuis le
// thread interne de liblo, pas depuis le thread de test.
class CommandCollector {
public:
    void operator()(const OscCommand& command) {
        std::lock_guard<std::mutex> lock(mutex_);
        received_.push_back(command);
        cv_.notify_all();
    }

    // Attend jusqu'à `timeout` qu'au moins `count` commandes soient reçues.
    bool wait_for_count(std::size_t count, std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, timeout, [&] { return received_.size() >= count; });
    }

    std::vector<OscCommand> received() {
        std::lock_guard<std::mutex> lock(mutex_);
        return received_;
    }

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<OscCommand> received_;
};

}  // namespace

TEST(OscServer, RecoitEtParseDesCommandesReellesEnLoopback) {
    CommandCollector collector;
    OscServer server(/*port=*/9401, [&](const OscCommand& cmd) { collector(cmd); });

    ASSERT_EQ(server.port(), 9401);
    const std::string port_str = std::to_string(server.port());

    lo_address client = lo_address_new("127.0.0.1", port_str.c_str());
    ASSERT_NE(client, nullptr);

    lo_send(client, "/arrangeur/start", "");
    lo_send(client, "/arrangeur/tempo", "f", 140.5f);
    lo_send(client, "/arrangeur/style/select", "s", "jazz_swing_medium");
    lo_send(client, "/arrangeur/instrument/toggle", "si", "piano", 0);

    ASSERT_TRUE(collector.wait_for_count(4, std::chrono::seconds(2)))
        << "Les commandes OSC n'ont pas toutes été reçues à temps";

    auto received = collector.received();
    ASSERT_EQ(received.size(), 4u);
    OscCommand expected_start(StartCommand{});
    OscCommand expected_tempo(SetTempoCommand{140.5});
    OscCommand expected_style(SelectStyleCommand{"jazz_swing_medium"});
    OscCommand expected_toggle(ToggleInstrumentCommand{"piano", false});
    EXPECT_EQ(received[0], expected_start);
    EXPECT_EQ(received[1], expected_tempo);
    EXPECT_EQ(received[2], expected_style);
    EXPECT_EQ(received[3], expected_toggle);

    lo_address_free(client);
}

TEST(OscServer, MessageMalformeIgnoreSansPlanterLeServeur) {
    CommandCollector collector;
    OscServer server(9402, [&](const OscCommand& cmd) { collector(cmd); });
    const std::string port_str = std::to_string(server.port());

    lo_address client = lo_address_new("127.0.0.1", port_str.c_str());
    ASSERT_NE(client, nullptr);

    // Adresse inconnue, puis un /tempo avec un type d'argument incorrect.
    lo_send(client, "/arrangeur/inexistant", "s", "peu importe");
    lo_send(client, "/arrangeur/tempo", "s", "pas un nombre");
    // Message valide envoyé ensuite : prouve que le serveur continue de
    // fonctionner normalement après les messages malformés.
    lo_send(client, "/arrangeur/stop", "");

    ASSERT_TRUE(collector.wait_for_count(1, std::chrono::seconds(2)));
    auto received = collector.received();
    ASSERT_EQ(received.size(), 1u);
    EXPECT_EQ(received[0], OscCommand{StopCommand{}});

    lo_address_free(client);
}

TEST(OscServer, DeuxServeursSurPortsDifferentsNInterferentPas) {
    CommandCollector collector_a, collector_b;
    OscServer server_a(9403, [&](const OscCommand& cmd) { collector_a(cmd); });
    OscServer server_b(9404, [&](const OscCommand& cmd) { collector_b(cmd); });
    ASSERT_NE(server_a.port(), server_b.port());

    lo_address client_a = lo_address_new("127.0.0.1", std::to_string(server_a.port()).c_str());
    lo_send(client_a, "/arrangeur/start", "");

    ASSERT_TRUE(collector_a.wait_for_count(1, std::chrono::seconds(2)));
    EXPECT_EQ(collector_a.received().size(), 1u);
    // Le serveur B ne doit rien avoir reçu.
    EXPECT_FALSE(collector_b.wait_for_count(1, std::chrono::milliseconds(200)));

    lo_address_free(client_a);
}
