#include <Arduino.h>
#include <algorithm>
#include <esp_heap_caps.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <epd_driver.h>
#include <utilities.h>
#include "ble_server.h"
#include "power_button.h"
#include "power_recovery.h"
#include "power_stats.h"
#include "sleep_guard.h"
#if defined(NIVEA_AUTO_PM)
#include <HWCDC.h>
#endif
#include <esp_system.h>
#endif
#include "loop_wake.h"
#include "application.h"
#include "display.h"
#include "input.h"
#include "bridge_client.h"
#include "clock_format.h"
#include "power_manager.h"
#include "firmware_version.h"
#include <esp32-hal-cpu.h>

#if defined(ARDUINO_ARCH_ESP32)
TaskHandle_t LoopWake::owner = nullptr;
#endif

namespace {
Display display;
Navigation navigation;
GestureReader gestures;
RefreshGate refresh;
ProductData state;
Focus::Timer focus(Focus::save);
Focus::View presentedFocus;
bool focusPresented = false;
int64_t focusWallAnchor = Focus::NoWall;
uint32_t focusWallTick = 0;
bool displayReady = false;
uint32_t displayFailedAt = 0, displayRetryDelay = 0;
constexpr uint32_t DisplayRetryInitialMs = 1000, DisplayRetryMaxMs = 60000;
uint32_t lastClockRead = 0, visibleRevision = 0;
Page visiblePage = Page::Count;

uint32_t lastBatterySample = 0, lastPanelOff = 0;
Battery::Reading shownBattery;

void logLoopStack(const char *stage) {
#if defined(ARDUINO_ARCH_ESP32)
    const auto free = uxTaskGetStackHighWaterMark(nullptr);
    Serial.printf("[STACK] loopTask stage=%s min_free_bytes=%u\n", stage, unsigned(free));
#else
    (void)stage;
#endif
}
uint16_t requestedSources = uint16_t(RefreshSource::Boot);
uint32_t refreshAttempts = 0;
uint32_t unchangedFrames = 0;

int64_t focusWall(uint32_t now) {
    return focusWallAnchor == Focus::NoWall ? Focus::NoWall : focusWallAnchor + (now - focusWallTick);
}
void syncFocusClock(uint32_t now) {
    // Local civil milliseconds for daily buckets. PCF8563 has one-second resolution.
    const auto sampled = Sync::rtcUtc(state.rtc, 0);
    const auto previous = focusWall(now);
    focusWallAnchor = sampled != Focus::NoWall && previous != Focus::NoWall &&
                          sampled <= previous && previous - sampled < 1000 ? previous : sampled;
    focusWallTick = now;
}
void publishFocus(RefreshSource source = RefreshSource::FocusTick) {
    const auto next = focus.view();
    // The daily total joins the next countdown refresh when its minute offset differs.
    if (!next.sameRefreshState(state.focus))
        state.changed(Page::Focus, source);
    state.focus = next;
}

bool sameRtcDate(const RtcReading &a, const RtcReading &b) {
    return a.valid == b.valid && (!a.valid ||
           (a.year == b.year && a.month == b.month && a.day == b.day));
}
bool sameMinute(const RtcReading &a, const RtcReading &b) {
    return sameRtcDate(a, b) && (!a.valid || (a.hour == b.hour && a.minute == b.minute));
}
void readClock(uint32_t now) {
    const auto next = Services::readRtc();
    if (!sameMinute(state.rtc, next)) {
        state.changed(Page::Today, RefreshSource::Rtc);
        state.changed(Page::Device, RefreshSource::Rtc);
    }
    if (state.rtc.valid != next.valid)
        state.changed(Page::Hardware, RefreshSource::Rtc);
    if (!sameRtcDate(state.rtc, next)) {
        state.changed(Page::Calendar, RefreshSource::Rtc);
        state.changed(Page::Focus, RefreshSource::Rtc);
    }
    state.rtc = next;
    lastClockRead = now;
}
#if defined(ARDUINO_ARCH_ESP32)
// Retained only across deep sleep. No boot counter or low-voltage writes to NVS.
RTC_DATA_ATTR uint32_t lowStage = 0;
unsigned bootStage = 0;
int bootWake = 0, bootMv = 0;

void logRecovery() {
    Serial.printf("[RECOVERY] reset=%d wake=%d prior_stage=%u boot_mv=%d\n",
                  int(esp_reset_reason()), bootWake, bootStage, bootMv);
}

Battery::Reading sampleAgain() {
    delay(400);
    return Battery::sample();
}

void reportEnergy(bool final = false) {
#if NIVEA_POWER_TRACE
    auto &c = Energy::counts();
    const uint32_t now = millis();
    if (!final && now - c.lastReport < 60000) return;
    c.lastReport = now;
    c.cpu.change(now, c.cpu.mhz, c.cpu.burst);
    // No NVS writes, additional sampling or periodic wake source.
#if defined(NIVEA_AUTO_PM)
    // IDF changes frequencies in idle/ISR context. Point samples do not
    // measure dwell in this build. Use PM profiling and wrapped calls.
    if (!HWCDC::isPlugged() || !Serial) return;
    AutoSleep::report();
    Serial.printf("[ENERGY] t_ms=%u ble_only_request_ms=%llu boosts=%u loops=%u\n",
                  unsigned(now), c.cpu.bleOnly, unsigned(c.cpu.bursts), unsigned(c.loops));
#else
    Serial.printf("[ENERGY] t_ms=%u fast_ms=%llu slow_ms=%llu other_ms=%llu ble_only_ms=%llu boosts=%u loops=%u\n",
                  unsigned(now), c.cpu.fast, c.cpu.slow, c.cpu.other, c.cpu.bleOnly,
                  unsigned(c.cpu.bursts), unsigned(c.loops));
#endif
    Serial.printf("[ENERGY] full=%u full_ms=%llu partial=%u partial_ms=%llu failed=%u failed_ms=%llu skips=%u\n",
                  unsigned(c.full), c.fullMs, unsigned(c.partial), c.partialMs, unsigned(c.failed),
                  c.failedMs, unsigned(unchangedFrames));
    Serial.printf("[ENERGY] samples=%u invalid=%u last_mv=%d min_mv=%d reset=%d brownout=%u shutdown=%u\n",
                  unsigned(c.samples), unsigned(c.invalid), c.lastMv, c.minMv, int(esp_reset_reason()),
                  unsigned(esp_reset_reason() == ESP_RST_BROWNOUT), unsigned(final));
    logRecovery(); // Also accessible when the USB host missed the boot messages.
    Serial.printf("[ENERGY] epd_enable_us=%llu enabled=%u\n",
                  epd_supply_on_us(), unsigned(epd_supply_enabled()));
    BleServer::reportTraffic();
#else
    (void)final;
#endif
}
void shutdownDevice(bool low = false, bool early = false) {
    constexpr auto key = gpio_num_t(BUTTON_1);
    static_assert(BUTTON_1 == 21, "H716 wake button");
    const bool keyArmed = esp_sleep_enable_ext0_wakeup(key, 0) == ESP_OK;
    if (!keyArmed && !low) {
        state.record("Wake configuration failed");
        return;
    }
    if (!low) {
        const auto now = millis();
        readClock(now);
        syncFocusClock(now);
        focus.tick(now, focusWall(now));
        if (!focus.checkpoint(focusWall(now))) {
            esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT0);
            state.record("Focus save failed");
            publishFocus(RefreshSource::FocusTick);
            return;
        }
    }
    // Low-voltage exits rely on the last persisted Focus transition and wall
    // clock, as for power loss. Do not write flash on a falling rail.
    if (!early) {
#if defined(NIVEA_AUTO_PM)
        AutoSleep::shutdown();
#endif
        reportEnergy(true);
        BleServer::stopForSleep();
    }
    // Arm AFTER AutoSleep::shutdown discards the IDF tickless-idle timer.
    lowStage = low ? Recovery::nextStage(lowStage, state.battery.mv) : 0;
    const uint32_t retry = Recovery::retrySeconds(lowStage);
    const bool timed = retry && esp_sleep_enable_timer_wakeup(uint64_t(retry) * 1000000) == ESP_OK;
    epd_poweroff_all();
    if (!early || !bootStage) {
        if (early) {
            // Cold low boot: put the touch controller to sleep once. Timer
            // probes must not wake it, mount storage, draw or start BLE.
            const bool bus = Services::begin();
            Input::begin(Services::bus(), bus, Display::Width, Display::Height);
        }
        detachInterrupt(digitalPinToInterrupt(BUTTON_1));
        Input::prepareDeepSleep();
    } else {
        rtc_gpio_deinit(key);
        pinMode(BUTTON_1, INPUT_PULLUP);
    }
    // The release guard also leaves the GT911 asleep for at least 80 ms
    // before an immediate EXT0 wake could reinitialize the shared I2C bus.
    const auto started = millis();
    ReleaseGuard release(started);
    bool keyWake = keyArmed;
    while (!release.ready(digitalRead(BUTTON_1) == LOW, millis())) {
        if (timed && millis() - started >= 2500) {
            // A held key must not cause a tight wake/reboot loop.
            if (keyArmed && esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT0) == ESP_OK)
                keyWake = false;
            break;
        }
        delay(5);
    }
    rtc_gpio_pullup_en(key);
    rtc_gpio_pulldown_dis(key);
    Serial.printf("[RECOVERY] sleep_low=%u mv=%d stage=%u retry_s=%u ext0=%u\n",
                  unsigned(low), state.battery.mv, unsigned(lowStage), timed ? retry : 0, unsigned(keyWake));
    esp_deep_sleep_start();
}

void checkBootPower() {
    const auto reset = esp_reset_reason();
    bootWake = int(esp_sleep_get_wakeup_cause());
    if (reset != ESP_RST_DEEPSLEEP || lowStage > Recovery::LastStage) lowStage = 0;
    bootStage = lowStage;
    // QP5 must be initialized before the very first ADC measurement. Leave
    // I2S, display memory, BLE and persistent storage untouched until cleared.
    epd_note_boot();
    epd_supply_init();
    state.battery = Battery::sample();
    if (Recovery::holdBoot(state.battery, bootStage || reset == ESP_RST_BROWNOUT,
                           reset == ESP_RST_POWERON, sampleAgain))
        shutdownDevice(true, true);
    lowStage = 0;
    bootMv = state.battery.mv;
    logRecovery();
    Energy::counts().sample(bootMv);
    lastBatterySample = millis();
}
#endif

void input(const InputEvent &event, uint32_t now) {
    Power::noteUserActivity(now);
    if (event.kind == InputKind::UserPressed) {
        gestures.cancel();
        navigation.advanceSection();
        state.record(Routes[int(navigation.page)].name);
        requestedSources |= uint16_t(RefreshSource::Button);
        return;
    }
    const auto &pt = event.points[0];
    Gesture gesture = event.kind == InputKind::CapturedGesture
                          ? event.completed : gestures.sample(event.count, pt.x, pt.y, now);
    if (navigation.page == Page::Focus && gesture.kind == GestureKind::Tap) {
        if (focusPresented && presentedFocus.sameControls(state.focus)) {
            const auto command = focusAction(gesture, presentedFocus);
            if (command != Focus::Command::None) {
                focus.command(command, now, focusWall(now));
                publishFocus(RefreshSource::FocusCommand);
            }
        }
        return;
    }
    const auto previousPage = navigation.page;
    if (interact(navigation, gesture, state)) {
        if (previousPage != navigation.page)
            state.record(Routes[int(navigation.page)].name);
        requestedSources |= uint16_t(previousPage != navigation.page
                                         ? RefreshSource::Navigation : RefreshSource::Touch);
    }
}
LocalRefresh::Plan candidatePlan;

void renderFrame() {
    display.clearFrame();
    auto canvas = display.canvas();
    drawPage(canvas, navigation, state);
}
bool needsFrame() {
    const auto index = int(navigation.page);
    return displayReady && (requestedSources || state.refreshSources[index] ||
                            visiblePage != navigation.page || visibleRevision != state.revision[index]);
}
uint32_t displayWait(uint32_t now) {
    const auto gate = Deadline::both(refresh.nextWaitMs(now), Deadline::after(now, displayFailedAt, displayRetryDelay));
    // Share an imminent visible batch only for a routine isolated ADC
    // update. No delay for alerts, interaction, RTC, retries or Focus.
    if (!displayRetryDelay && now - lastBatterySample < 250 && requestedSources == uint16_t(RefreshSource::Battery) &&
        visiblePage == navigation.page && visibleRevision == state.revision[int(visiblePage)] &&
        !state.refreshSources[int(visiblePage)] && state.battery.level() == shownBattery.level() &&
        BridgeClient::pendingPageChanges(visiblePage)) {
        const auto batch = BridgeClient::visibleBatchWaitMs(now, visiblePage);
        if (batch <= 250 - (now - lastBatterySample)) return Deadline::both(gate, batch);
    }
    return gate;
}
// Recompute after synchronous waveforms. An expired deadline gets a one-tick
// yield, and off-screen dirty bits never keep the owner task spinning.
uint32_t nextLoopWaitMs(uint32_t now) {
    const auto clock = Deadline::after(now, lastClockRead, 1000);
    const auto battery = Battery::nextWaitMs(now, lastBatterySample, lastPanelOff);
    uint32_t wait = Deadline::sooner(clock, Battery::alignWait(battery, clock));
    wait = Deadline::sooner(wait, focus.nextWaitMs(now));
    wait = Deadline::sooner(wait, Input::nextWaitMs(now));
    wait = Deadline::sooner(wait, Power::nextWaitMs(now));
    wait = Deadline::sooner(wait, BridgeClient::nextWaitMs(now, navigation.page));
    return needsFrame() ? Deadline::sooner(wait, displayWait(now)) : wait;
}
void present() {
    const auto pageId = navigation.page;
    const auto index = int(pageId);
    const uint32_t version = state.revision[index];
    const auto now = millis();
    if (!needsFrame() || displayWait(now))
        return;
    // On diagnostics pages a fresh heap sample or refresh counter would turn
    // an isolated battery change into a gray full-frame refresh. The application
    // owns the last successful framebuffer until the next render.
    const bool batteryOnly =
        requestedSources == uint16_t(RefreshSource::Battery) && !state.refreshSources[index] &&
        visiblePage == pageId && visibleRevision == version && !BridgeClient::pendingPageChanges(pageId);
    if (!batteryOnly && navigation.page == Page::Device) {
        // Sample before display work boosts the CPU. Do not request an extra
        // refresh merely because power mode changes: refreshing itself wakes it.
        state.powerMode = Power::modeLabel();
        state.cpuMHz = getCpuFrequencyMhz();
    }
    if (!batteryOnly && (navigation.page == Page::Device || navigation.page == Page::Maintenance)) {
        BridgeClient::sampleDiagnostics(state);
        state.memorySampled = true;
        state.internalMin = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        state.spiramMin = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        state.internalBlock = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        state.spiramBlock = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        state.internalFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        state.spiramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    const auto renderStart = millis();
    static RtcReading shownClock{};
    Box dirty{0, 0, Canvas::Width, Canvas::Height};
    bool drewBattery = false;
    const bool isolated = visiblePage == pageId && !requestedSources;
    if (isolated && pageId == Page::Overview && BridgeClient::resetOnlyPending() &&
        state.refreshSources[index] == uint16_t(RefreshSource::SyncBatch)) {
        auto canvas = display.canvas();
        dirty = ResetBox;
        drawResetUpdate(canvas, state);
    } else if (isolated && pageId == Page::Today && !BridgeClient::pendingPageChanges(pageId) &&
               state.refreshSources[index] == uint16_t(RefreshSource::Rtc) &&
               sameRtcDate(shownClock, state.rtc) && Services::localDate(state.rtc).year) {
        auto canvas = display.canvas();
        dirty = ClockBox;
        drawClockUpdate(canvas, state);
    } else if (batteryOnly) {
        if (pageId != Page::Hardware) dirty = BatteryHeaderBox;
        auto canvas = display.canvas();
        drawBatteryUpdate(canvas, navigation, state);
        drewBattery = true;
    } else {
        reconcileDetails(navigation, state);
        renderFrame();
        drewBattery = true;
    }
    const auto planStart = millis();
    display.plan(candidatePlan, visiblePage == pageId, dirty);
    const bool clockReady = candidatePlan.mode == LocalRefresh::Mode::Unchanged || Power::noteWork(millis());
    const auto background = BridgeClient::pendingPageChanges(pageId) ? uint16_t(RefreshSource::SyncBatch) : 0;
    const auto sources = unsigned(requestedSources | state.refreshSources[index] | background);
    const bool partial = candidatePlan.mode == LocalRefresh::Mode::Partial;
    const bool overviewUpdate = navigation.page == Page::Overview &&
                                (visiblePage != Page::Overview || visibleRevision != version);
    const auto overlayStart = millis();
    const auto previousPortrait = state.portraitIndex;
    // Compare with the currently displayed portrait first, so rotation never creates a refresh.
    if (candidatePlan.mode == LocalRefresh::Mode::Full && display.partialAvailable() &&
        state.refreshes && overviewUpdate &&
        state.art && state.art->alternates && state.art->alternateCount) {
        state.portraitIndex = state.portraitIndex < state.art->alternateCount ? state.portraitIndex + 1 : 0;
        auto canvas = display.canvas();
        drawOverviewPortrait(canvas, state);
    }
    const char *page = Routes[index].name;
#if defined(ARDUINO_ARCH_ESP32)
    const auto end = millis();
    Serial.printf("[PERF] page=%s battery=%u render_ms=%u plan_ms=%u portrait_ms=%u heap=%u psram=%u\n",
                  page, unsigned(batteryOnly), unsigned(planStart - renderStart), unsigned(overlayStart - planStart),
                  unsigned(end - overlayStart), unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                  unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
#endif
    if (candidatePlan.mode == LocalRefresh::Mode::Unchanged) {
        Serial.printf("[PAGE] %s / skip=unchanged sources=0x%x attempts=%u successes=%u skips=%u\n",
                      page, sources, refreshAttempts, state.refreshes, ++unchangedFrames);
    } else {
        Display::RefreshTiming timing{};
        const auto attempt = ++refreshAttempts;
        if (attempt == 1)
            logLoopStack("first_refresh_before_driver");
        Serial.printf("[PAGE] %s / begin attempt=%u sources=0x%x mode=%s regions=%u area=%d\n",
                      page, attempt, sources, partial ? "partial_mono" : "full",
                      partial ? candidatePlan.count : 0, partial ? candidatePlan.area : 0);
#if defined(ARDUINO_ARCH_ESP32)
        // Do not defer an already complete message behind the blocking waveform.
        BleServer::pollBeforeWave();
        const bool capturing = clockReady && state.refreshes && Input::beginCapture(gestures);
#endif
        const bool ok = clockReady && (partial ? display.refreshPartial(candidatePlan, timing)
                                               : display.refresh(&timing));
#if defined(ARDUINO_ARCH_ESP32)
        Energy::counts().panel(ok, partial, timing.totalMs);
        if (capturing) {
            const bool stable = visiblePage == pageId && (isolated || batteryOnly);
            // Controls must have the same meaning on the previous and new
            // frame. Changing feed/repository rows may take swipes, not taps.
            const auto &cal = navigation.calendar;
            const bool safeTap = batteryOnly ||
                (pageId == Page::Focus && focusPresented && presentedFocus.sameControls(state.focus)) ||
                (pageId == Page::Calendar && cal.presented.year == cal.month.year &&
                 cal.presented.month == cal.month.month) || pageId == Page::Maintenance;
            Input::endCapture(gestures, ok && stable, safeTap);
        }
#endif
        Power::update(millis()); // Release the temporary boost on success or failure.
        lastPanelOff = millis();
        if (!ok) {
            Serial.printf("[PAGE] %s / failed attempt=%u successes=%u started=%u clear_ms=%u gray_ms=%u total_ms=%u\n",
                          page, attempt, state.refreshes, unsigned(timing.started),
                          timing.clearMs, timing.grayMs, timing.totalMs);
            state.portraitIndex = previousPortrait;
            visiblePage = Page::Count; // The waveform may have changed some pixels.
            focusPresented = false;
            displayFailedAt = millis();
            if (displayRetryDelay == 0) {
                BridgeClient::recordDisplayFault(state);
                state.record("Display recovery pending");
                displayRetryDelay = DisplayRetryInitialMs;
            } else {
                displayRetryDelay = std::min(DisplayRetryMaxMs, displayRetryDelay * 2);
            }
            Serial.printf("[DISPLAY] full refresh retry in %u ms\n", unsigned(displayRetryDelay));
            return;
        }
        if (displayRetryDelay) {
            displayRetryDelay = 0;
            state.record("Display recovered");
            Serial.println("[DISPLAY] full refresh recovered panel");
        }
        refresh.presented(millis());
        ++state.refreshes;
        if (attempt == 1)
            logLoopStack("first_refresh_complete");
        static bool firstPartial = true;
        if (partial && firstPartial) {
            firstPartial = false;
            logLoopStack("first_partial_complete");
        }
        Serial.printf("[PAGE] %s / refresh %u attempt=%u clear_ms=%u gray_ms=%u total_ms=%u erase=%u ink=%u\n",
                      page, state.refreshes, attempt, timing.clearMs, timing.grayMs, timing.totalMs,
                      timing.erased, timing.drawn);
    }
    // The presenter and projection have one owner. BLE callbacks queue later
    // data, so this acknowledges only the model actually rendered above.
    // A minute tick must not acknowledge an unpainted one-point ADC change.
    if (drewBattery)
        shownBattery = state.battery;
    if (pageId == Page::Today) shownClock = state.rtc;
    visiblePage = pageId;
    visibleRevision = version;
    requestedSources = 0;
    state.refreshSources[index] = 0;
    BridgeClient::pagePresented(pageId);
    rememberPresentedRows(navigation, state);
    focusPresented = pageId == Page::Focus;
    if (focusPresented)
        presentedFocus = state.focus;
}
} // namespace
ProductData &Application::data() { return state; }
void setup() {
    const auto bootStart = millis();
#if defined(ARDUINO_ARCH_ESP32)
    LoopWake::begin();
    // Allow a complete provisioning line to queue across a blocked display or idle wait.
    const bool rxReady = Serial.setRxBufferSize(2112) >= 2112;
#endif
    Serial.begin(115200);
#if defined(ARDUINO_ARCH_ESP32)
    if (!rxReady) Serial.println("[INPUT] Limited serial RX capacity");
    checkBootPower();
#endif
    logLoopStack("setup_enter");
    BridgeClient::loadDisplayFaults(state);
    displayReady = display.begin();
    const auto displayEnd = millis();
    state.localRefresh = display.partialAvailable();
    if (!displayReady) BridgeClient::recordDisplayFault(state);
    state.busReady = Services::begin();
    state.touchReady =
        Input::begin(Services::bus(), state.busReady, Display::Width, Display::Height);
    Power::begin(millis());
    state.art = &localArt();
    state.buildStamp = __DATE__ " " __TIME__;
    state.flashBytes = ESP.getFlashChipSize();
    state.psramBytes = ESP.getPsramSize();
    state.record(Firmware::BootEvent);
    state.record(displayReady ? "Display initialized" : "Display allocation failed");
    state.record(state.touchReady ? "GT911 initialized" : "Touch unavailable");
    const auto now = millis();
    readClock(now);
    syncFocusClock(now);
    Focus::Record record;
    const auto stored = Focus::load(record);
    focus.restore(stored, record, now, focusWall(now));
    publishFocus();
    state.record(state.rtc.valid ? "RTC time valid" : "RTC time unavailable");
    logLoopStack("before_ble_init");
    const auto bridgeStart = millis();
    BridgeClient::begin(state);
    const auto bridgeEnd = millis();
    Power::update(millis());
    logLoopStack("after_ble_init");
    present();
    Serial.printf("[PERF] boot display_ms=%u services_ms=%u bridge_ms=%u first_present_ms=%u setup_ms=%u\n",
                  unsigned(displayEnd - bootStart), unsigned(bridgeStart - displayEnd),
                  unsigned(bridgeEnd - bridgeStart), unsigned(millis() - bridgeEnd), unsigned(millis() - bootStart));
    logLoopStack("setup_complete");
}
void loop() {
    static bool firstLoop = true;
    if (firstLoop)
        logLoopStack("first_loop_enter");
    const auto now = millis();
    focus.tick(now, focusWall(now));
    if (now - lastClockRead >= 1000) {
        readClock(now);
        syncFocusClock(now);
        focus.tick(now, focusWall(now));
    }
    publishFocus();
    InputEvent event;
    if (Input::poll(event)) {
#if defined(ARDUINO_ARCH_ESP32)
        if (event.kind == InputKind::Shutdown) {
            shutdownDevice();
            return;
        }
#endif
        input(event, now);
    }
    if (Battery::due(now, lastBatterySample, lastPanelOff)) {
        lastBatterySample = now;
        state.battery = Battery::sample();
#if defined(ARDUINO_ARCH_ESP32)
        Energy::counts().sample(state.battery.mv);
        if (Recovery::confirmLow(state.battery, sampleAgain)) {
            shutdownDevice(true);
            return;
        }
#endif
        if (state.battery.needsRefresh(shownBattery))
            requestedSources |= uint16_t(RefreshSource::Battery);
    }
    Power::update(millis()); // Service new BLE traffic at burst speed before ACK and JSON delivery.
    BridgeClient::poll(state, now);
    BridgeClient::pollCalendar(state, navigation, now);
    BridgeClient::flushPageChanges(state, now);
    if (firstLoop)
        logLoopStack("first_loop_before_present");
    present();
    if (firstLoop) {
        firstLoop = false;
        logLoopStack("first_loop_complete");
    }
#if defined(ARDUINO_ARCH_ESP32)
    ++Energy::counts().loops;
    reportEnergy();
#endif
#if defined(NIVEA_AUTO_PM)
    AutoSleep::waitForWork(nextLoopWaitMs(millis()));
#else
    LoopWake::wait(nextLoopWaitMs(millis()));
#endif
}
