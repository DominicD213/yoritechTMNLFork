#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <cstring>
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
    void begin() {
      pinMode(PWR, OUTPUT);
      digitalWrite(PWR, LOW);
      pinMode(BUSY, INPUT_PULLUP);
      for (int p : {RST, DC, CS, CLK, DIN}) {
        pinMode(p, OUTPUT);
        digitalWrite(p, LOW);
      }
    }
    const char *refresh(const uint8_t *pixels) {
      if (!pixels) return "display_no_frame";
      digitalWrite(PWR, HIGH);
      delay(100);
      SPI.begin(CLK, -1, DIN, -1);
      SPI.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
      digitalWrite(CS, HIGH);
      digitalWrite(RST, HIGH);
      delay(200);
      digitalWrite(RST, LOW);
      delay(1);
      digitalWrite(RST, HIGH);
      delay(200);
      const char *err = nullptr;
      if (!idle(5000)) err = "display_reset_busy_timeout";
      if (!err) {
        cmd(0x12);
        delay(20);
        if (!idle(5000)) err = "display_init_busy_timeout";
      }
      if (!err) {
        reg(0x11, {0x01});
        reg(0x44, {0x00, 0x31});
        reg(0x45, {0x0f, 0x01, 0x00, 0x00});
        reg(0x4e, {0x00});
        reg(0x4f, {0x0f, 0x01});
        if (!idle(5000)) err = "display_master_busy_timeout";
      }
      if (!err) {
        reg(0x91, {0x00});
        reg(0xc4, {0x31, 0x00});
        reg(0xc5, {0x0f, 0x01, 0x00, 0x00});
        reg(0xce, {0x31});
        reg(0xcf, {0x0f, 0x01});
        if (!idle(5000)) err = "display_slave_busy_timeout";
      }
      if (!err) {
        // Vendor dual-IC mapping: both halves transfer 50 bytes, overlap at byte 49.
        plane(0x24, pixels, 0);
        plane(0x26, nullptr, 0);
        plane(0xa4, pixels, 49);
        plane(0xa6, nullptr, 0);
        reg(0x22, {0xf7});
        cmd(0x20);
        uint32_t start = millis();
        while (digitalRead(BUSY) == LOW && uint32_t(millis() - start) < 1000)
          delay(1);
        if (digitalRead(BUSY) == LOW)
          err = "display_no_busy_transition";
        else if (!idle(20000))
          err = "display_refresh_timeout";
      }
      if (!err) {
        reg(0x10, {0x03});
        delay(2000);
      }
      SPI.endTransaction();
      SPI.end();
      for (int p : {RST, DC, CS, CLK, DIN}) {
        pinMode(p, OUTPUT);
        digitalWrite(p, LOW);
      }
      digitalWrite(PWR, LOW);
      return err;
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
