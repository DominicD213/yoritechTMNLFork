#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <cstring>
#include <driver/gpio.h>
#include <initializer_list>

#include "avolyn_frame_receiver.h"

// Register sequence and split-panel transfer adapted from Waveshare epd5in79
// (Copyright (C) Waveshare 2024/03/06), https://github.com/waveshareteam/e-Paper.
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

namespace avolyn {
  class Waveshare579 {
  public:
    // XIAO D4, D2, D0, D3, D1, D8, D10.
    static constexpr int PWR = 5, BUSY = 3, RST = 1, DC = 4, CS = 2, CLK = 7, DIN = 9;
    static constexpr uint32_t MIN_REFRESH_MS = 180000;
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
    const char *refresh(const uint8_t *pixels) {
      if (!pixels) return "display_no_frame";
      portENTER_CRITICAL(&traceLock);
      const uint32_t attempts = trace.attempts + 1;
      trace = Diagnostics{};
      trace.attempts = attempts;
      trace.startMs = millis();
      portEXIT_CRITICAL(&traceLock);
      mark("refresh_start", false);
      digitalWrite(PWR, HIGH);
      mark("power_enable_requested", true);
      delay(100);
      mark("power_enable_settled", true);
      if (gpio_get_level(static_cast<gpio_num_t>(PWR)) != 1) return finish("display_power_enable_readback_low", false);
      SPI.begin(CLK, -1, DIN, -1);
      SPI.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
      mark("spi_started", true);
      digitalWrite(CS, HIGH);
      digitalWrite(RST, HIGH);
      delay(200);
      digitalWrite(RST, LOW);
      mark("reset_asserted", true);
      delay(1);
      digitalWrite(RST, HIGH);
      delay(200);
      mark("reset_released", true);
      const char *err = nullptr;
      if (!idle(5000)) err = "display_reset_busy_timeout";
      if (!err) mark("reset_idle", true);
      if (!err) {
        mark("soft_reset_command", true);
        cmd(0x12);
        delay(20);
        if (!idle(5000)) err = "display_init_busy_timeout";
        if (!err) mark("soft_reset_idle", true);
      }
      if (!err) {
        mark("master_config_start", true);
        reg(0x11, {0x01});
        reg(0x44, {0x00, 0x31});
        reg(0x45, {0x0f, 0x01, 0x00, 0x00});
        reg(0x4e, {0x00});
        reg(0x4f, {0x0f, 0x01});
        if (!idle(5000)) err = "display_master_busy_timeout";
        if (!err) mark("master_config_idle", true);
      }
      if (!err) {
        mark("slave_config_start", true);
        reg(0x91, {0x00});
        reg(0xc4, {0x31, 0x00});
        reg(0xc5, {0x0f, 0x01, 0x00, 0x00});
        reg(0xce, {0x31});
        reg(0xcf, {0x0f, 0x01});
        if (!idle(5000)) err = "display_slave_busy_timeout";
        if (!err) mark("slave_config_idle", true);
      }
      if (!err) {
        // Vendor dual-IC mapping: both halves transfer 50 bytes, overlap at byte 49.
        mark("master_frame_start", true);
        plane(0x24, pixels, 0);
        plane(0x26, nullptr, 0);
        mark("slave_frame_start", true);
        plane(0xa4, pixels, 49);
        plane(0xa6, nullptr, 0);
        mark("frame_transfer_complete", true);
        reg(0x22, {0xf7});
        cmd(0x20);
        mark("refresh_command_sent", true);
        uint32_t start = millis();
        while (digitalRead(BUSY) == LOW && uint32_t(millis() - start) < 1000)
          delay(1);
        if (digitalRead(BUSY) == LOW)
          err = "display_no_busy_transition";
        else {
          portENTER_CRITICAL(&traceLock);
          trace.sawRefreshBusy = true;
          portEXIT_CRITICAL(&traceLock);
          mark("refresh_busy_high", true);
          if (!idle(20000))
            err = "display_refresh_timeout";
          else
            mark("refresh_busy_low", true);
        }
      }
      if (!err) {
        mark("sleep_command", true);
        reg(0x10, {0x03});
        delay(2000);
      }
      return finish(err, true);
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
    void mark(const char *stage, bool requested) {
      TraceEvent event{stage, millis(), gpio_get_level(static_cast<gpio_num_t>(PWR)), digitalRead(BUSY), requested};
      portENTER_CRITICAL(&traceLock);
      trace.powerRequested = requested;
      if (trace.count < Diagnostics::CAPACITY) trace.events[trace.count++] = event;
      portEXIT_CRITICAL(&traceLock);
    }
    const char *finish(const char *error, bool spiStarted) {
      if (error) mark(error, true);
      if (spiStarted) {
        SPI.endTransaction();
        SPI.end();
      }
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
    void cmd(uint8_t c) {
      digitalWrite(DC, LOW);
      digitalWrite(CS, LOW);
      SPI.transfer(c);
      digitalWrite(CS, HIGH);
    }
    void data(const uint8_t *bytes, size_t count) {
      digitalWrite(DC, HIGH);
      digitalWrite(CS, LOW);
      SPI.writeBytes(bytes, count);
      digitalWrite(CS, HIGH);
    }
    void reg(uint8_t c, std::initializer_list<uint8_t> d) {
      cmd(c);
      data(d.begin(), d.size());
    }
    void plane(uint8_t c, const uint8_t *pixels, size_t offset) {
      uint8_t zero[50] = {};
      cmd(c);
      for (size_t row = 0; row < FRAME_HEIGHT; ++row)
        data(pixels ? pixels + row * FRAME_STRIDE + offset : zero, 50);
    }
  };
} // namespace avolyn
