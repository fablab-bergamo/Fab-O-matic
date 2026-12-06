#include <optional>
#include <sstream>
#include <string>

#include <WiFi.h>

#include "BoardLogic.hpp"
#include "Diag.hpp"
#include "Espressif.hpp"
#include "Logging.hpp"
#include "SavedConfig.hpp"
#include "conf.hpp"

#ifndef GIT_VERSION
#define GIT_VERSION "unknown"
#endif

namespace fabomatic
{
  namespace Board
  {
    extern BoardLogic logic;
  } // namespace Board

  namespace Diag
  {
    namespace
    {
      // Built in begin(), not at static initialization: see Mrfc522Driver
      std::optional<WiFiServer> server;
      bool hw_ok{false};
      const Tasks::Scheduler *tasks{nullptr};
      unsigned long started_ms{0};

      auto report() -> std::string
      {
        auto &logic = Board::logic;
        auto &backend = logic.getServer();
        const auto &machine = logic.getMachine();

        std::stringstream ss{};
        ss << "Fab-O-matic " << FABOMATIC_BUILD << " " << GIT_VERSION << "\r\n"
           << "serial: " << esp32::esp_serial_str() << "\r\n"
           << "uptime_s: " << millis() / 1000 << "\r\n"
           << "reset_reason: " << esp32::esp_reset_reason_str() << "\r\n"
           << "hardware_ok: " << hw_ok << "\r\n"
           << "board_status: " << static_cast<int>(logic.getStatus()) << "\r\n"
           << "hostname: " << logic.getHostname() << "\r\n"
           << "wifi_status: " << static_cast<int>(WiFi.status()) << " (3=connected)\r\n"
           << "wifi_ssid: " << WiFi.SSID().c_str() << "\r\n"
           << "wifi_ip: " << WiFi.localIP().toString().c_str() << "\r\n"
           << "wifi_rssi: " << static_cast<int>(WiFi.RSSI()) << "\r\n"
           << "mqtt_online: " << backend.isOnline() << "\r\n"
           << "mqtt_responsive: " << backend.isResponsive() << "\r\n"
           << "mqtt_fail_fast: " << backend.shouldFailFast() << "\r\n"
           << "mqtt_buffered_msg: " << backend.hasBufferedMsg() << "\r\n";

        if (const auto config = SavedConfig::LoadFromEEPROM(); config)
        {
          ss << "saved_mqtt_server: " << config->mqtt_server.c_str() << "\r\n"
             << "saved_machine_id: " << config->machine_id.c_str() << "\r\n"
             << "boot_count: " << config->bootCount << "\r\n";
        }
        else
        {
          ss << "saved_config: none\r\n";
        }

        if (machine.isConfigured())
        {
          ss << "machine_id: " << machine.getMachineId().id << "\r\n"
             << "machine_name: " << machine.getMachineName() << "\r\n"
             << "machine_free: " << machine.isFree() << "\r\n"
             << "machine_power_state: " << static_cast<int>(machine.getPowerState()) << "\r\n";
        }
        else
        {
          ss << "machine: not configured\r\n";
        }

        ss << "free_heap: " << esp32::getFreeHeap() << "\r\n"
           << "diag_started_s: " << started_ms / 1000 << " (network setup done at that uptime)\r\n";

        if (tasks != nullptr)
        {
          // A task which never ran, or whose next run is far in the past, tells where the board is stuck
          const auto now = Tasks::arduinoNow();
          ss << "tasks: name, active, runs, total_runtime_ms, next_run_in_ms\r\n";
          for (const auto &task_ref : tasks->getTasks())
          {
            const auto &task = task_ref.get();
            const auto next_run = task.getNextRun();
            ss << "  " << task.getId() << ", " << task.isActive() << ", " << task.getRunCounter()
               << ", " << task.getTotalRuntime().count() << ", ";
            if (next_run == Tasks::time_point::max())
            {
              ss << "never";
            }
            else
            {
              ss << std::chrono::duration_cast<std::chrono::milliseconds>(next_run - now).count();
            }
            ss << "\r\n";
          }
        }
        return ss.str();
      }
    } // namespace

    auto begin(bool hardware_ok, const Tasks::Scheduler &scheduler) -> void
    {
      hw_ok = hardware_ok;
      tasks = &scheduler;
      started_ms = millis();
      if constexpr (conf::debug::DIAG_PORT == 0)
      {
        return;
      }
      if (!server)
      {
        server.emplace(conf::debug::DIAG_PORT);
        server->begin();
        ESP_LOGI(TAG, "Diagnostic status available on TCP port %d", conf::debug::DIAG_PORT);
      }
    }

    auto handle() -> void
    {
      if (!server)
      {
        return;
      }
      if (auto client = server->accept(); client)
      {
        client.print(report().c_str());
        client.stop();
      }
    }
  } // namespace Diag
} // namespace fabomatic
