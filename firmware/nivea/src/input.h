#pragma once

#include <stdint.h>

class TwoWire;

enum class InputKind { UserPressed, Shutdown, TouchSample };

struct TouchPoint {
    int16_t x;
    int16_t y;
};

struct InputEvent {
    static constexpr uint8_t MaxPoints = 5;
    InputKind kind = InputKind::TouchSample;
    uint8_t count = 0;
    TouchPoint points[MaxPoints] = {};
};

namespace Input {
bool begin(TwoWire &wire, bool busReady, int width, int height);
bool poll(InputEvent &event);
uint32_t nextWaitMs(uint32_t now);
void setLowPower(bool enabled);
void prepareDeepSleep();
}