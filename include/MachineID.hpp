#ifndef MACHINE_ID_HPP
#define MACHINE_ID_HPP

#include <cstdint>

/// @brief Classification of the machine
/// @note No logic depend on it at the moment
enum class MachineType : uint8_t
{
  Invalid = 0,
  Printer3D = 1,
  Laser = 2,
  Cnc = 3,
  PrinterResin = 4,
  Other = 5
};

/// @brief The unique machine identifier for the backend
struct MachineID
{
  /// @brief ID of a board which has not been given a machine yet
  static constexpr uint16_t NOT_ASSIGNED = 0;

  uint16_t id;

  /// @brief True if the board has been given a machine
  [[nodiscard]] constexpr auto isAssigned() const -> bool { return id != NOT_ASSIGNED; }

  constexpr MachineID() : id(0) {}
  constexpr MachineID(uint16_t id) : id(id) {}
  // Add conversion operator to uint16_t to use in print, streams...
  constexpr operator uint16_t() const { return id; }
};

#endif // MACHINE_ID_HPP