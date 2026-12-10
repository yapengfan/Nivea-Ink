#pragma once

#include <stdint.h>

namespace Power {
enum class Mode : uint8_t {
    Uninitialized,
    Active,
    ConnectedIdle,
    DisconnectedStandby
};

void begin(uint32_t now);
void noteUserActivity(uint32_t now);
void noteWork(uint32_t now);
void update(uint32_t now);
uint32_t loopDelayMs();
const char *modeLabel();
}
