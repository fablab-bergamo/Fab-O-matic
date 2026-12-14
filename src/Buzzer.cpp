#include "Buzzer.hpp"
#include "conf.hpp"
#include "pins.hpp"
#include "Arduino.h"
#include "Tasks.hpp"
#include "driver/gpio.h"

namespace fabomatic
{
  namespace
  {
    /// @brief Duty resolution of the tone generator (ledcWriteTone always uses 10 bits)
    constexpr uint8_t TONE_RESOLUTION_BITS{10};

    /// @brief Starts or stops the sound
    auto sound(bool on) -> void
    {
      if constexpr (pins.buzzer.tone_hz > 0)
      {
        // A passive buzzer only clicks on a level change: it needs a square wave. 0 stops it, pin low.
        ledcWriteTone(pins.buzzer.pin, on ? pins.buzzer.tone_hz : 0);
      }
      else
      {
        digitalWrite(pins.buzzer.pin, on ? HIGH : LOW);
      }
    }
  } // namespace

  auto Buzzer::configure() -> void
  {
    if constexpr (pins.buzzer.pin != NO_PIN)
    {
      // Called again at every BoardLogic::reconfigure(): the pin is attached once
      if (configured)
      {
        return;
      }

      if constexpr (pins.buzzer.tone_hz > 0)
      {
        if (!ledcAttach(pins.buzzer.pin, pins.buzzer.tone_hz, TONE_RESOLUTION_BITS))
        {
          return;
        }
        ledcWriteTone(pins.buzzer.pin, 0);
      }
      else
      {
        pinMode(pins.buzzer.pin, OUTPUT);
      }
      gpio_set_drive_capability(static_cast<gpio_num_t>(pins.buzzer.pin), GPIO_DRIVE_CAP_2);
      configured = true;
    }
  }

  auto Buzzer::beepOk() const -> void
  {
    if constexpr (conf::buzzer::STANDARD_BEEP_DURATION > 0ms && pins.buzzer.pin != NO_PIN)
    {
      sound(true);
      Tasks::delay(conf::buzzer::STANDARD_BEEP_DURATION);
      sound(false);
    }
    beepCount++;
  }

  auto Buzzer::beepFail() const -> void
  {
    if constexpr (conf::buzzer::STANDARD_BEEP_DURATION > 0ms && pins.buzzer.pin != NO_PIN)
    {
      for (auto i = 0; i < conf::buzzer::NB_BEEPS; i++)
      {
        sound(true);
        Tasks::delay(conf::buzzer::STANDARD_BEEP_DURATION);
        sound(false);
        Tasks::delay(conf::buzzer::STANDARD_BEEP_DURATION);
        beepCount++;
      }
    }
  }

  auto Buzzer::getBeepCount() const -> uint16_t
  {
    return beepCount;
  }

} // namespace fabomatic
