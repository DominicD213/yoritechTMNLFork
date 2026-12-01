#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace avolyn {
  // Prototype only: vendor requires periodic cleaning, but specifies no safe count.
  constexpr unsigned MAX_PARTIAL_REFRESHES = 20;
  enum class RefreshPlan { Unchanged, Partial, Full };
  inline RefreshPlan planRefresh(const uint8_t *previous, const uint8_t *next, size_t bytes, unsigned partialCount) {
    if (!previous) return RefreshPlan::Full;
    if (std::memcmp(previous, next, bytes) == 0) return RefreshPlan::Unchanged;
    return partialCount < MAX_PARTIAL_REFRESHES ? RefreshPlan::Partial : RefreshPlan::Full;
  }
} // namespace avolyn
