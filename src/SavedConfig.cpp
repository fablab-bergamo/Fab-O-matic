#include <optional>
#include <algorithm>
#include <mutex>

#include <ArduinoJson.h>
#include <EEPROM.h>

#include "Logging.hpp"
#include "SavedConfig.hpp"
#include "conf.hpp"
#include "secrets.hpp"

namespace fabomatic
{
  // Define the static variables
  std::string SavedConfig::json_buffer;
  std::mutex SavedConfig::buffer_mutex;

  auto SavedConfig::setMachineID(MachineID id) -> void
  {
    machine_id = std::to_string(id);
  }
  auto SavedConfig::getMachineID() const -> MachineID
  {
    return MachineID(std::atoi(machine_id.c_str()));
  }

  auto SavedConfig::setMachineName(const std::string &name) -> void
  {
    auto len = std::min<size_t>(name.size(), conf::common::STR_MAX_LENGTH);
    // Do not cut a multi-byte UTF-8 character in the middle
    while (len > 0 && len < name.size() && (static_cast<uint8_t>(name[len]) & 0xC0) == 0x80)
    {
      len--;
    }
    machine_name = name.substr(0, len);
  }

  auto SavedConfig::SaveMachineName(const std::string &name) -> bool
  {
    auto config = LoadFromEEPROM().value_or(DefaultConfig());
    config.setMachineName(name);
    return config.SaveToEEPROM();
  }

  auto SavedConfig::SaveMachineID(MachineID id) -> bool
  {
    auto config = LoadFromEEPROM().value_or(DefaultConfig());
    if (config.getMachineID().id != id.id)
    {
      // The saved name belongs to the previous machine
      config.machine_name.clear();
    }
    config.setMachineID(id);
    return config.SaveToEEPROM();
  }

  auto SavedConfig::DefaultConfig() -> SavedConfig
  {
    SavedConfig config;

    // Wifi
    config.ssid = secrets::credentials::ssid;
    config.password = secrets::credentials::password;

    // MQTT
    config.mqtt_server = conf::mqtt::mqtt_server;
    config.mqtt_user = secrets::credentials::mqtt_user;
    config.mqtt_password = secrets::credentials::mqtt_password;

    // MQTT Switch
    config.mqtt_switch_topic = conf::mqtt::mqtt_switch_topic;

    // Machine
    config.setMachineID(conf::default_config::machine_id);
    config.magic_number = MAGIC_NUMBER;
    config.disablePortal = false;

    return config;
  }

  auto SavedConfig::DefaultConfigKeepingMachineID() -> SavedConfig
  {
    auto defaults = DefaultConfig();
    // LoadFromEEPROM() gives the saved ID back even when the other settings come from a newer layout
    if (const auto saved = LoadFromEEPROM(); saved.has_value() && saved.value().getMachineID().isAssigned())
    {
      defaults.setMachineID(saved.value().getMachineID());
    }
    return defaults;
  }

  auto SavedConfig::LoadFromEEPROM() -> std::optional<SavedConfig>
  {
    std::lock_guard<std::mutex> lock(SavedConfig::buffer_mutex);
    SavedConfig::json_buffer.resize(JSON_DOC_SIZE);
    std::fill(SavedConfig::json_buffer.begin(), SavedConfig::json_buffer.begin() + SavedConfig::json_buffer.size(), '\0');

    if (!EEPROM.begin(JSON_DOC_SIZE))
    {
      ESP_LOGE(TAG, "SavedConfig::LoadFromEEPROM() : EEPROM.begin failed");
      return std::nullopt;
    }

    for (auto i = 0; i < SavedConfig::json_buffer.size(); i++)
    {
      char c = EEPROM.readChar(i);
      SavedConfig::json_buffer.at(i) = c;
      if (c == '\0')
      {
        break;
      }
    }

    auto reply = fromJsonDocument(SavedConfig::json_buffer);
    if (!reply.has_value())
    {
      ESP_LOGW(TAG, "Failed to load config from EEPROM");
      return std::nullopt;
    }
    if (reply.value().magic_number > MAGIC_NUMBER)
    {
      ESP_LOGW(TAG, "Found different more recent settings version in EEPROM (%d vs. %d), using defaults but keeping the machine ID.", reply.value().magic_number, MAGIC_NUMBER);
      // Which machine the board drives does not depend on the firmware: a downgrade must not change it
      auto defaults = DefaultConfig();
      if (const auto saved_id = reply.value().getMachineID(); saved_id.isAssigned())
      {
        defaults.setMachineID(saved_id);
      }
      return defaults;
    }
    return reply.value();
  }

  auto SavedConfig::toJsonDocument() const -> JsonDocument
  {
    JsonDocument doc;
    magic_number = MAGIC_NUMBER;
    doc["disablePortal"] = disablePortal;
    doc["bootCount"] = bootCount;
    doc["ssid"] = ssid;
    doc["password"] = password;
    doc["mqtt_server"] = mqtt_server;
    doc["mqtt_user"] = mqtt_user;
    doc["mqtt_password"] = mqtt_password;
    doc["mqtt_switch_topic"] = mqtt_switch_topic;
    doc["machine_id"] = machine_id;
    doc["machine_name"] = machine_name;
    doc["magic_number"] = magic_number;
    auto json_elem = doc.createNestedArray("cached_cards");
    for (auto idx = 0; idx < cachedRfid.size(); idx++)
    {
      const auto &entry = cachedRfid[idx];
      if (entry.uid != 0) // Skip empty entries
      {
        auto obj = json_elem.createNestedObject();
        obj["uid"] = entry.uid;
        obj["level"] = static_cast<uint8_t>(entry.level);
      }
    }

    message_buffer.toJson(doc, "message_buffer");

    return doc;
  }

  auto SavedConfig::fromJsonDocument(const std::string &json_text) -> std::optional<SavedConfig>
  {
    SavedConfig config;
    JsonDocument doc;

    const auto result = deserializeJson(doc, json_text);
    if (result != DeserializationError::Ok)
    {
      ESP_LOGE(TAG, "fromJsonDocument() : deserializeJson failed with code %s", result.c_str());
      return std::nullopt;
    }

    // Now map the JSON to the struct
    config.disablePortal = doc["disablePortal"];
    config.bootCount = doc["bootCount"];
    config.ssid = doc["ssid"].as<std::string>();
    config.password = doc["password"].as<std::string>();
    config.mqtt_server = doc["mqtt_server"].as<std::string>();
    config.mqtt_user = doc["mqtt_user"].as<std::string>();
    config.mqtt_password = doc["mqtt_password"].as<std::string>();
    config.mqtt_switch_topic = doc["mqtt_switch_topic"].as<std::string>();
    config.machine_id = doc["machine_id"].as<std::string>();
    config.magic_number = doc["magic_number"];

    // Added in layout 0x52: settings saved by an older firmware have no name
    if (doc["machine_name"].is<const char *>())
    {
      config.setMachineName(doc["machine_name"].as<std::string>());
    }

    auto idx = 0;
    for (const auto &elem : doc["cached_cards"].as<JsonArray>())
    {
      const auto level = static_cast<FabUser::UserLevel>(elem["level"].as<uint8_t>());
      config.cachedRfid.set_at(idx, elem["uid"], level);
      idx++;
    }

    while (idx < conf::rfid_tags::CACHE_LEN)
    {
      config.cachedRfid.set_at(idx, card::INVALID, FabUser::UserLevel::Unknown);
      idx++;
    }

    if (config.magic_number >= 0x51)
    {
      auto mb = doc["message_buffer"];
      auto loaded = Buffer::fromJsonElement(mb);
      if (loaded)
      {
        config.message_buffer = loaded.value();
      }
    }

    ESP_LOGD(TAG, "fromJsonDocument() : data deserialized successfully");

    return config;
  }

  auto SavedConfig::SaveToEEPROM() const -> bool
  {
    std::lock_guard<std::mutex> lock(SavedConfig::buffer_mutex);
    json_buffer.resize(JSON_DOC_SIZE);
    std::fill(SavedConfig::json_buffer.begin(), SavedConfig::json_buffer.begin() + SavedConfig::json_buffer.size(), '\0');

    if (!EEPROM.begin(JSON_DOC_SIZE))
    {
      ESP_LOGE(TAG, "SavedConfig::SaveToEEPROM() : EEPROM.begin failed");
      return false;
    }

    const auto &doc = toJsonDocument();

    // A truncated JSON text cannot be read back: the whole configuration would be lost at next boot
    if (const auto needed = measureJson(doc); needed > MAX_JSON_SIZE)
    {
      ESP_LOGE(TAG, "SavedConfig::SaveToEEPROM() : configuration is too large (%zu > %zu bytes), not saved", needed, MAX_JSON_SIZE);
      return false;
    }

    serializeJson(doc, SavedConfig::json_buffer);

    json_buffer.resize(JSON_DOC_SIZE); // Ensure the buffer is the correct size as serialize may have resized it

    for (auto i = 0; i < JSON_DOC_SIZE; i++)
    {
      const char c = SavedConfig::json_buffer[i];
      EEPROM.writeChar(i, c);
      if (c == '\0')
      {
        break;
      }
    }

    auto result = EEPROM.commit();

    if (result)
    {
      ESP_LOGD(TAG, "EEPROM commit success");
      return result;
    }

    ESP_LOGE(TAG, "EEPROM commit failure");
    return false;
  }

  auto SavedConfig::jsonSize() const -> size_t
  {
    return measureJson(toJsonDocument());
  }

  auto SavedConfig::toString() const -> std::string
  {
    const auto &doc = toJsonDocument();
    std::string result;
    serializeJsonPretty(doc, result);
    return result;
  }

  auto SavedConfig::IncrementBootCount() -> size_t
  {
    auto config = LoadFromEEPROM().value_or(DefaultConfig());
    config.bootCount++;
    if (!config.SaveToEEPROM())
    {
      ESP_LOGE(TAG, "Failed to save boot count to EEPROM");
    }
    return config.bootCount;
  }
} // namespace fabomatic
