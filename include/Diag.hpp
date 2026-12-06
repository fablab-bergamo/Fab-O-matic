#ifndef DIAG_HPP_
#define DIAG_HPP_

/// @brief Read-only board status over TCP, for troubleshooting a board without a serial cable.
/// @details Connect to conf::debug::DIAG_PORT (e.g. "nc BOARD1.local 23"): the board sends
///          its status as text and closes the connection. No command is accepted and no
///          credential or card number is sent.
#include "Tasks.hpp"

namespace fabomatic::Diag
{
  /// @brief Starts listening. Must be called once the network stack is up.
  /// @param hardware_ok result of the hardware initialization, shown in the report
  /// @param scheduler its tasks are listed in the report (how often each one ran, when it runs next)
  auto begin(bool hardware_ok, const Tasks::Scheduler &scheduler) -> void;

  /// @brief Answers a waiting client, if any. Does nothing before begin(). Never blocks.
  auto handle() -> void;
} // namespace fabomatic::Diag

#endif // DIAG_HPP_
