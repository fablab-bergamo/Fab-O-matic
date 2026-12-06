#include <chrono>
#include <string>
#include <functional>
#include <algorithm>

#include <Arduino.h>
#include <unity.h>
#include "SavedConfig.hpp"
#include <AuthProvider.hpp>
#include <FabBackend.hpp>
#include "BoardLogic.hpp"
#include "BufferedMsg.hpp"

using namespace std::chrono_literals;

[[maybe_unused]] static const char *TAG3 = "test_logic";

namespace fabomatic::tests
{
  SavedConfig original;

  void test_defaults(void)
  {
    SavedConfig config;
    auto defaults = SavedConfig::DefaultConfig();
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::MAGIC_NUMBER == defaults.magic_number, "Default config magic number mismatch");

    TEST_ASSERT_TRUE_MESSAGE(defaults.SaveToEEPROM(), "Default config save failed");

    auto result = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result.has_value(), "Loaded config is empty");
    auto loaded = result.value();
    TEST_ASSERT_TRUE_MESSAGE(defaults.ssid == loaded.ssid, "Loaded config ssid mismatch");
    TEST_ASSERT_TRUE_MESSAGE(defaults.password == loaded.password, "Loaded config password mismatch");
    TEST_ASSERT_TRUE_MESSAGE(defaults.mqtt_server == loaded.mqtt_server, "Loaded config mqtt_server mismatch");
    TEST_ASSERT_TRUE_MESSAGE(defaults.mqtt_user == loaded.mqtt_user, "Loaded config mqtt_user mismatch");
    TEST_ASSERT_TRUE_MESSAGE(defaults.mqtt_password == loaded.mqtt_password, "Loaded config mqtt_password mismatch");
    TEST_ASSERT_TRUE_MESSAGE(defaults.mqtt_switch_topic == loaded.mqtt_switch_topic, "Loaded config mqtt_switch_topic mismatch");
    TEST_ASSERT_TRUE_MESSAGE(defaults.machine_id == loaded.machine_id, "Loaded config machine_id mismatch");
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::MAGIC_NUMBER == loaded.magic_number, "Loaded config magic number mismatch");

    // Test set and get methods
    auto id = MachineID(123);
    loaded.setMachineID(id);
    TEST_ASSERT_TRUE_MESSAGE(id == loaded.getMachineID(), "Loaded config machine_id mismatch");
  }

  void test_changes(void)
  {
    auto result1 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result1.has_value(), "Loaded config is empty");
    auto result2 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result2.has_value(), "Loaded config is empty");

    auto &original = result1.value();
    auto &loaded = result2.value();

    loaded.ssid = "a";
    loaded.password = "b";
    loaded.mqtt_server = "c";
    loaded.mqtt_user = "d";
    loaded.mqtt_password = "e";
    loaded.mqtt_switch_topic = "f";
    loaded.machine_id = "9";

    // Save changes
    TEST_ASSERT_TRUE_MESSAGE(loaded.SaveToEEPROM(), "Loaded config save failed");
    result2 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result2.has_value(), "Loaded config is empty");
    auto &saved = result2.value();
    TEST_ASSERT_TRUE_MESSAGE(loaded.ssid == saved.ssid, "Loaded config ssid mismatch");
    TEST_ASSERT_TRUE_MESSAGE(loaded.password == saved.password, "Loaded config password mismatch");
    TEST_ASSERT_TRUE_MESSAGE(loaded.mqtt_server == saved.mqtt_server, "Loaded config mqtt_server mismatch");
    TEST_ASSERT_TRUE_MESSAGE(loaded.mqtt_user == saved.mqtt_user, "Loaded config mqtt_user mismatch");
    TEST_ASSERT_TRUE_MESSAGE(loaded.mqtt_password == saved.mqtt_password, "Loaded config mqtt_password mismatch");
    TEST_ASSERT_TRUE_MESSAGE(loaded.mqtt_switch_topic == saved.mqtt_switch_topic, "Loaded config mqtt_switch_topic mismatch");
    TEST_ASSERT_TRUE_MESSAGE(loaded.machine_id == saved.machine_id, "Loaded config machine_id mismatch");
    TEST_ASSERT_TRUE_MESSAGE(loaded.disablePortal == saved.disablePortal, "Loaded config disablePortal mismatch");
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::MAGIC_NUMBER == saved.magic_number, "Loaded config magic number mismatch");

    // Check that changes have been saved
    TEST_ASSERT_TRUE_MESSAGE(original.ssid != saved.ssid, "Loaded config ssid mismatch");
    TEST_ASSERT_TRUE_MESSAGE(original.password != saved.password, "Loaded config password mismatch");
    TEST_ASSERT_TRUE_MESSAGE(original.mqtt_server != saved.mqtt_server, "Loaded config mqtt_server mismatch");
    TEST_ASSERT_TRUE_MESSAGE(original.mqtt_user != saved.mqtt_user, "Loaded config mqtt_user mismatch");
    TEST_ASSERT_TRUE_MESSAGE(original.mqtt_password != saved.mqtt_password, "Loaded config mqtt_password mismatch");
    TEST_ASSERT_TRUE_MESSAGE(original.mqtt_switch_topic != saved.mqtt_switch_topic, "Loaded config mqtt_switch_topic mismatch");
    TEST_ASSERT_TRUE_MESSAGE(original.machine_id != saved.machine_id, "Loaded config machine_id mismatch");

    // Restore original
    TEST_ASSERT_TRUE_MESSAGE(original.SaveToEEPROM(), "Loaded config save failed");
  }

  void test_rfid_cache()
  {
    auto defaults = SavedConfig::DefaultConfig();
    defaults.SaveToEEPROM();

    TEST_ASSERT_TRUE_MESSAGE(defaults.cachedRfid.size() == conf::rfid_tags::CACHE_LEN, "Default config cachedRfid size mismatch");

    // Test that default config has empty cache
    for (auto i = 0; i < defaults.cachedRfid.size(); i++)
    {
      const auto &tag = defaults.cachedRfid[i];
      TEST_ASSERT_TRUE_MESSAGE(tag.uid == 0, "Default config cachedRfid not empty");
      TEST_ASSERT_TRUE_MESSAGE(tag.level == FabUser::UserLevel::Unknown, "Default config cachedRfid not empty");
    }

    AuthProvider authProvider(secrets::cards::whitelist);
    TEST_ASSERT_TRUE_MESSAGE(authProvider.saveCache(), "AuthProvider saveCache failed");

    defaults = SavedConfig::LoadFromEEPROM().value_or(SavedConfig::DefaultConfig());

    // Test that default config is still empty
    for (auto i = 0; i < defaults.cachedRfid.size(); i++)
    {
      const auto &tag = defaults.cachedRfid[i];
      TEST_ASSERT_TRUE_MESSAGE(tag.uid == 0, "Default config cachedRfid not empty after AuthProvider saveCache");
      TEST_ASSERT_TRUE_MESSAGE(tag.level == FabUser::UserLevel::Unknown, "Default config cachedRfid not empty after AuthProvider saveCache");
    }

    FabBackend server;
    defaults.mqtt_server = "INVALID_SERVER"; // Must be invalid to test the cache
    server.configure(defaults);

    auto [wl_uid, wl_level, name] = secrets::cards::whitelist[0];
    auto result = authProvider.tryLogin(wl_uid, server);

    TEST_ASSERT_TRUE_MESSAGE(result.has_value(), "AuthProvider tryLogin failed");

    // Now save the positive result (should not be do anything, because offline)
    TEST_ASSERT_TRUE_MESSAGE(authProvider.saveCache(), "AuthProvider saveCache 2 failed");
    // Reload the cache
    defaults = SavedConfig::LoadFromEEPROM().value_or(SavedConfig::DefaultConfig());

    TEST_ASSERT_TRUE_MESSAGE(0 == defaults.cachedRfid[0].uid, "AuthProvider tryLogin card_uid mismatch");
    TEST_ASSERT_TRUE_MESSAGE(FabUser::UserLevel::Unknown == defaults.cachedRfid[0].level, "AuthProvider tryLogin user_level mismatch");

    // Generate many events
    for (auto i = 0; i < 50; i++)
    {
      auto rnd = random(0, conf::rfid_tags::CACHE_LEN);
      auto result = authProvider.tryLogin(defaults.cachedRfid[rnd].uid, server);
    }

    TEST_ASSERT_TRUE_MESSAGE(authProvider.saveCache(), "AuthProvider saveCache 2 failed");
    defaults = SavedConfig::LoadFromEEPROM().value_or(SavedConfig::DefaultConfig());

    // Online scenario with cache is testing in MQTT testcase with the broker.
  }

  /// @brief Writes a JSON text at the start of the flash area, as another firmware version would do
  bool write_raw_config(const std::string &json_text)
  {
    if (json_text.size() > SavedConfig::MAX_JSON_SIZE || !EEPROM.begin(SavedConfig::MAX_JSON_SIZE + 1))
    {
      return false;
    }
    for (size_t i = 0; i < json_text.size(); i++)
    {
      EEPROM.writeChar(i, json_text[i]);
    }
    EEPROM.writeChar(json_text.size(), '\0');
    return EEPROM.commit();
  }

  /// @brief Returns the configuration as JSON text, with another layout version number
  std::string config_with_magic(const SavedConfig &config, int magic)
  {
    JsonDocument doc;
    std::string json_text;
    const std::string current = config.toString();
    if (deserializeJson(doc, current) != DeserializationError::Ok)
    {
      return json_text;
    }
    doc["magic_number"] = magic;
    serializeJson(doc, json_text);
    return json_text;
  }

  void test_magic_number()
  {
    auto result1 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result1.has_value(), "Loaded config is empty");
    auto loaded = result1.value();
    auto original_magic = loaded.magic_number;
    loaded.magic_number++;
    TEST_ASSERT_TRUE_MESSAGE(loaded.SaveToEEPROM(), "Loaded config save failed");
    TEST_ASSERT_EQUAL_MESSAGE(original_magic, loaded.magic_number, "Magic number overwritten by application");

    loaded.ssid = "MAGIC_TEST";

    // Settings saved by an older firmware are kept after a firmware update
    const auto older_json = config_with_magic(loaded, SavedConfig::MAGIC_NUMBER - 1);
    TEST_ASSERT_FALSE_MESSAGE(older_json.empty(), "Cannot build the older config");
    TEST_ASSERT_TRUE_MESSAGE(write_raw_config(older_json), "Cannot write the older config");
    auto result2 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result2.has_value(), "Config saved by an older version is discarded");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("MAGIC_TEST", result2.value().ssid.c_str(), "Config saved by an older version is damaged");

    // Settings saved by a newer firmware cannot be trusted after a downgrade: the defaults replace them,
    // but the board still drives the same machine
    auto newer = loaded;
    newer.setMachineID(MachineID{42});
    const auto newer_json = config_with_magic(newer, SavedConfig::MAGIC_NUMBER + 1);
    TEST_ASSERT_FALSE_MESSAGE(newer_json.empty(), "Cannot build the newer config");
    TEST_ASSERT_TRUE_MESSAGE(write_raw_config(newer_json), "Cannot write the newer config");
    auto result3 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result3.has_value(), "No config after a downgrade");
    TEST_ASSERT_TRUE_MESSAGE(result3.value().ssid != "MAGIC_TEST", "Config saved by a newer version is loaded");
    TEST_ASSERT_EQUAL_MESSAGE(SavedConfig::MAGIC_NUMBER, result3.value().magic_number, "Defaults do not have the current layout");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(42, result3.value().getMachineID().id, "Machine ID lost after a downgrade");

    // ...unless the newer settings hold no machine: the default one applies then
    newer.machine_id = "abc";
    TEST_ASSERT_TRUE_MESSAGE(write_raw_config(config_with_magic(newer, SavedConfig::MAGIC_NUMBER + 1)), "Cannot write the newer config");
    auto result4 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result4.has_value(), "No config after a downgrade without machine");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(conf::default_config::machine_id.id, result4.value().getMachineID().id, "Default machine ID not used");

    // Leave a valid configuration for the next tests
    TEST_ASSERT_TRUE_MESSAGE(loaded.SaveToEEPROM(), "Restoring the config failed");
  }

  void test_machine_name()
  {
    auto result1 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result1.has_value(), "Loaded config is empty");
    const auto initial = result1.value();

    // The name is saved without touching the other settings
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::SaveMachineName("LASER 1"), "Machine name save failed");
    auto result2 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result2.has_value(), "Config with a machine name is not loaded");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("LASER 1", result2.value().machine_name.c_str(), "Machine name is not kept");
    TEST_ASSERT_TRUE_MESSAGE(initial.machine_id == result2.value().machine_id, "Machine id changed with the name");
    TEST_ASSERT_TRUE_MESSAGE(initial.ssid == result2.value().ssid, "SSID changed with the name");

    // A name which is too long is shortened, without cutting a UTF-8 character
    SavedConfig long_name;
    long_name.setMachineName(std::string(conf::common::STR_MAX_LENGTH - 1, 'A') + "\xC3\xA8" + "BCD");
    TEST_ASSERT_EQUAL_MESSAGE(conf::common::STR_MAX_LENGTH - 1, long_name.machine_name.size(), "Long machine name is not shortened at a character boundary");

    // Settings saved by a firmware without this field: the name stays empty, the rest is kept
    JsonDocument doc;
    std::string json_text;
    TEST_ASSERT_TRUE_MESSAGE(deserializeJson(doc, result2.value().toString()) == DeserializationError::Ok, "Cannot parse the config");
    doc.remove("machine_name");
    doc["magic_number"] = 0x51;
    serializeJson(doc, json_text);
    TEST_ASSERT_TRUE_MESSAGE(write_raw_config(json_text), "Cannot write the config without a name");
    auto result3 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result3.has_value(), "Config without a machine name is discarded");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", result3.value().machine_name.c_str(), "Missing machine name is not empty");
    TEST_ASSERT_TRUE_MESSAGE(initial.machine_id == result3.value().machine_id, "Machine id lost with the older layout");

    // The compile-time defaults carry no name
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::DefaultConfig().machine_name.empty(), "Default config has a machine name");

    // Leave the configuration as it was
    TEST_ASSERT_TRUE_MESSAGE(initial.SaveToEEPROM(), "Restoring the config failed");
  }

  void test_machine_id()
  {
    auto result1 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result1.has_value(), "Loaded config is empty");
    const auto initial = result1.value();

    TEST_ASSERT_FALSE_MESSAGE(MachineID{}.isAssigned(), "Machine 0 is a machine");
    TEST_ASSERT_TRUE_MESSAGE(MachineID{7}.isAssigned(), "Machine 7 is not a machine");

    // The ID is saved without touching the other settings
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::SaveMachineName("LASER 1"), "Machine name save failed");
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::SaveMachineID(initial.getMachineID()), "Same machine ID save failed");
    auto result2 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result2.has_value(), "Config is not loaded");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("LASER 1", result2.value().machine_name.c_str(), "Machine name lost without a change of machine");

    // The name of the previous machine is not shown for the new one
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::SaveMachineID(MachineID{4321}), "Machine ID save failed");
    auto result3 = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(result3.has_value(), "Config with a new machine ID is not loaded");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(4321, result3.value().getMachineID().id, "Machine ID is not kept");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", result3.value().machine_name.c_str(), "Name of the previous machine is kept");
    TEST_ASSERT_TRUE_MESSAGE(initial.ssid == result3.value().ssid, "SSID changed with the machine ID");
    TEST_ASSERT_TRUE_MESSAGE(initial.mqtt_server == result3.value().mqtt_server, "Broker changed with the machine ID");

    // Going back to the default settings (LOAD_EEPROM_DEFAULTS) keeps the machine of the board
    auto changed = result3.value();
    changed.mqtt_server = "other.local";
    TEST_ASSERT_TRUE_MESSAGE(changed.SaveToEEPROM(), "Changed config save failed");
    const auto defaults = SavedConfig::DefaultConfigKeepingMachineID();
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(4321, defaults.getMachineID().id, "Machine ID lost with the default settings");
    TEST_ASSERT_TRUE_MESSAGE(defaults.mqtt_server == SavedConfig::DefaultConfig().mqtt_server, "Broker is not the default one");

    // A board without a machine gets the default ID, as after a factory reset
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::DefaultConfig().SaveToEEPROM(), "Default config save failed");
    TEST_ASSERT_TRUE_MESSAGE(SavedConfig::SaveMachineID(MachineID{}), "Clearing the machine ID failed");
    TEST_ASSERT_FALSE_MESSAGE(SavedConfig::DefaultConfigKeepingMachineID().getMachineID().isAssigned() &&
                                  !conf::default_config::machine_id.isAssigned(),
                              "Board without a machine got one from the default settings");

    // Leave the configuration as it was
    TEST_ASSERT_TRUE_MESSAGE(initial.SaveToEEPROM(), "Restoring the config failed");
  }

  bool test_deserialization(Buffer &buff)
  {
    JsonDocument json_doc;
    buff.toJson(json_doc, "message_buffer");
    std::string json_text;
    auto chars = serializeJson(json_doc, json_text);
    TEST_ASSERT_GREATER_THAN_MESSAGE(0, chars, "Non empty JSON text");

    ESP_LOGD(TAG, "test_deserialization: json_text:%s", json_text.c_str());

    auto result = Buffer::fromJsonElement(json_doc["message_buffer"]);
    TEST_ASSERT_TRUE_MESSAGE(result.has_value(), "Deserialization succeeds");

    auto &new_buff = result.value();

    TEST_ASSERT_EQUAL_MESSAGE(buff.count(), new_buff.count(), "Messages are lost in json");

    while (new_buff.count() > 0)
    {
      const auto &msg_new = new_buff.getMessage();
      const auto &msg_old = buff.getMessage();
      TEST_ASSERT_EQUAL_STRING_MESSAGE(msg_new.mqtt_message.c_str(), msg_old.mqtt_message.c_str(), "Messages are in different order or damaged");
      TEST_ASSERT_EQUAL_STRING_MESSAGE(msg_new.mqtt_topic.c_str(), msg_old.mqtt_topic.c_str(), "Topics are in different order or damaged");
      TEST_ASSERT_EQUAL_MESSAGE(msg_new.wait_for_answer, msg_old.wait_for_answer, "Wait flags are in different order or damaged");
    }
    return true;
  }

  void test_buffered_msg()
  {
    constexpr auto NUM_MESSAGES = std::min(30, Buffer::MAX_MESSAGES - 3);

    Buffer buff;
    BufferedMsg msg1{"msg1", "topic1", false};
    BufferedMsg msg2{"msg2", "topic1", false};
    BufferedMsg msg3{"msg3", "topic2", false};
    std::vector messages{msg3, msg2, msg1};

    TEST_ASSERT_TRUE(msg1.mqtt_message == "msg1");
    TEST_ASSERT_TRUE(msg1.mqtt_topic == "topic1");
    TEST_ASSERT_TRUE(msg2.mqtt_message == "msg2");
    TEST_ASSERT_TRUE(msg2.mqtt_topic == "topic1");
    TEST_ASSERT_TRUE(msg3.mqtt_message == "msg3");
    TEST_ASSERT_TRUE(msg3.mqtt_topic == "topic2");

    // Create some more messages
    for (auto msg_num = 0; msg_num < NUM_MESSAGES; msg_num++)
    {
      std::string message{"{action=\"test\", value=\""};
      message.append(std::to_string(msg_num));
      message.append("\", test: true}");
      std::string topic{"machine/TESTTOPIC/"};

      topic.append(std::to_string(msg_num));
      messages.push_back({message, topic, true});
    }

    TEST_ASSERT_TRUE_MESSAGE(buff.hasChanged(), "Buffer has pending changes");

    // Nothing to test
    if constexpr (!conf::debug::ENABLE_BUFFERING)
      return;

    // Test insertion, messages must be queued newest first (msg3-msg2-msg1)
    auto msg_count = 0;
    for (const auto &msg : messages)
    {
      TEST_ASSERT_EQUAL_MESSAGE(msg_count, buff.count(), "Push_back: Buffer count is correct");
      const auto &bmsg = BufferedMsg{msg.mqtt_message, msg.mqtt_topic, msg.wait_for_answer};
      buff.push_front(bmsg);
      msg_count++;
    }

    TEST_ASSERT_EQUAL_MESSAGE(messages.size(), buff.count(), "Buffer contains all expected messages");

    TEST_ASSERT_TRUE_MESSAGE(buff.hasChanged(), "Buffer has pending changes");
    buff.setChanged(false);

    // Test retrieval oldest first (msg1-msg2-msg3-...)
    for (auto elem = messages.rbegin(); elem != messages.rend(); ++elem)
    {
      auto &msg = buff.getMessage();
      TEST_ASSERT_EQUAL_STRING_MESSAGE(elem->mqtt_message.c_str(), msg.mqtt_message.c_str(), "(1) Retrieval oldest first message is correct");
      TEST_ASSERT_EQUAL_STRING_MESSAGE(elem->mqtt_topic.c_str(), msg.mqtt_topic.c_str(), "(1) Retrieval oldest first topic is correct");
      TEST_ASSERT_EQUAL_MESSAGE(elem->wait_for_answer, msg.wait_for_answer, "(1) Retrieval oldest first wait_for_answer is correct");
    }

    TEST_ASSERT_EQUAL_MESSAGE(0, buff.count(), "Buffer is now empty");
    TEST_ASSERT_TRUE_MESSAGE(buff.hasChanged(), "Buffer has pending changes");
    buff.setChanged(false);

    // Test insertion in reverse order
    msg_count = 0;
    for (const auto &msg : messages)
    {
      TEST_ASSERT_EQUAL_MESSAGE(msg_count, buff.count(), "(1) Push_front: Buffer count is correct");
      const auto &bmsg = BufferedMsg{msg.mqtt_message, msg.mqtt_topic, msg.wait_for_answer};
      buff.push_back(bmsg);
      msg_count++;
    }

    TEST_ASSERT_TRUE_MESSAGE(buff.hasChanged(), "Buffer has pending changes");
    buff.setChanged(false);

    for (auto elem = messages.begin(); elem != messages.end(); ++elem)
    {
      auto &msg = buff.getMessage();
      TEST_ASSERT_EQUAL_STRING_MESSAGE(elem->mqtt_message.c_str(), msg.mqtt_message.c_str(), "(2) Retrieval oldest first message is correct");
      TEST_ASSERT_EQUAL_STRING_MESSAGE(elem->mqtt_topic.c_str(), msg.mqtt_topic.c_str(), "(2) Retrieval oldest first topic is correct");
      TEST_ASSERT_EQUAL_MESSAGE(elem->wait_for_answer, msg.wait_for_answer, "(2) Retrieval oldest first wait_for_answer is correct");
    }

    TEST_ASSERT_EQUAL_MESSAGE(0, buff.count(), "(2) Buffer is now empty");
    TEST_ASSERT_TRUE_MESSAGE(buff.hasChanged(), "Buffer has pending changes");
    buff.setChanged(false);

    // Test empty buffer
    TEST_ASSERT_TRUE_MESSAGE(test_deserialization(buff), "JSON works for empty buffer");
    TEST_ASSERT_FALSE_MESSAGE(buff.hasChanged(), "Buffer has no pending changes");

    // Insert more messages
    msg_count = 0;
    for (const auto &msg : messages)
    {
      TEST_ASSERT_EQUAL_MESSAGE(msg_count, buff.count(), "(2) Push_front: Buffer count is correct");
      const auto &bmsg = BufferedMsg{msg.mqtt_message, msg.mqtt_topic, msg.wait_for_answer};
      buff.push_back(bmsg);
      msg_count++;
    }

    TEST_ASSERT_TRUE_MESSAGE(test_deserialization(buff), "JSON works for full buffer");
    TEST_ASSERT_TRUE_MESSAGE(buff.hasChanged(), "Buffer has pending changes");
  }

  /// @brief A configuration which does not fit in the flash area must be refused, not truncated
  void test_oversized_config()
  {
    if constexpr (!conf::debug::ENABLE_BUFFERING)
      return;

    auto config = SavedConfig::DefaultConfig();
    config.ssid = "OVERSIZED_TEST";
    TEST_ASSERT_TRUE_MESSAGE(config.SaveToEEPROM(), "Config without messages is saved");
    TEST_ASSERT_TRUE_MESSAGE(config.jsonSize() <= SavedConfig::MAX_JSON_SIZE, "Config without messages fits");

    // Fill the buffer with messages too long to fit all together
    const std::string long_message(200, 'x');
    for (auto msg_num = 0; msg_num < Buffer::MAX_MESSAGES; msg_num++)
    {
      const BufferedMsg bmsg{long_message, "machine/1", true};
      config.message_buffer.push_back(bmsg);
    }

    TEST_ASSERT_TRUE_MESSAGE(config.jsonSize() > SavedConfig::MAX_JSON_SIZE, "Config with a full buffer is oversized");
    TEST_ASSERT_FALSE_MESSAGE(config.SaveToEEPROM(), "Oversized config must not be saved");

    // The previous contents must still be readable
    const auto reloaded = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(reloaded.has_value(), "Previous config is lost");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("OVERSIZED_TEST", reloaded.value().ssid.c_str(), "Previous config is damaged");
    TEST_ASSERT_EQUAL_MESSAGE(0, reloaded.value().message_buffer.count(), "Previous config has no messages");
  }

  /// @brief When the buffered messages do not all fit in the flash area, the most recent ones are persisted
  void test_buffer_trimmed_on_save()
  {
    if constexpr (!conf::debug::ENABLE_BUFFERING)
      return;

    auto config = SavedConfig::DefaultConfig();
    TEST_ASSERT_TRUE_MESSAGE(config.SaveToEEPROM(), "Config without messages is saved");

    // Hand over to the backend a full buffer, too long to be saved entirely
    const std::string long_message(200, 'x');
    for (auto msg_num = 0; msg_num < Buffer::MAX_MESSAGES; msg_num++)
    {
      const BufferedMsg bmsg{long_message, "machine/1", true};
      config.message_buffer.push_back(bmsg);
    }
    TEST_ASSERT_TRUE_MESSAGE(config.jsonSize() > SavedConfig::MAX_JSON_SIZE, "Config with a full buffer is oversized");

    FabBackend server;
    server.configure(config);

    // The backend is not connected: this event is queued as the most recent message
    const auto uid = std::get<0>(secrets::cards::whitelist[0]);
    const auto response = server.startUse(uid);
    TEST_ASSERT_FALSE_MESSAGE(response->request_ok, "Request should have failed");

    TEST_ASSERT_TRUE_MESSAGE(server.saveBuffer(), "Saving an oversized buffer failed");
    TEST_ASSERT_TRUE_MESSAGE(server.hasBufferedMsg(), "Messages in memory are lost");

    const auto reloaded = SavedConfig::LoadFromEEPROM();
    TEST_ASSERT_TRUE_MESSAGE(reloaded.has_value(), "Saved config cannot be read back");
    TEST_ASSERT_TRUE_MESSAGE(reloaded.value().jsonSize() <= SavedConfig::MAX_JSON_SIZE, "Saved config is oversized");

    auto persisted = reloaded.value().message_buffer;
    TEST_ASSERT_TRUE_MESSAGE(persisted.count() > 0, "No message has been persisted");
    TEST_ASSERT_TRUE_MESSAGE(persisted.count() < Buffer::MAX_MESSAGES, "Buffer has not been trimmed");

    // The oldest messages are the ones left out
    std::string newest;
    while (persisted.count() > 0)
    {
      newest = persisted.getMessage().mqtt_message;
    }
    TEST_ASSERT_TRUE_MESSAGE(newest.find("startuse") != std::string::npos, "Most recent message has not been persisted");
  }
} // namespace fabomatic::tests

void tearDown(void)
{
  // clean stuff up here
}

void setUp(void)
{
  // set stuff up here
}

void setup()
{
  delay(1000);
  esp_log_level_set(TAG, LOG_LOCAL_LEVEL);
  
  auto original = fabomatic::SavedConfig::LoadFromEEPROM();

  UNITY_BEGIN();
  RUN_TEST(fabomatic::tests::test_defaults);
  RUN_TEST(fabomatic::tests::test_changes);
  RUN_TEST(fabomatic::tests::test_magic_number);
  RUN_TEST(fabomatic::tests::test_machine_name);
  RUN_TEST(fabomatic::tests::test_machine_id);
  RUN_TEST(fabomatic::tests::test_rfid_cache);
  RUN_TEST(fabomatic::tests::test_buffered_msg);
  RUN_TEST(fabomatic::tests::test_oversized_config);
  RUN_TEST(fabomatic::tests::test_buffer_trimmed_on_save);

  if (original.has_value())
  {
    original.value().SaveToEEPROM();
  }

  UNITY_END(); // stop unit testing
}

void loop()
{
}
