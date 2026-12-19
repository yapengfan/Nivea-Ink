#include "power_manager.h"

#include "ble_server.h"
#include "input.h"

#include <Arduino.h>
#include <esp32-hal-cpu.h>
#include "deadline.h"
#include "power_stats.h"
#include "sleep_guard.h"

namespace {
constexpr uint32_t UserIdleMs = 60000;
// Keep the radio's existing burst window. The CPU can drop sooner between
// messages; a new write wakes the loop before delivery and JSON projection.
constexpr uint32_t BleRadioHoldMs = 2500;
constexpr uint32_t BleCpuHoldMs = 500;
constexpr uint32_t SingleWriteMs = 100;
constexpr uint32_t DiscoveryMs = 12000; // one complete 10 s Bridge scan plus margin
constexpr uint32_t RetryMs = 1000;
#if defined(NIVEA_AUTO_PM)
// Give USB Serial/JTAG time to enumerate after a touch or button wake.
// This inhibits light sleep, not the RTOS frequency governor.
constexpr uint32_t InteractionMs = 5000;
bool interactive = false, discoveryHeld = false;
#endif

Power::Mode currentMode = Power::Mode::Uninitialized;
uint32_t lastUserActivity = 0, lastBleActivity = 0;
uint32_t lastBulk = 0;
bool userHeld = false, bleHeld = false, radioIdle = false, bulkHeld = false;
bool displayBoost = false;
uint32_t failedTarget = 0, failedAt = 0;

const char *modeName(Power::Mode mode) {
    switch (mode) {
    case Power::Mode::Active: return "ACTIVE";
    case Power::Mode::ConnectedIdle: return "CONNECTED_IDLE";
    case Power::Mode::DisconnectedStandby: return "DISCONNECTED_STANDBY";
    default: return "UNINITIALIZED";
    }
}

// Only the application task changes the CPU clock. A failed transition is
// retried at a bounded rate; never drive the panel on an unverified clock.
bool setClock(uint32_t now, uint32_t target) {
#if defined(NIVEA_AUTO_PM)
    if (failedTarget == target && Deadline::after(now, failedAt, RetryMs)) return false;
    if (AutoSleep::requestFast(target == 240)) {
        failedTarget = 0;
        return true;
    }
#else
    if (getCpuFrequencyMhz() == target) {
        failedTarget = 0;
        return true;
    }
    if (failedTarget == target && Deadline::after(now, failedAt, RetryMs))
        return false;
    if (setCpuFrequencyMhz(target) && getCpuFrequencyMhz() == target) {
        failedTarget = 0;
        return true;
    }
#endif
    failedTarget = target;
    failedAt = now;
    Serial.printf("[POWER] CPU change failed: requested=%u MHz actual=%u MHz\n",
                  unsigned(target), unsigned(getCpuFrequencyMhz()));
    return false;
}
}

void Power::begin(uint32_t now) {
#if defined(NIVEA_AUTO_PM)
    interactive = discoveryHeld = false;
    AutoSleep::begin();
#endif
    lastUserActivity = now;
    userHeld = true;
    lastBleActivity = lastBulk = failedTarget = 0;
    bulkHeld = false;
    displayBoost = bleHeld = radioIdle = false;
    currentMode = Mode::Uninitialized;
    setClock(now, 240);
    Energy::counts().cpu.change(millis(), getCpuFrequencyMhz(), false);
}

void Power::noteUserActivity(uint32_t now) {
    lastUserActivity = now;
    userHeld = true;
    update(now);
}

bool Power::noteWork(uint32_t now) {
    // The caller executes the entire synchronous waveform before update().
    // A display-only transaction need not renegotiate the radio or wake touch.
    displayBoost = true;
    const bool ready = setClock(now, 240);
    Energy::counts().cpu.change(millis(), getCpuFrequencyMhz(), false);
    return ready;
}

void Power::update(uint32_t now) {
    const uint32_t activity = BleServer::lastActivityMs();
    const bool newActivity = lastBleActivity != activity;
    const uint32_t bulk = BleServer::lastBulkMs();
    if (bulk != lastBulk) {
        lastBulk = bulk;
        bulkHeld = true;
        now = millis();
    }
    if (newActivity) {
        lastBleActivity = activity;
        bleHeld = true;
        now = millis(); // The callback may have published a tick newer than 'now'.
    }
    // Expire the latches so a stale timestamp cannot become active on wrap.
    userHeld = userHeld && Deadline::after(now, lastUserActivity, UserIdleMs);
    bulkHeld = bulkHeld && Deadline::after(now, lastBulk, BleRadioHoldMs);
    bleHeld = bleHeld && Deadline::after(now, lastBleActivity, bulkHeld ? BleCpuHoldMs : SingleWriteMs);
    const bool bleBurst = bleHeld;
    const bool connected = BleServer::connected();
    const Mode desired = (userHeld || bleBurst) ? Mode::Active
                        : connected ? Mode::ConnectedIdle : Mode::DisconnectedStandby;
    const bool discovery = userHeld && Deadline::after(now, lastUserActivity, DiscoveryMs);
#if defined(NIVEA_AUTO_PM)
    // A local gesture needs fast touch, not a minute of short BLE intervals.
    // The first train of writes or a reconnect always gets the bulk lease.
    discoveryHeld = discovery;
    const bool idleRadio = !bulkHeld && !discovery;
#else
    const bool active = desired == Mode::Active;
    const bool idleRadio = !bulkHeld && !(connected ? userHeld : discovery);
#endif
    const bool changeMode = currentMode != desired;
    const bool changeRadio = currentMode == Mode::Uninitialized || idleRadio != radioIdle;

#if defined(NIVEA_AUTO_PM)
    // RTOS CPU_MAX covers runnable work. The extra explicit lease protects
    // only startup and the synchronous EPD transaction (including failures).
    if (currentMode == Mode::Uninitialized || displayBoost || failedTarget)
        setClock(now, 80);
    const bool busy = userHeld && Deadline::after(now, lastUserActivity, InteractionMs);
    if (currentMode == Mode::Uninitialized || busy != interactive) {
        interactive = busy;
        AutoSleep::setInteractive(busy);
        Input::setLowPower(!busy);
    }
#else
    if (changeMode || displayBoost || failedTarget)
        setClock(now, active ? 240 : 80);
    if (changeMode)
        Input::setLowPower(!active);
#endif
    Energy::counts().cpu.change(millis(), getCpuFrequencyMhz(), bleBurst && !userHeld);
    displayBoost = false;
    if (changeRadio) {
        BleServer::setLowPower(idleRadio);
        radioIdle = idleRadio;
    }
    currentMode = desired;
    if (changeMode || changeRadio)
        Serial.printf("[POWER] mode=%s cpu=%u MHz user=%u burst=%u radio_request=%s\n",
                      modeName(desired), unsigned(getCpuFrequencyMhz()), unsigned(userHeld),
                      unsigned(bleBurst), radioIdle ? "idle" : "active");
}

uint32_t Power::nextWaitMs(uint32_t now) {
    if (displayBoost || currentMode == Mode::Uninitialized)
        return 0;
    uint32_t wait = UINT32_MAX;
    if (userHeld)
        wait = Deadline::after(now, lastUserActivity, UserIdleMs);
#if defined(NIVEA_AUTO_PM)
    if (interactive)
        wait = Deadline::sooner(wait, Deadline::after(now, lastUserActivity, InteractionMs));
    // DFS automatically drops the cores on block. The BLE activity
    // indicator expires on the next regular pass, without a 100/500 ms
    // wake just for accounting. Only the last radio lease changes GAP.
    if (discoveryHeld || bulkHeld) {
        const auto discovery = discoveryHeld ? Deadline::after(now, lastUserActivity, DiscoveryMs) : 0;
        const auto train = bulkHeld ? Deadline::after(now, lastBulk, BleRadioHoldMs) : 0;
        wait = Deadline::sooner(wait, Deadline::both(discovery, train));
    }
#else
    if (bleHeld && !userHeld)
        wait = Deadline::sooner(wait, Deadline::after(now, lastBleActivity, bulkHeld ? BleCpuHoldMs : SingleWriteMs));
    if (bulkHeld)
        wait = Deadline::sooner(wait, Deadline::after(now, lastBulk, BleRadioHoldMs));
#endif
    if (failedTarget)
        wait = Deadline::sooner(wait, Deadline::after(now, failedAt, RetryMs));
    return wait;
}

const char *Power::modeLabel() { return modeName(currentMode); }
