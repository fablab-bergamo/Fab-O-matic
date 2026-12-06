#ifndef SAVEDCONFIG_HPP_
#define SAVEDCONFIG_HPP_

#include <cstdint>
#include <optional>
#include <string>
#include <mutex>

#include <EEPROM.h>
#include <ArduinoJson.h>

#include "MachineConfig.hpp"
#include "conf.hpp"
#include "CachedCards.hpp"
#include "BufferedMsg.hpp"

namespace fabomatic
{
  /// @brief Facility to load or save data from Flash
  class SavedConfig
  {
  private:
    static constexpr auto JSON_DOC_SIZE = 4096;
    static_assert(JSON_DOC_SIZE > (conf::common::STR_MAX_LENGTH * 8 + sizeof(bool) + sizeof(size_t) + sizeof(CachedCards) + (sizeof(Buffer) + 40) * 40), "JSON_DOC_SIZE must be larger than SavedConfig size in JSON");
    static std::string json_buffer;
    static std::mutex buffer_mutex;

    /// @brief Serialize the current configuration into a JsonDocument
    /// @return JsonDocument
    [[nodiscard]] auto toJsonDocument() const -> JsonDocument;

    /// @brief Deserialize a JsonDocument into a SavedConfig
    /// @param json_text json document as string to be deserialized
    /// @return std::nullopt if the document is invalid, or a valid SavedConfig
    [[nodiscard]] static auto fromJsonDocument(const std::string &json_text) -> std::optional<SavedConfig>;

  public:
    /// @brief Version of the persisted layout: increment when changing the persisted fields.
    /// @note Settings saved by an older version are still loaded (fields they lack keep their
    ///       default value); settings saved by a newer version are replaced by the defaults,
    ///       except the machine ID which is always kept.
    static constexpr auto MAGIC_NUMBER = 0x52;

    /// @brief Largest JSON text which fits in the flash area (one byte is kept for the terminator)
    static constexpr size_t MAX_JSON_SIZE = JSON_DOC_SIZE - 1;

    // Magic number to check if the EEPROM is initialized
    mutable uint8_t magic_number{0};

    /// @brief list of cached RFID cards
    CachedCards cachedRfid;

    /// @brief WiFi SSID
    std::string ssid{""};

    /// @brief WiFi password
    std::string password{""};

    /// @brief MQTT server
    std::string mqtt_server{""};

    /// @brief MQTT username
    std::string mqtt_user{""};

    /// @brief MQTT password
    std::string mqtt_password{""};

    /// @brief MQTT topic for mqtt switch (if available)
    std::string mqtt_switch_topic{""};

    /// @brief Machine ID connected to the board
    /// @details This is a string to allow for easier integration with WiFiManager parameter
    std::string machine_id{""};

    /// @brief Last machine name received from the backend, shown at boot until the backend answers
    /// @details Empty if the backend never answered: the compile-time default name is used then.
    std::string machine_name{""};

    /// @brief number of boot cycles
    size_t bootCount{0};

    /// @brief if true, the FORCE_OPEN_PORTAL flag will be ignored
    bool disablePortal{false};

    Buffer message_buffer;

    /// @brief Allow compiler-time construction
    SavedConfig() = default;

    /// @brief Saves the configuration to EEPROM
    /// @return true if successful, false if the write failed or the configuration exceeds
    ///         MAX_JSON_SIZE (nothing is written then, the previous contents stay valid)
    auto SaveToEEPROM() const -> bool;

    /// @brief Size of the configuration once serialized as JSON text, to compare with MAX_JSON_SIZE
    [[nodiscard]] auto jsonSize() const -> size_t;

    /// @brief Sets the machine ID (converting to string)
    auto setMachineID(MachineID id) -> void;

    /// @brief Gets the machine ID (converting from string)
    [[nodiscard]] auto getMachineID() const -> MachineID;

    /// @brief Sets the machine name, shortened to conf::common::STR_MAX_LENGTH bytes if needed
    auto setMachineName(const std::string &name) -> void;

    /// @brief Persists the machine name in the saved configuration, leaving the other settings untouched
    /// @return true if the name is saved
    [[nodiscard]] static auto SaveMachineName(const std::string &name) -> bool;

    /// @brief Persists the machine ID in the saved configuration, leaving the other settings untouched
    /// @details The saved machine name is dropped when the ID changes: it belongs to the previous machine.
    /// @return true if the ID is saved
    [[nodiscard]] static auto SaveMachineID(MachineID id) -> bool;

    /// @brief Returns a json-prettified fragment for logging
    [[nodiscard]] auto toString() const -> std::string;

    /// @brief Loads the configuration from EEPROM
    /// @return std::nullopt if unreadable, SavedConfig otherwise. Settings saved by a newer revision
    ///         come back as the default configuration with the saved machine ID.
    [[nodiscard]] static auto LoadFromEEPROM() -> std::optional<SavedConfig>;

    /// @brief Returns the default configuration built from conf.hpp and secrets.hpp
    [[nodiscard]] static auto DefaultConfig() -> SavedConfig;

    /// @brief Returns the default configuration, with the machine ID saved in flash if the board has one
    /// @details Which machine the board drives is not a setting to reset: it is used wherever the saved
    ///          settings are replaced by the defaults, except the factory reset which clears it on purpose.
    [[nodiscard]] static auto DefaultConfigKeepingMachineID() -> SavedConfig;

    /// @brief Increments the boot count and saves it to EEPROM
    [[maybe_unused]] static auto IncrementBootCount() -> size_t;
  };

} // namespace fabomatic
#endif // SAVEDCONFIG_HPP_