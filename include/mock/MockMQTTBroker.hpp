#ifndef MOCK_MOCKMQTTBROKER_HPP_
#define MOCK_MOCKMQTTBROKER_HPP_

#include <mutex>
#include <functional>
#include <queue>
#include <string>

#include <cstdint>

#include "BaseRfidWrapper.hpp"
#include "sMQTTBroker.h"

namespace fabomatic
{
  /// @brief This class implements an MQTT broker with predefined responses to FabBackend requests.
  class MockMQTTBroker final : public sMQTTBroker
  {
  public:
    MockMQTTBroker() = default;

    auto isRunning() const -> bool;
    auto start() -> void;
    auto onEvent(sMQTTEvent *event) -> bool override;
    auto defaultReplies(const std::string &query) const -> std::string;

    /// @brief Machine given to a board which announces itself without one
    static constexpr uint16_t ASSIGNED_MACHINE_ID = 1;

    /// @brief Plays the backend for a board without a machine: builds the request giving it a machine
    /// @param topic topic of the received message
    /// @param query received message
    /// @return the assign request to publish on the request topic of the board, or an empty
    ///         string if the message is not the alive message of a board without a machine
    auto assignRequest(const std::string &topic, const std::string &query) const -> std::string;

    /// @brief set the reply generation function. May be called from a different thread
    /// @param callback
    auto configureReplies(std::function<const std::string(const std::string &, const std::string &)> callback) -> void;

    auto processQueries() -> size_t;

    auto mainLoop() -> void;
    auto generateReplies(bool enabled) -> void;

  private:
    std::mutex mutex;
    std::string topic{""};
    std::string payload{""};
    struct query
    {
      std::string source_topic{""};
      std::string source_query{""};
      std::string reply_topic{""};
    };
    std::queue<query> queries{};

    std::function<const std::string(const std::string &, const std::string &)> callback = [this](const std::string &topic, const std::string &query)
    { return defaultReplies(query); };

    bool is_running{false};
    bool generate_replies{true};
  };
} // namespace fabomatic
#endif // MOCK_MOCKMQTTBROKER_HPP_