#include <Arduino.h>
#include <algorithm>
#include <esp_heap_caps.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif
#include "application.h"
#include "display.h"
#include "input.h"
#include "bridge_client.h"
#include "clock_format.h"
#include "power_manager.h"
#include "firmware_version.h"
#include <esp32-hal-cpu.h>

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
    Gesture gesture = gestures.sample(event.count, pt.x, pt.y, now);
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
void present() {
    const auto pageId = navigation.page;
    const auto index = int(pageId);
    const uint32_t version = state.revision[index];
    const auto now = millis();
    if (!displayReady || now - displayFailedAt < displayRetryDelay || !refresh.allows(now) ||
        (!requestedSources && !state.refreshSources[index] &&
         visiblePage == pageId && visibleRevision == version))
        return;
    if (navigation.page == Page::Device) {
        // Sample before display work boosts the CPU. Do not request an extra
        // refresh merely because power mode changes: refreshing itself wakes it.
        state.powerMode = Power::modeLabel();
        state.cpuMHz = getCpuFrequencyMhz();
    }
    if (navigation.page == Page::Device || navigation.page == Page::Maintenance) {
        BridgeClient::sampleDiagnostics(state);
        state.memorySampled = true;
        state.internalMin = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        state.spiramMin = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        state.internalBlock = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        state.spiramBlock = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        state.internalFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        state.spiramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    reconcileDetails(navigation, state);
    renderFrame();
    display.plan(candidatePlan, visiblePage == pageId);
    if (candidatePlan.mode != LocalRefresh::Mode::Unchanged)
        Power::noteWork(millis());
    const auto background = BridgeClient::pendingPageChanges(pageId) ? uint16_t(RefreshSource::SyncBatch) : 0;
    const auto sources = unsigned(requestedSources | state.refreshSources[index] | background);
    const bool partial = candidatePlan.mode == LocalRefresh::Mode::Partial;
    const bool overviewUpdate = navigation.page == Page::Overview &&
                                (visiblePage != Page::Overview || visibleRevision != version);
    const auto previousPortrait = state.portraitIndex;
    // Compare with the currently displayed portrait first, so rotation never creates a refresh.
    if (candidatePlan.mode == LocalRefresh::Mode::Full && display.partialAvailable() &&
        state.refreshes && overviewUpdate &&
        state.art && state.art->alternates && state.art->alternateCount) {
        state.portraitIndex = state.portraitIndex < state.art->alternateCount ? state.portraitIndex + 1 : 0;
        renderFrame();
    }
    const char *page = Routes[index].name;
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
        const bool ok = partial ? display.refreshPartial(candidatePlan, timing) : display.refresh(&timing);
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
    Serial.begin(115200);
    logLoopStack("setup_enter");
    BridgeClient::loadDisplayFaults(state);
    displayReady = display.begin();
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
    BridgeClient::begin(state);
    Power::update(millis());
    logLoopStack("after_ble_init");
    present();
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
    if (Input::poll(event))
        input(event, now);
    BridgeClient::poll(state, now);
    BridgeClient::pollCalendar(state, navigation, now);
    BridgeClient::flushPageChanges(state, now);
    Power::update(millis());
    if (firstLoop)
        logLoopStack("first_loop_before_present");
    present();
    if (firstLoop) {
        firstLoop = false;
        logLoopStack("first_loop_complete");
    }
    delay(Power::loopDelayMs());
}
