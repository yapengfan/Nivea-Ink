#include "power_manager.h"

#include "ble_server.h"
#include "input.h"

#include <Arduino.h>
#include <esp32-hal-cpu.h>

namespace {
constexpr uint32_t UserIdleMs = 60000;
constexpr uint32_t BurstHoldMs = 2500;

Power::Mode currentMode = Power::Mode::Uninitialized;
uint32_t lastUserActivity = 0;
uint32_t lastWorkActivity = 0;
bool hasWorkActivity = false;

const char *modeName(Power::Mode mode) {
    switch (mode) {
    case Power::Mode::Active: return "ACTIVE";
    case Power::Mode::ConnectedIdle: return "CONNECTED_IDLE";
    case Power::Mode::DisconnectedStandby: return "DISCONNECTED_STANDBY";
    default: return "UNINITIALIZED";
    }
}

uint32_t loopDelay(Power::Mode mode) {
    switch (mode) {
    case Power::Mode::ConnectedIdle: return 20;
    case Power::Mode::DisconnectedStandby: return 50;
    default: return 1;
    }
}

void applyMode(Power::Mode mode) {
    const bool lowPower = mode != Power::Mode::Active;
    const uint32_t targetCpuMHz = lowPower ? 80 : 240;
    const uint32_t currentCpuMHz = getCpuFrequencyMhz();

    if (currentCpuMHz != targetCpuMHz && !setCpuFrequencyMhz(targetCpuMHz)) {
        Serial.printf("[POWER] CPU frequency change failed: requested=%u MHz current=%u MHz\n",
                      unsigned(targetCpuMHz), unsigned(getCpuFrequencyMhz()));
    }

    Input::setLowPower(lowPower);
    BleServer::setLowPower(lowPower);
    currentMode = mode;

    Serial.printf("[POWER] mode=%s cpu=%u MHz loop=%u ms touch_poll=%u ms ble=%s\n",
                  modeName(mode), unsigned(getCpuFrequencyMhz()), unsigned(loopDelay(mode)),
                  lowPower ? 250u : 50u, lowPower ? "low-duty" : "active");
}
}

void Power::begin(uint32_t now) {
    lastUserActivity = now;
    lastWorkActivity = 0;
    hasWorkActivity = false;
    currentMode = Mode::Uninitialized;
    setCpuFrequencyMhz(240);
}

void Power::noteUserActivity(uint32_t now) {
    lastUserActivity = now;
    if (currentMode != Mode::Active)
        applyMode(Mode::Active);
}

void Power::noteWork(uint32_t now) {
    lastWorkActivity = now;
    hasWorkActivity = true;
    if (currentMode != Mode::Active)
        applyMode(Mode::Active);
}

void Power::update(uint32_t now) {
    const bool userActive = now - lastUserActivity < UserIdleMs;
    const bool workActive = hasWorkActivity && now - lastWorkActivity < BurstHoldMs;
    const uint32_t bleActivity = BleServer::lastActivityMs();
    const bool bleActive = bleActivity != 0 && millis() - bleActivity < BurstHoldMs;
    const bool connected = BleServer::connected();

    const Mode desired = (userActive || workActive || bleActive)
                             ? Mode::Active
                             : connected ? Mode::ConnectedIdle : Mode::DisconnectedStandby;
    if (desired != currentMode)
        applyMode(desired);
}

uint32_t Power::loopDelayMs() {
    return loopDelay(currentMode);
}

const char *Power::modeLabel() { return modeName(currentMode); }
