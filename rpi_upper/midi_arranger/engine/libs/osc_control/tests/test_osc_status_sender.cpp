#include <gtest/gtest.h>
#include <lo/lo.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <vector>

#include "osc_control/osc_status_sender.hpp"

using namespace arranger::osc_control;

namespace {

struct ReceivedMessage {
    std::string address;
    std::string types;
};

class RawMessageCollector {
public:
    void add(const std::string& address, const std::string& types) {
        std::lock_guard<std::mutex> lock(mutex_);
        messages_.push_back({address, types});
        cv_.notify_all();
    }

    bool wait_for_count(std::size_t count, std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, timeout, [&] { return messages_.size() >= count; });
    }

    std::vector<ReceivedMessage> messages() {
        std::lock_guard<std::mutex> lock(mutex_);
        return messages_;
    }

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<ReceivedMessage> messages_;
};

int catch_all_handler(const char* path, const char* types, lo_arg**, int, lo_message, void* user_data) {
    static_cast<RawMessageCollector*>(user_data)->add(path, types);
    return 0;
}

}  // namespace

TEST(OscStatusSender, EnvoieLesMessagesDeStatutAttendus) {
    RawMessageCollector collector;
    lo_server_thread receiver = lo_server_thread_new("9405", nullptr);
    ASSERT_NE(receiver, nullptr);
    lo_server_thread_add_method(receiver, nullptr, nullptr, &catch_all_handler, &collector);
    lo_server_thread_start(receiver);

    const int port = 9405;

    {
        OscStatusSender sender("127.0.0.1", port);
        sender.send_transport_state("main");
        sender.send_current_chord("Dm7/G");
        sender.send_tempo(132.0);
        sender.send_instrument_enabled("piano", true);
        sender.send_current_beat(2);
        sender.send_style_tempo(96.0);
    }

    ASSERT_TRUE(collector.wait_for_count(6, std::chrono::seconds(2)));
    auto messages = collector.messages();
    ASSERT_EQ(messages.size(), 6u);

    EXPECT_EQ(messages[0].address, "/arrangeur/status/transport_state");
    EXPECT_EQ(messages[0].types, "s");
    EXPECT_EQ(messages[1].address, "/arrangeur/status/chord");
    EXPECT_EQ(messages[1].types, "s");
    EXPECT_EQ(messages[2].address, "/arrangeur/status/tempo");
    EXPECT_EQ(messages[2].types, "f");
    EXPECT_EQ(messages[3].address, "/arrangeur/status/instrument");
    EXPECT_EQ(messages[3].types, "si");
    EXPECT_EQ(messages[4].address, "/arrangeur/status/beat");
    EXPECT_EQ(messages[4].types, "i");
    EXPECT_EQ(messages[5].address, "/arrangeur/status/style_tempo");
    EXPECT_EQ(messages[5].types, "f");

    lo_server_thread_stop(receiver);
    lo_server_thread_free(receiver);
}
