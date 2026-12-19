#!/usr/bin/env python3
"""Host-only checks for reboot Wi-Fi reconnection scheduling; never accesses hardware."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = r'''
#include "avolyn_wifi_reconnect.h"
#include "avolyn_boot_history.h"
#include <cassert>
#include <cstdint>
#include <iostream>
struct FakeNvs {
  avolyn::BootHistory saved;
  size_t bytes = 0;
  unsigned writes = 0;
  bool fail = false, corrupt = false;
  bool isKey(const char *) { return bytes != 0; }
  size_t getBytesLength(const char *) { return bytes; }
  size_t getBytes(const char *, void *out, size_t size) {
    assert(size == sizeof(saved));
    std::memcpy(out, &saved, size);
    return bytes;
  }
  size_t putBytes(const char *, const void *data, size_t size) {
    ++writes;
    assert(size == sizeof(saved));
    if (fail) return 0;
    std::memcpy(&saved, data, size);
    if (corrupt) saved.schema = 0;
    return bytes = size;
  }
};

void testBootHistory() {
  FakeNvs nvs;
  for (unsigned reason = 1; reason <= 10; ++reason) {
    avolyn::BootHistory boot;
    assert(boot.append(nvs, reason));
    assert(boot.number == reason && boot.used == (reason < 8 ? reason : 8));
    for (unsigned j = 0; j < boot.used; ++j) assert(boot.reasons[j] == reason - j);
    assert(nvs.writes == reason);
  }
  avolyn::BootHistory boot;
  nvs.fail = true;
  assert(!boot.append(nvs, 1) && boot.used == 0 && nvs.saved.number == 10);
  nvs.fail = false;
  nvs.saved.number = UINT32_MAX;
  assert(boot.append(nvs, 9) && boot.number == 1 && boot.reasons[0] == 9);
  avolyn::BootHistory bad;
  nvs.corrupt = true;
  assert(!bad.append(nvs, 6) && bad.used == 0);
  const auto writes = nvs.writes;
  assert(!bad.append(nvs, 7) && nvs.writes == writes);
  nvs.bytes = 3;
  assert(!bad.append(nvs, 1) && nvs.writes == writes);
}

int main() {
  testBootHistory();
  using avolyn::shouldRetrySavedWifi;
  using avolyn::wifiRetryDelayMs;
  assert(wifiRetryDelayMs(0) == 2000U);
  assert(wifiRetryDelayMs(1) == 2000U);
  assert(wifiRetryDelayMs(2) == 4000U);
  assert(wifiRetryDelayMs(3) == 8000U);
  assert(wifiRetryDelayMs(4) == 16000U);
  assert(wifiRetryDelayMs(5) == 30000U);
  assert(wifiRetryDelayMs(255) == 30000U);
  assert(!shouldRetrySavedWifi(false, false, false, 999999, 2000)); // No saved credentials.
  assert(!shouldRetrySavedWifi(true, false, true, 999999, 2000)); // Already online.
  assert(!shouldRetrySavedWifi(false, true, true, 999999, 2000)); // Attempt in progress.
  assert(!shouldRetrySavedWifi(false, false, true, 1999, 2000)); // Respect backoff.
  assert(shouldRetrySavedWifi(false, false, true, 2000, 2000));
  assert(shouldRetrySavedWifi(false, false, true, 30000, wifiRetryDelayMs(255)));
  // Unsigned millis() subtraction works after the 32-bit timer wraps.
  const uint32_t previous = UINT32_MAX - 1000;
  assert(!shouldRetrySavedWifi(false, false, true, uint32_t(998U - previous), 2000));
  assert(shouldRetrySavedWifi(false, false, true, uint32_t(999U - previous), 2000));
  assert(!avolyn::wifiAttemptExpired(15000, false, 0));
  assert(!avolyn::wifiAttemptExpired(29999, false, 0));
  assert(avolyn::wifiAttemptExpired(30000, false, 0));
  assert(!avolyn::wifiAttemptExpired(31000, true, 2000));
  assert(avolyn::wifiAttemptExpired(31000, true, 15000));
  assert(avolyn::wifiAttemptExpired(45000, true, 1000));
  using avolyn::wifiAttemptFailed;
  assert(!wifiAttemptFailed(1999, 0, false, 0, true));
  assert(wifiAttemptFailed(2000, 0, false, 0, true));
  assert(!wifiAttemptFailed(30001, 0, true, 30001, true));
  assert(!wifiAttemptFailed(31000, 0, true, 30001, true));
  assert(wifiAttemptFailed(45000, 0, true, 30001, false));
  assert(!wifiAttemptFailed(0, UINT32_MAX - 3000, true, UINT32_MAX, true));
  assert(wifiAttemptFailed(14999, UINT32_MAX - 3000, true, UINT32_MAX, false));
  std::cout << "Boot history, storage failure, Wi-Fi backoff and rollover tests passed.\n";
}
'''
with tempfile.TemporaryDirectory(prefix="avolyn-wifi-") as folder:
    cpp = Path(folder) / "wifi_retry.cpp"
    exe = Path(folder) / "wifi_retry"
    cpp.write_text(source)
    subprocess.run(
        [os.environ.get("CXX", "g++"), "-std=c++11", "-Wall", "-Wextra", "-Werror",
         *shlex.split(os.environ.get("CXXFLAGS", "")), "-I" + str(root / "include"), str(cpp), "-o", str(exe)],
        check=True
    )
    subprocess.run([str(exe)], check=True)
