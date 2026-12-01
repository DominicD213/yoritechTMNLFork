#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <cstring>
#include <driver/gpio.h>
#include <gdey/GxEPD2_579_GDEY0579T93.h>
#include <initializer_list>

#include "avolyn_frame_receiver.h"
#include "avolyn_refresh_policy.h"

// GxEPD2 1.6.9 panel driver; the standalone bench target validated this pin map
// and reset timing. Bitmap data is MSB-first, 1=white, 0=black.
namespace avolyn {
  class Waveshare579 {
  public:
    // XIAO D1, D3, D4, D5, D7, D8, D10 (validated bench mapping).
    static constexpr int PWR = 2, BUSY = 4, RST = 5, DC = 6, CS = 44, CLK = 7, DIN = 9;
    static_assert(FRAME_WIDTH == GxEPD2_579_GDEY0579T93::WIDTH && FRAME_HEIGHT == GxEPD2_579_GDEY0579T93::HEIGHT,
                  "Frame and physical panel dimensions must match");
    static constexpr uint32_t MIN_REFRESH_MS = 5000;
    static constexpr unsigned MAX_PARTIAL_REFRESHES = avolyn::MAX_PARTIAL_REFRESHES;
    struct TraceEvent {
      const char *stage;
      uint32_t atMs;
      int powerLevel;
      int busyLevel;
      bool powerRequested;
    };
    struct Diagnostics {
      static constexpr size_t CAPACITY = 24;
      TraceEvent events[CAPACITY] = {};
      size_t count = 0;
      uint32_t attempts = 0;
      uint32_t startMs = 0;
      uint32_t durationMs = 0;
      const char *error = "";
      bool powerRequested = false;
      bool sawRefreshBusy = false;
      bool partial = false;
    };
    Diagnostics diagnostics() {
      portENTER_CRITICAL(&traceLock);
      Diagnostics copy = trace;
      portEXIT_CRITICAL(&traceLock);
      return copy;
    }
    bool begin() {
      pinMode(PWR, OUTPUT);
      digitalWrite(PWR, LOW);
      // Enable input as well as output to sample the actual GPIO logic level.
      const bool readbackReady = gpio_set_direction(static_cast<gpio_num_t>(PWR), GPIO_MODE_INPUT_OUTPUT) == ESP_OK;
      pinMode(BUSY, INPUT_PULLUP);
      for (int p : {RST, DC, CS, CLK, DIN}) {
        pinMode(p, OUTPUT);
        digitalWrite(p, LOW);
      }
      mark("gpio_initialized", false);
      return readbackReady && gpio_get_level(static_cast<gpio_num_t>(PWR)) == 0;
    }
    const char *refresh(const uint8_t *pixels, const uint8_t *previous, RefreshPlan plan) {
      if (!pixels) return "display_no_frame";
      const bool partial = plan == RefreshPlan::Partial && previous;
      portENTER_CRITICAL(&traceLock);
      const uint32_t attempts = trace.attempts + 1;
      trace = Diagnostics{};
      trace.attempts = attempts;
      trace.startMs = millis();
      trace.partial = partial;
      portEXIT_CRITICAL(&traceLock);
      mark("refresh_start", false);
      digitalWrite(PWR, HIGH);
      mark("power_enable_requested", true);
      delay(100);
      mark("power_enable_settled", true);
      if (gpio_get_level(static_cast<gpio_num_t>(PWR)) != 1) return finish("display_power_enable_readback_low", false);
      SPI.begin(CLK, -1, DIN, CS);
      mark("spi_started", true);
      driver.selectSPI(SPI, SPISettings(2000000, MSBFIRST, SPI_MODE0));
      // Match the successful standalone test; keep library timing chatter off USB.
      // Restore both RAM planes after each power cycle; skip initial clear for partial.
      driver.init(0, previous == nullptr, 2, false);
      mark("reset_released", true);
      pinMode(BUSY, INPUT_PULLUP);
      if (!idle(5000)) return finish("display_reset_busy_timeout", true);
      pinMode(BUSY, INPUT);
      mark("reset_idle", true);

      if (partial) {
        // Restore the last successfully displayed frame and the new image.
        mark("partial_previous_transfer", true);
        driver.writeImageToPrevious(previous, 0, 0, FRAME_WIDTH, FRAME_HEIGHT, false, false, false);
        if (digitalRead(BUSY) != LOW) return finish("display_previous_transfer_busy", true);
        mark("frame_transfer_start", true);
        driver.writeImage(pixels, 0, 0, FRAME_WIDTH, FRAME_HEIGHT, false, false, false);
      } else {
        // The first update establishes a known panel state. For subsequent cleaning cycles
        // both RAM planes receive the complete target image and the driver runs its full waveform once.
        if (!previous) {
          BusyWatch clearWatch;
          driver.setBusyCallback(observeBusy, &clearWatch);
          mark("initial_clear_start", true);
          driver.clearScreen(0xff);
          driver.setBusyCallback(nullptr);
          if (clearWatch.timedOut || digitalRead(BUSY) != LOW) return finish("display_initial_clear_timeout", true);
          if (!clearWatch.seen) return finish("display_initial_clear_no_busy_transition", true);
          mark("initial_clear_complete", true);
        }
        mark("frame_transfer_start", true);
        driver.writeImageForFullRefresh(pixels, 0, 0, FRAME_WIDTH, FRAME_HEIGHT, false, false, false);
      }
      if (digitalRead(BUSY) != LOW) return finish("display_frame_transfer_busy", true);
      mark("frame_transfer_complete", true);

      BusyWatch refreshWatch;
      driver.setBusyCallback(observeBusy, &refreshWatch);
      mark("refresh_command_sent", true);
      driver.refresh(partial);
      driver.setBusyCallback(nullptr);
      if (refreshWatch.seen) {
        portENTER_CRITICAL(&traceLock);
        trace.sawRefreshBusy = true;
        portEXIT_CRITICAL(&traceLock);
        mark("refresh_busy_observed", true);
      }
      if (refreshWatch.timedOut || digitalRead(BUSY) != LOW) return finish("display_refresh_timeout", true);
      if (!refreshWatch.seen) return finish("display_no_busy_transition", true);
      mark("refresh_busy_low", true);

      BusyWatch sleepWatch;
      driver.setBusyCallback(observeBusy, &sleepWatch);
      mark("sleep_command", true);
      driver.hibernate();
      driver.setBusyCallback(nullptr);
      delay(2);
      if (sleepWatch.timedOut) return finish("display_sleep_timeout", true);
      return finish(nullptr, true);
    }
    static void startupPattern(uint8_t *pixels) {
      memset(pixels, 0xff, FRAME_BYTES);
      for (size_t y = 0; y < FRAME_HEIGHT; ++y)
        for (size_t x = 0; x < FRAME_STRIDE; ++x)
          if (y < 4 || y >= FRAME_HEIGHT - 4 || x == 0 || x == FRAME_STRIDE - 1 ||
              (y >= 95 && y < 177 && ((x >= 24 && x < 32) || (x >= 45 && x < 53) || (x >= 66 && x < 74))))
            pixels[y * FRAME_STRIDE + x] = 0;
    }

  private:
    portMUX_TYPE traceLock = portMUX_INITIALIZER_UNLOCKED;
    Diagnostics trace;
    GxEPD2_579_GDEY0579T93 driver{CS, DC, RST, BUSY};
    struct BusyWatch {
      mutable bool seen = false, timedOut = false;
      mutable uint32_t startedUs = 0;
    };
    static void observeBusy(const void *context) {
      const auto &watch = *static_cast<const BusyWatch *>(context);
      if (!watch.seen) {
        watch.seen = true;
        watch.startedUs = micros();
      }
      // GxEPD2 1.6.9 returns after 10 s even on timeout. Use a conservative margin.
      if (uint32_t(micros() - watch.startedUs) >= 9900000) watch.timedOut = true;
      delay(1);
    }
    void mark(const char *stage, bool requested) {
      TraceEvent event{stage, millis(), gpio_get_level(static_cast<gpio_num_t>(PWR)), digitalRead(BUSY), requested};
      portENTER_CRITICAL(&traceLock);
      trace.powerRequested = requested;
      if (trace.count < Diagnostics::CAPACITY) trace.events[trace.count++] = event;
      portEXIT_CRITICAL(&traceLock);
    }
    const char *finish(const char *error, bool spiStarted) {
      if (error) mark(error, true);
      driver.setBusyCallback(nullptr);
      if (spiStarted) SPI.end();
      for (int p : {RST, DC, CS, CLK, DIN}) {
        pinMode(p, OUTPUT);
        digitalWrite(p, LOW);
      }
      digitalWrite(PWR, LOW);
      mark("power_disable_requested", false);
      if (gpio_get_level(static_cast<gpio_num_t>(PWR)) != 0) {
        mark("display_power_disable_readback_high", false);
        if (!error) error = "display_power_disable_readback_high";
      }
      portENTER_CRITICAL(&traceLock);
      trace.error = error ? error : "";
      trace.durationMs = uint32_t(millis() - trace.startMs);
      portEXIT_CRITICAL(&traceLock);
      return error;
    }
    bool idle(uint32_t timeout) {
      uint32_t start = millis();
      while (digitalRead(BUSY) == HIGH) {
        if (uint32_t(millis() - start) >= timeout) return false;
        delay(10);
      }
      return true;
    }
  };
} // namespace avolyn
