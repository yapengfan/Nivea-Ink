#pragma once
#include <stdint.h>

namespace Deadline {
// Intervals are short, and all clock samples are unsigned millis() deltas.
constexpr uint32_t after(uint32_t now, uint32_t since, uint32_t period) {
    return now - since >= period ? 0u : period - (now - since);
}

constexpr uint32_t sooner(uint32_t a, uint32_t b) { return a < b ? a : b; }
constexpr uint32_t both(uint32_t a, uint32_t b) { return a > b ? a : b; }
} // namespace Deadline
