#pragma once
#include "avolyn_preset_store.h"

namespace avolyn {
// Separate versioned NVS keys leave the original bitmap catalog readable on rollback.
// NVS validates blob integrity. Match the durable frame identity before using metadata.
struct SavedClockV1 {
  char frame[32], preset[32], digest[64];
  uint32_t changes[4];
  int16_t offsets[4], offset;
  uint16_t x, y;
  uint8_t scale, dateScale, format24, dark;
};

inline const char *clockKey(unsigned slot) {
  return slot == 1 ? "v1_1" : slot == 2 ? "v1_2" : "v1_3";
}

template<class Store>
bool saveClock(Store &prefs, unsigned slot, const PresetRecord &r, const LayoutClock &c) {
  if (!r.valid || slot < 1 || slot > 3) return false;
  const char *key = clockKey(slot);
  if (!c.scale) return !prefs.isKey(key) || prefs.remove(key);
  SavedClockV1 v;
  std::memset(&v, 0, sizeof(v));
  std::memcpy(v.frame, r.frameId, 32);
  std::memcpy(v.preset, r.presetId, 32);
  std::memcpy(v.digest, r.sha256, 64);
  v.x = c.x; v.y = c.y; v.offset = c.offset;
  v.scale = c.scale; v.dateScale = c.dateScale;
  v.format24 = c.format24; v.dark = c.dark;
  for (unsigned i = 0; i < 4; ++i) {
    v.changes[i] = c.changes[i].unixTime;
    v.offsets[i] = c.changes[i].offset;
  }
  // The upload timestamp is deliberately excluded. A minute tick never writes flash.
  SavedClockV1 old;
  if (prefs.getBytesLength(key) == sizeof(old) && prefs.getBytes(key, &old, sizeof(old)) == sizeof(old)
      && !std::memcmp(&old, &v, sizeof(v))) return true;
  return prefs.putBytes(key, &v, sizeof(v)) == sizeof(v);
}

template<class Store>
bool readClock(Store &prefs, unsigned slot, const PresetRecord &r, LayoutClock &out) {
  if (!r.valid || slot < 1 || slot > 3) return false;
  SavedClockV1 v;
  const char *key = clockKey(slot);
  if (prefs.getBytesLength(key) != sizeof(v) || prefs.getBytes(key, &v, sizeof(v)) != sizeof(v)
      || std::memcmp(v.frame, r.frameId, 32) || std::memcmp(v.preset, r.presetId, 32)
      || std::memcmp(v.digest, r.sha256, 64)) return false;
  LayoutClock c;
  c.x = v.x; c.y = v.y; c.offset = v.offset;
  c.scale = v.scale; c.dateScale = v.dateScale;
  if (v.format24 > 1 || v.dark > 1 || !c.scale || c.scale > 8 || c.dateScale > 3 ||
      c.offset < -840 || c.offset > 840) return false;
  c.format24 = v.format24; c.dark = v.dark;
  if (c.x + c.width() > FRAME_WIDTH || c.y + c.height() > FRAME_HEIGHT) return false;
  for (unsigned i = 0; i < 4; ++i) {
    if (v.offsets[i] < -840 || v.offsets[i] > 840) return false;
    if (v.changes[i] && i && (!v.changes[i-1] || v.changes[i] <= v.changes[i-1])) return false;
    c.changes[i].unixTime = v.changes[i];
    c.changes[i].offset = v.offsets[i];
  }
  out = c;
  return true;
}
}
