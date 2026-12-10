#include <Arduino.h>
#include <esp_heap_caps.h>
#include "application.h"
#include "display.h"
#include "input.h"
#include "bridge_client.h"
#include "clock_format.h"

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
uint32_t lastClockRead = 0, visibleRevision = 0;
Page visiblePage = Page::Count;
uint16_t requestedSources = uint16_t(RefreshSource::Boot);
uint32_t refreshAttempts = 0;
uint32_t unchangedFrames = 0;
QuotaMono::Mask visibleQuota{};
QuotaMono::Mask visibleQuotaStamp{};
uint64_t visibleOutsideQuota = 0;
unsigned quotaPartials = 0;
constexpr unsigned MaxQuotaPartials = 8;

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
    if (event.kind == InputKind::UserPressed) {
        gestures.cancel();
        navigation.advanceSection();
        state.record(Routes[int(navigation.page)].name);
        requestedSources |= uint16_t(RefreshSource::Button);
        refresh.request();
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
        refresh.request();
    }
}
struct RenderedFrame {
    uint64_t fingerprint = 14695981039346656037ULL;
    uint64_t outsideQuota = fingerprint;
    QuotaMono::Mask quota{};
    QuotaMono::Mask quotaStamp{};
};

RenderedFrame renderFrame() {
    display.clearFrame();
    auto canvas = display.canvas();
    drawPage(canvas, navigation, state);
    RenderedFrame frame;
    const bool overview = navigation.page == Page::Overview;
    if (overview) {
        frame.quota = QuotaMono::rasterize(canvas);
        frame.quotaStamp = QuotaMono::rasterize(canvas, QuotaMono::StampWindow);
    }
    for (int y = 0; y < Display::Height; ++y) {
        for (int x = 0; x < Display::Width; x += 2) {
            const auto byte = display.pixels()[(y * Display::Width + x) / 2];
            frame.fingerprint = (frame.fingerprint ^ byte) * 1099511628211ULL;
            if (overview && !QuotaMono::Window.contains(x, y) &&
                !QuotaMono::StampWindow.contains(x, y))
                frame.outsideQuota = (frame.outsideQuota ^ byte) * 1099511628211ULL;
        }
    }
    return frame;
}
void present(uint32_t now) {
    const uint32_t version = state.revision[int(navigation.page)];
    if (visibleRevision != version)
        refresh.request();
    if (!displayReady || !refresh.due(now))
        return;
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
    static uint64_t lastFrame = 0;
    auto frame = renderFrame();
    const auto sources = unsigned(requestedSources | state.refreshSources[int(navigation.page)]);
    const bool partial = state.refreshes && navigation.page == Page::Overview &&
                         visiblePage == Page::Overview &&
                         quotaPartials < MaxQuotaPartials && frame.outsideQuota == visibleOutsideQuota &&
                         (frame.quota != visibleQuota || frame.quotaStamp != visibleQuotaStamp);
    const bool overviewUpdate = navigation.page == Page::Overview &&
                                (visiblePage != Page::Overview || visibleRevision != version);
    // Compare with the currently displayed portrait first, so rotation never creates a refresh.
    if (!partial && state.refreshes && lastFrame != frame.fingerprint && overviewUpdate &&
        state.art && state.art->alternates && state.art->alternateCount) {
        state.portraitIndex = state.portraitIndex < state.art->alternateCount ? state.portraitIndex + 1 : 0;
        frame = renderFrame();
    }
    const bool different = !state.refreshes || lastFrame != frame.fingerprint;
    requestedSources = 0;
    state.refreshSources[int(navigation.page)] = 0;
    const char *page = Routes[int(navigation.page)].name;
    lastFrame = frame.fingerprint;
    visiblePage = navigation.page;
    visibleRevision = version;
    refresh.finished(millis());
    if (!different) {
        Serial.printf("[PAGE] %s / skip=unchanged sources=0x%x attempts=%u successes=%u skips=%u\n",
                      page, sources, refreshAttempts, state.refreshes, ++unchangedFrames);
        rememberPresentedRows(navigation, state);
        focusPresented = navigation.page == Page::Focus;
        if (focusPresented)
            presentedFocus = state.focus;
        return;
    }
    Display::RefreshTiming timing{};
    const auto attempt = ++refreshAttempts;
    Serial.printf("[PAGE] %s / begin attempt=%u sources=0x%x mode=%s\n",
                  page, attempt, sources, partial ? "quota_sparse" : "full");
    unsigned erased = 0, drawn = 0;
    bool ok;
    if (partial) {
        auto delta = QuotaMono::difference(visibleQuota, frame.quota);
        auto stamp = QuotaMono::difference(visibleQuotaStamp, frame.quotaStamp);
        erased = delta.removed + stamp.removed;
        drawn = delta.added + stamp.added;
        ok = display.refreshQuota(delta, timing.totalMs, &stamp);
        timing.started = timing.totalMs != 0 || ok;
    } else {
        ok = display.refresh(&timing);
    }
    if (!ok) {
        Serial.printf("[PAGE] %s / failed attempt=%u successes=%u started=%u clear_ms=%u gray_ms=%u total_ms=%u\n",
                      page, attempt, state.refreshes, unsigned(timing.started),
                      timing.clearMs, timing.grayMs, timing.totalMs);
        BridgeClient::recordDisplayFault(state);
        displayReady = false;
        state.record("Display pipeline stopped");
        Serial.println("[DISPLAY] refresh failed; display disabled");
        return;
    }
    refresh.finished(millis());
    ++state.refreshes;
    quotaPartials = partial ? quotaPartials + 1 : 0;
    if (navigation.page == Page::Overview) {
        visibleQuota = frame.quota;
        visibleQuotaStamp = frame.quotaStamp;
        visibleOutsideQuota = frame.outsideQuota;
    }
    rememberPresentedRows(navigation, state);
    focusPresented = navigation.page == Page::Focus;
    if (focusPresented)
        presentedFocus = state.focus;
    Serial.printf("[PAGE] %s / refresh %u attempt=%u clear_ms=%u gray_ms=%u total_ms=%u erase=%u ink=%u\n",
                  page, state.refreshes, attempt, timing.clearMs, timing.grayMs, timing.totalMs,
                  erased, drawn);
}
} // namespace
ProductData &Application::data() { return state; }
void setup() {
    Serial.begin(115200);
    BridgeClient::loadDisplayFaults(state);
    displayReady = display.begin();
    if (!displayReady) BridgeClient::recordDisplayFault(state);
    state.busReady = Services::begin();
    state.touchReady =
        Input::begin(Services::bus(), state.busReady, Display::Width, Display::Height);
    state.art = &localArt();
    state.record("Firmware V0.1 started");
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
    BridgeClient::begin(state);
    present(millis());
}
void loop() {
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
    present(now);
    delay(1);
}
