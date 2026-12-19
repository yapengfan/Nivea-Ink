#pragma once

#include <stdint.h>
#include "navigation.h"

class TwoWire;

enum class InputKind { UserPressed, Shutdown, TouchSample, CapturedGesture };

struct TouchPoint {
    int16_t x;
    int16_t y;
};

struct InputEvent {
    static constexpr uint8_t MaxPoints = 5;
    InputKind kind = InputKind::TouchSample;
    uint8_t count = 0;
    TouchPoint points[MaxPoints] = {};
    Gesture completed{};
};

namespace Input {
bool begin(TwoWire &wire, bool busReady, int width, int height);
bool poll(InputEvent &event);
uint32_t nextWaitMs(uint32_t now);
void setLowPower(bool enabled);
void prepareDeepSleep();
#if defined(NIVEA_AUTO_PM)
bool armLightWake();
void disarmLightWake();
#endif
bool beginCapture(const GestureReader &reader);
void endCapture(GestureReader &reader, bool sameView, bool safeTap);
}