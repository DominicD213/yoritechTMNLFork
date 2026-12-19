// g++ -std=c++11 -Iinclude scripts/test_clock_recovery.cpp -o /tmp/test-clock && /tmp/test-clock
#include "avolyn_clock_recovery.h"
#include <cassert>
#include <string>
using namespace avolyn;
struct Memory {
  std::string bytes;
  unsigned writes = 0;
  bool isKey(const char *) { return !bytes.empty(); }
  bool remove(const char *) { bytes.clear(); return true; }
  size_t getBytesLength(const char *) { return bytes.size(); }
  size_t getBytes(const char *, void *p, size_t n) { bytes.copy((char*)p,n); return bytes.size(); }
  size_t putBytes(const char *, const void *p, size_t n) {
    ++writes; bytes.assign((const char*)p,n); return n;
  }
};
int main() {
  Memory prefs;
  PresetRecord r;
  r.valid = true;
  std::memset(r.frameId,'a',32);
  std::memset(r.sha256,'b',64);
  LayoutClock c, saved;
  c.scale = 3; c.dateScale = 2; c.x = 35; c.y = 20; c.offset = -300; c.dark = true;
  c.unixTime = 1700000000;
  c.changes[0].unixTime = 1800000060;
  c.changes[0].offset = -240;
  assert(!readClock(prefs,1,r,saved));
  assert(saveClock(prefs,1,r,c));
  c.unixTime += 60;
  assert(saveClock(prefs,1,r,c) && prefs.writes == 1);
  r.sha256[0] = 'c';
  assert(!readClock(prefs,1,r,saved));
  r.sha256[0] = 'b';
  assert(readClock(prefs,1,r,saved) && saved.x == 35 && saved.dark && !saved.unixTime);
  FrameReceiver frames([](const uint8_t *, size_t, char *digest) {
    std::memset(digest, 'b', 64); digest[64] = 0; return true;
  });
  auto select = [&](unsigned n) {
    assert(!frames.installActive(std::unique_ptr<uint8_t[]>(new uint8_t[FRAME_BYTES]()), r.frameId,r.sha256,n));
  };
  select(1);
  frames.recoverSlotClock(1,saved,0,100);
  assert(!frames.clockMinute(100));
  frames.recoverSlotClock(1,saved,1800000000,200);
  assert(frames.clockMinute(200) == 30000000 - 300);
  assert(frames.clockMinute(60200) == 30000001 - 240);
  select(2);
  assert(!frames.clockMinute(60200));
  select(1);
  assert(frames.clockMinute(120200) == 30000002 - 240);
  // If SNTP arrives after the desktop sends a live overlay, preserve that overlay.
  PresetTarget live;
  live.liveSlot = 1;
  live.clock = c;
  live.clock.x = 72;
  const char *id = "cccccccccccccccccccccccccccccccc";
  assert(!frames.begin(id, r.sha256, 120300, live));
  uint8_t chunk[FRAME_CHUNK_BYTES] = {};
  for (size_t n = 0; n < FRAME_BYTES; n += sizeof(chunk)) {
    size_t left = FRAME_BYTES - n;
    assert(!frames.chunk(id, n, chunk, left < sizeof(chunk) ? left : sizeof(chunk), 120400));
  }
  assert(!frames.commit(id, 120500));
  frames.recoverSlotClock(1, saved, 1800000180, 120600);
  assert(frames.clock().x == 72);
  select(1);
  assert(frames.clock().x == 35);
  prefs.bytes.resize(4);
  assert(!readClock(prefs,1,r,saved));
  assert(saveClock(prefs,1,r,c));
  assert(saveClock(prefs,1,r,LayoutClock()) && prefs.bytes.empty());
}
