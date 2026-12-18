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
// Call on the presenter task only. update() releases the synchronous boost.
bool noteWork(uint32_t now);
void update(uint32_t now);
uint32_t nextWaitMs(uint32_t now);
const char *modeLabel();
}
