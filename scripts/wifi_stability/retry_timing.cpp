// Host-only characterization of the existing decision function. No radio access.
// An old terminal status and a fresh rejection currently have the same bool input.
#include "avolyn_wifi_reconnect.h"

#include <cassert>
#include <cstdint>
#include <iostream>

static void checkAttempt(uint32_t start) {
  const auto failed = [start](uint32_t elapsed, bool associated, bool rejected) {
    return avolyn::wifiAttemptFailed(start + elapsed, start, associated, start + 1900u, rejected);
  };

  // Hold a rejection from the previous attempt across a new begin(). The
  // helper has no event generation to distinguish that from a fresh rejection.
  assert(!failed(1999, false, true));
  assert(failed(2000, false, true));
  assert(!failed(2000, false, false));
  assert(!failed(29999, false, false));
  assert(failed(30000, false, false));

  // Association at 1.9 s protects DHCP against the stale status.
  assert(!failed(2000, true, true));
  assert(!failed(16899, true, true));
  assert(failed(16900, true, true));

  // A late association still hits the combined deadline.
  assert(!avolyn::wifiAttemptFailed(start + 44998u, start, true, start + 29999u, false));
  assert(avolyn::wifiAttemptFailed(start + 45000u, start, true, start + 29999u, false));
}

int main() {
  checkAttempt(1000u);
  checkAttempt(UINT32_MAX - 1500u);
  assert(!avolyn::shouldRetrySavedWifi(false, true, true, 90000u, 2000u));
  assert(!avolyn::shouldRetrySavedWifi(false, false, false, 90000u, 2000u));
  std::cout << "Characterized the 2 s rejection path, join and DHCP deadlines, retry guards and rollover.\n";
}
