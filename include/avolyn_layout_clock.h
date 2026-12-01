#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace avolyn {
  struct ClockChange {
    uint32_t unixTime = 0;
    int16_t offset = 0;
  };
  struct LayoutClock {
    uint32_t unixTime = 0;
    int16_t offset = 0;
    uint16_t x = 0, y = 0;
    uint8_t scale = 0, dateScale = 0;
    bool format24 = false, dark = false;
    ClockChange changes[4] = {};
    unsigned width() const {
      unsigned a = 29u * scale + (format24 ? 0u : 2u * scale + 11u * (scale > 1 ? scale / 2 : 1)), b = 59u * dateScale;
      return a > b ? a : b;
    }
    unsigned height() const { return dateScale ? 8 * scale + 2 + 7 * dateScale : 7 * scale; }
    uint32_t minute(uint64_t elapsedMs) const {
      if (!scale) return 0;
      uint64_t utc = unixTime + elapsedMs / 1000;
      int minutes = offset;
      for (const auto &c : changes)
        if (c.unixTime && utc >= c.unixTime) minutes = c.offset;
      return static_cast<uint32_t>((static_cast<int64_t>(utc) + minutes * 60) / 60);
    }
  };
// Renders the same five-column glyphs and geometry as the desktop clock widget.
  inline void paintClock(uint8_t *pixels, size_t stride, const LayoutClock &c, uint32_t minute) {
    static constexpr char chars[] = "0123456789: ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static constexpr uint8_t glyphs[][5] = {
        {62, 81, 73, 69, 62}, // 0
        {0, 66, 127, 64, 0}, // 1
        {66, 97, 81, 73, 70}, // 2
        {33, 65, 69, 75, 49}, // 3
        {24, 20, 18, 127, 16}, // 4
        {39, 69, 69, 69, 57}, // 5
        {60, 74, 73, 73, 48}, // 6
        {1, 113, 9, 5, 3}, // 7
        {54, 73, 73, 73, 54}, // 8
        {6, 73, 73, 41, 30}, // 9
        {0, 0, 36, 0, 0}, // :
        {0, 0, 0, 0, 0}, //
        {126, 17, 17, 17, 126}, // A
        {127, 73, 73, 73, 54}, // B
        {62, 65, 65, 65, 34}, // C
        {127, 65, 65, 34, 28}, // D
        {127, 73, 73, 73, 65}, // E
        {127, 9, 9, 9, 1}, // F
        {62, 65, 73, 73, 122}, // G
        {127, 8, 8, 8, 127}, // H
        {0, 65, 127, 65, 0}, // I
        {32, 64, 65, 63, 1}, // J
        {127, 8, 20, 34, 65}, // K
        {127, 64, 64, 64, 64}, // L
        {127, 2, 12, 2, 127}, // M
        {127, 4, 8, 16, 127}, // N
        {62, 65, 65, 65, 62}, // O
        {127, 9, 9, 9, 6}, // P
        {62, 65, 81, 33, 94}, // Q
        {127, 9, 25, 41, 70}, // R
        {70, 73, 73, 73, 49}, // S
        {1, 1, 127, 1, 1}, // T
        {63, 64, 64, 64, 63}, // U
        {31, 32, 64, 32, 31}, // V
        {63, 64, 56, 64, 63}, // W
        {99, 20, 8, 20, 99}, // X
        {7, 8, 112, 8, 7}, // Y
        {97, 81, 73, 69, 67}, // Z
    };

    auto pixel = [&](unsigned x, unsigned y, bool white) {
      auto &b = pixels[y * stride + x / 8];
      uint8_t mask = 0x80u >> (x % 8);
      if (white)
        b |= mask;
      else
        b &= ~mask;
    };
    for (unsigned y = c.y; y < c.y + c.height(); ++y)
      for (unsigned x = c.x; x < c.x + c.width(); ++x)
        pixel(x, y, !c.dark);
    auto line = [&](const char *s, unsigned left, unsigned top, unsigned scale) {
      for (unsigned i = 0; s[i]; ++i) {
        const char *p = std::strchr(chars, s[i]);
        if (!p) continue;
        for (unsigned col = 0; col < 5; col++)
          for (unsigned row = 0; row < 7; row++)
            if (glyphs[p - chars][col] & (1u << row))
              for (unsigned dy = 0; dy < scale; ++dy)
                for (unsigned dx = 0; dx < scale; ++dx)
                  pixel(left + (i * 6 + col) * scale + dx, top + row * scale + dy, c.dark);
      }
    };
    unsigned h = minute / 60 % 24, m = minute % 60;
    char s[20];
    if (c.format24)
      std::snprintf(s, sizeof(s), "%02u:%02u", h, m);
    else
      std::snprintf(s, sizeof(s), "%u:%02u", h % 12 ? h % 12 : 12, m);
    line(s, c.x, c.y, c.scale);
    if (!c.format24) {
      unsigned suffix = c.scale > 1 ? c.scale / 2 : 1;
      line(h < 12 ? "AM" : "PM", c.x + (std::strlen(s) * 6 + 1) * c.scale, c.y + 7 * (c.scale - suffix), suffix);
    }
    if (!c.dateScale) return;
  // Gregorian date from whole days since 1970. The 400-year era handles leap centuries.
    uint32_t days = minute / 1440, z = days + 719468, doe = z % 146097;
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint32_t mp = (5 * doy + 2) / 153, month = mp < 10 ? mp + 3 : mp - 9, day = doy - (153 * mp + 2) / 5 + 1;
    static const char *const weekdays[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    static const char *const months[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                         "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    std::snprintf(s, sizeof(s), "%s %s %u", weekdays[(days + 4) % 7], months[month - 1], unsigned(day));
    line(s, c.x, c.y + 8 * c.scale + 2, c.dateScale);
  }
} // namespace avolyn
