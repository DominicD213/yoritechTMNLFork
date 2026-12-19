#pragma once

#include <cstdint>
#include <cstring>

namespace avolyn {
  // A single, versioned NVS value. No timestamps until the board has a clock.
  // Access only in setup(), before the USB and network status handlers start.
  struct BootHistory {
    uint32_t number = 0;
    uint8_t reasons[8] = {}; // newest first, including this boot
    uint8_t used = 0;
    uint8_t schema = 1;
    uint8_t reserved[2] = {};

    template <class Store> bool append(Store &store, uint8_t reason) {
      const char *key = "boots_v1";
      BootHistory next;
      if (store.isKey(key)) {
        if (store.getBytesLength(key) != sizeof(next) || store.getBytes(key, &next, sizeof(next)) != sizeof(next) ||
            next.schema != 1 || next.used == 0 || next.used > sizeof(next.reasons) || next.number == 0)
          return false;
      }
      if (++next.number == 0) next.number = 1;
      for (unsigned i = sizeof(next.reasons) - 1; i > 0; --i) next.reasons[i] = next.reasons[i - 1];
      next.reasons[0] = reason;
      if (next.used < sizeof(next.reasons)) ++next.used;
      if (store.putBytes(key, &next, sizeof(next)) != sizeof(next)) return false;
      BootHistory check;
      if (store.getBytes(key, &check, sizeof(check)) != sizeof(check) || std::memcmp(&next, &check, sizeof(next)))
        return false;
      *this = next;
      return true;
    }
  };
  static_assert(sizeof(BootHistory) == 16, "Unexpected boot history layout");
} // namespace avolyn
