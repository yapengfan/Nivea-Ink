#include "sync_view.h"
#include "sync_refresh.h"
#include <sstream>
// Compile with the mock headers and the real product UI, display and application.
#include <Arduino.h>
#include <epd_driver.h>
#include <esp_heap_caps.h>
#include "application.h"
#include "bridge_client.h"
#include "input.h"
#include "loop_wake.h"
#include "power_button.h"
#include "power_manager.h"
#include "display.h"
#include "layout.h"
#include "typography_samples.h"
#include <cassert>
#include <vector>
#include <string>
#include <fstream>
#include <algorithm>

namespace {
uint8_t *frame = nullptr;
uint32_t ticks = 0;
unsigned draws = 0, samples = 0, allocations = 0;
unsigned partialDraws = 0, erasePasses = 0, inkPasses = 0;
uint8_t paper[Canvas::FrameBytes]{};
unsigned focusWrites = 0;
bool hasPsram = true, failAlloc = false, failShadow = false;
std::string panel;
bool pending = false;
InputEvent queued;
RtcReading rtc;
} // namespace
size_t heap_caps_get_minimum_free_size(unsigned) { return 40960; }
size_t heap_caps_get_largest_free_block(unsigned) { return 32768; }
namespace BridgeClient {
Sync::PageChanges background;
void loadDisplayFaults(ProductData &) {}
void recordDisplayFault(ProductData &ui) { ++ui.displayFaults; }
void sampleDiagnostics(ProductData &) {}
void begin(ProductData &) {}
void poll(ProductData &, uint32_t) {}
void pollCalendar(ProductData &, const Navigation &, uint32_t) {}
void flushPageChanges(ProductData &ui, uint32_t now) {
    const auto dirty = background.release(now);
    for (int i = 0; i < int(Page::Count); ++i)
        if (dirty & (1u << i))
            ui.changed(Page(i), RefreshSource::SyncBatch);
}
bool resetOnlyPending() { return background.resetOnly(); }
uint32_t visibleBatchWaitMs(uint32_t now, Page page) { return background.visibleWaitMs(now, page); }
bool pendingPageChanges(Page page) { return background.pending(page); }
void pagePresented(Page page) { background.presented(page); }
}
namespace Focus {
Read load(Record &) { return Read::Missing; }
bool save(const Record &) { ++focusWrites; return true; }
}
static Battery::Reading adcFixture;
Battery::Reading Battery::sample() { return adcFixture; }
TestSerial Serial;
TestEsp ESP;
uint32_t millis() { return ticks; }
void delay(unsigned n) { ticks += n; }
static uint32_t nextSleep = 0;
void LoopWake::wait(uint32_t ms) {
    assert(ms <= 1000);
    nextSleep = ms;
    ++ticks; // Test fixtures advance the fake clock and inject events explicitly.
}
uint32_t Input::nextWaitMs(uint32_t) { return pending ? 0u : UINT32_MAX; }
uint32_t BridgeClient::nextWaitMs(uint32_t now, Page visible) { return background.visibleWaitMs(now, visible); }
bool psramFound() { return hasPsram; }
void *ps_malloc(size_t n) {
    assert(n == Canvas::FrameBytes || n == Canvas::FrameBytes + LocalRefresh::ScratchBytes);
    ++allocations;
    auto *buffer = failAlloc || (failShadow && n != Canvas::FrameBytes)
        ? nullptr : static_cast<uint8_t *>(std::malloc(n));
    if (n == Canvas::FrameBytes)
        frame = buffer;
    return buffer;
}
size_t heap_caps_get_free_size(unsigned flags) {
    assert(flags == (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) ||
           flags == (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    ++samples;
    return 65432;
}
bool pipelineReady = true, failDraw = false;
bool simulatePhaseTime = false;
bool epd_pipeline_ready() { return pipelineReady; }
bool epd_recover_pipeline() {
    assert(panel.empty());
    pipelineReady = true;
    return true;
}
void epd_init() {}
void epd_poweron() {
    assert(panel.empty());
    panel = "on";
    if (simulatePhaseTime) ticks += 2;
}
void epd_clear() {
    assert(panel == "on");
    panel += " clear";
    if (simulatePhaseTime) ticks += 7;
}
Rect epd_full_screen() { return {960, 540}; }
void epd_draw_grayscale_image(Rect r, uint8_t *p) {
    assert(panel == "on clear" && r.w == 960 && r.h == 540 && p == frame);
    panel += " draw";
    ++draws;
    std::memcpy(paper, p, sizeof paper);
    if (simulatePhaseTime) ticks += 11;
    if (failDraw) pipelineReady = false;
}
void epd_poweroff() {
    assert(panel == "on clear draw" || panel == "on mono");
    if (panel == "on mono" && pipelineReady)
        assert(std::memcmp(paper, frame, sizeof paper) == 0);
    panel.clear();
    if (simulatePhaseTime) ticks += 3;
}
void epd_draw_image(Rect_t area, uint8_t *pixels, DrawMode_t mode) {
    assert(area.x >= 0 && area.y >= 0 && area.w > 0 && area.h > 0 &&
           area.x % 16 == 0 && area.w % 16 == 0 &&
           area.x + area.w <= Canvas::Width && area.y + area.h <= Canvas::Height);
    assert(panel == "on" || panel == "on mono");
    if (panel == "on")
        ++partialDraws;
    if (mode == WHITE_ON_WHITE) {
        ++erasePasses;
    } else {
        assert(mode == BLACK_ON_WHITE);
        ++inkPasses;
    }
    Canvas visible(paper);
    unsigned driven = 0;
    for (int y = 0; y < area.h; ++y) {
        for (int x = 0; x < area.w; ++x) {
            const auto nibble = (pixels[y * (area.w / 2) + x / 2] >> (4 * (x % 2))) & 15;
            if (nibble == 15)
                continue;
            assert(nibble == 0);
            ++driven;
            const bool erase = mode == WHITE_ON_WHITE;
            assert(visible.sample(area.x + x, area.y + y) == (erase ? 0 : 15));
            visible.pixel(area.x + x, area.y + y, erase ? 15 : 0);
        }
    }
    assert(driven > 0);
    panel = "on mono";
    if (failDraw)
        pipelineReady = false;
}
class TwoWire {};
bool Services::begin() { return true; }
TwoWire &Services::bus() {
    static TwoWire bus;
    return bus;
}
RtcReading Services::readRtc() { return rtc; }
bool Input::begin(TwoWire &, bool, int w, int h) { return w == 960 && h == 540; }
bool Input::poll(InputEvent &e) {
    if (!pending)
        return false;
    pending = false;
    e = queued;
    return true;
}
void setup();
void loop();
void Power::begin(uint32_t) {}
void Power::noteUserActivity(uint32_t) {}
static bool clockAvailable = true;
bool Power::noteWork(uint32_t) { return clockAvailable; }
void Power::update(uint32_t) {}
uint32_t Power::nextWaitMs(uint32_t) { return UINT32_MAX; }
const char *Power::modeLabel() { return "ACTIVE"; }

namespace {
void send(InputKind kind, int count, int x = 0, int y = 0) {
    queued = {};
    queued.kind = kind;
    queued.count = count;
    queued.points[0] = {int16_t(x), int16_t(y)};
    pending = true;
    ticks += 60;
    loop();
}
void mixedText() {
    using namespace TypographySamples;
    for (uint32_t codepoint : {uint32_t(U'中'), uint32_t(U'文'), uint32_t(U'都'),
                               uint32_t(U'東'), uint32_t(U'カ'), uint32_t(U'。'),
                               uint32_t(U'％'), uint32_t(U'℃'), uint32_t(U'…')}) {
        Glyph glyph;
        assert(ProductFont.lookup(codepoint, glyph) && glyph.width > 0 && glyph.advance > 0);
    }
    Glyph glyph;
    assert(!ProductFont.lookup(U'𠮷', glyph) && !ProductFont.lookup(U'😀', glyph));
    std::vector<uint8_t> actual(Canvas::FrameBytes, 255), expected(actual);
    Canvas a(actual.data()), b(expected.data());
    TextStyle style;
    style.size = 24;
    style.lineHeight = 30;
    style.wrap = true;
    auto compare = [&](Text unicode, Text equivalent, Box box) {
        std::fill(actual.begin(), actual.end(), 255);
        std::fill(expected.begin(), expected.end(), 255);
        a.text(box, unicode, style);
        b.text(box, equivalent, style);
        assert(actual == expected);
        assert(std::any_of(actual.begin(), actual.end(), [](uint8_t v) { return v != 255; }));
    };
    const char nul[] = "A\0B";
    compare({nul, sizeof(nul) - 1}, "A?B", {0, 0, 110, 60});
    compare(u8"A😀B", "A?B", {0, 0, 110, 60});
    compare(u8"A👩‍💻B", "A?B", {0, 0, 110, 60});
    compare(u8"A𠮷B", "A?B", {0, 0, 110, 60});
    compare(u8"Cafe\u0301", u8"Café", {0, 0, 110, 60});
    compare("A\xe4\xb8", "A?", {0, 0, 110, 60});
    compare("A\xed\xa0\x80" "B", "A?B", {0, 0, 110, 60});
    compare("A\r\nB\tC", "A\nB C", {0, 0, 110, 60});
    compare(u8"甲乙，丙", u8"甲\n乙，\n丙", {0, 0, 48, 90});
    compare(u8"甲（乙）", u8"甲\n（乙）", {0, 0, 72, 60});
    assert(a.measure(u8"中文", style) == 48);
    style.tabular = true;
    assert(a.measure("09:08", style) == a.measure("19:18", style));
    assert(a.measure("11.1%", style) == a.measure("88.8%", style));
    compare(u8"Noe\u0308l, franc\u0327ais, me\u0302me", u8"Noël, français, même", {0,0,480,60});
    compare(u8"カ\u3099ハ\u309A", u8"ガパ", {0,0,200,60});
    Glyph regional, defaultGlyph;
    assert(JapaneseProductFont.lookup(U'骨', regional) && ProductFont.lookup(U'骨', defaultGlyph));
    assert(regional.alpha != defaultGlyph.alpha);
    Text ja = u8"骨"; ja.language = TextLanguage::Japanese;
    std::fill(actual.begin(), actual.end(), 255);
    std::fill(expected.begin(), expected.end(), 255);
    a.text({0,0,48,48}, ja, style); b.text({0,0,48,48}, u8"骨", style);
    assert(actual != expected);
    for (char32_t cp : std::u32string(U"晴天 — 周杰伦正在执行任务，预计稍后完成。甘肃省兰州市榆中县Kingdom Fall — Claire WyndhamCodex task completed successfully.幾億光年 — Omoinotakeまつり — 藤井風晩餐歌 — tuki.こんにちは、今日もよろしくお願いします。La Bohème — Charles AznavourHier encoreJe t’aime, même après toutes ces années.Cœur, Noël, français, œuvre, déjà vu."))
        assert(ProductFont.lookup(cp, defaultGlyph) && JapaneseProductFont.lookup(cp, regional));
    const char *samples[] = {u8"晴天 — 周杰伦", u8"正在执行任务，预计稍后完成。", u8"甘肃省兰州市榆中县", u8"Kingdom Fall — Claire Wyndham", u8"Codex task completed successfully.", u8"幾億光年 — Omoinotake", u8"まつり — 藤井風", u8"晩餐歌 — tuki.", u8"こんにちは、今日もよろしくお願いします。", u8"La Bohème — Charles Aznavour", u8"Hier encore", u8"Je t’aime, même après toutes ces années.", u8"Cœur, Noël, français, œuvre, déjà vu.", u8"北京 祭り Noël 50% LIVE", "Plain English", Chinese, Mixed, City, Japanese, Symbols, Narrow,
        Title, Artist, Summary, Event, u8"零 0.0% / 100.0%"};
    for (auto sample : samples) {
        for (int width : {98, 212, 326}) {
            std::fill(actual.begin(), actual.end(), 255);
            style.ellipsize = true;
            a.text({12, 12, width, 60}, sample, style);
            int ink = 0;
            for (int y = 0; y < 540; ++y)
                for (int x = 0; x < 960; ++x)
                    if (a.sample(x, y) != 15) {
                        assert(x >= 12 && x < 12 + width && y >= 12 && y < 72);
                        ++ink;
                    }
            assert(ink > 0 && Canvas::lineCount(sample, width, style) > 0);
        }
    }
    style.wrap = false;
    style.ellipsize = true;
    compare(u8"客户端状态记录", u8"客户…", {0, 0, 72, 30});
    std::puts("PASS CJK, Latin, mixed glyphs, fullwidth punctuation, numerals, Kana, long and narrow text, ellipsis, NUL and fallback");
}
void geometry() {
    static_assert(Canvas::FrameBytes == 259200, "frame size");
    std::vector<uint8_t> guard(Canvas::FrameBytes + 2, 0xff);
    Canvas c(guard.data() + 1);
    c.pixel(0, 0, 3);
    c.pixel(1, 0, 10);
    assert(guard[1] == 0xa3);
    c.clip = {2, 2, 4, 4};
    c.fill({-5, -5, 100, 100}, 5);
    c.line(-10, -10, 20, 20, 0);
    assert(c.sample(2, 2) == 0 && c.sample(2, 3) == 5 && c.sample(6, 6) == 15);
    c.clip = {0, 0, 960, 540};
    c.border({958, 538, 10, 10}, 2);
    c.line(-1000000000, 20, 1000000000, 20, 3);
    assert(c.sample(959, 20) == 3);
    assert(guard.front() == 255 && guard.back() == 255 && c.sample(958, 539) == 2);
    uint8_t bytes[] = {0x1f, 0xa0};
    ImageView image{bytes, 2, 3, 1, 2, Format::Gray4};
    assert(c.image({-1, 10, 4, 2}, image, {1, 0, 2, 1}));
    assert(c.sample(0, 10) == 15 && c.sample(1, 10) == 10 && c.sample(2, 11) == 10);
    image.length = 1;
    assert(!c.image({0, 0, 2, 1}, image, {0, 0, 2, 1}));
    uint8_t mono = 0x80;
    image = {&mono, 1, 2, 1, 1, Format::Mono1};
    c.image({0, 10, 2, 1}, image, {0, 0, 2, 1});
    assert(c.sample(0, 10) == 15 && c.sample(1, 10) == 0);
    uint8_t rgb[] = {255, 0, 0, 0, 255, 0};
    image = {rgb, 6, 2, 1, 6, Format::RGB888};
    c.image({0, 10, 2, 1}, image, {0, 0, 2, 1});
    assert(c.sample(0, 10) == 5 && c.sample(1, 10) == 9);
    uint8_t mid = 127;
    image = {&mid, 1, 1, 1, 1, Format::Gray8};
    c.image({0, 10, 10, 8}, image, {0, 0, 1, 1}, Tone::Threshold);
    assert(c.sample(0, 10) == 0);
    c.image({0, 10, 10, 8}, image, {0, 0, 1, 1}, Tone::Diffuse);
    int white = 0;
    for (int y = 10; y < 18; ++y)
        for (int x = 0; x < 10; ++x)
            white += c.sample(x, y) == 15;
    assert(white >= 32 && white <= 48);
    TextStyle t;
    t.tabular = true;
    t.wrap = true;
    assert(c.measure("111", t) == c.measure("888", t));
    assert(Canvas::lineCount("one two three", 45, t) > 1);
    std::fill(guard.begin(), guard.end(), 255);
    t.align = Align::Right;
    t.bold = true;
    t.spacing = 2;
    c.text({8, 8, 50, 45}, "Long clipped paragraph", t);
    int ink = 0;
    for (int y = 0; y < 60; ++y)
        for (int x = 0; x < 100; ++x)
            if (c.sample(x, y) != 15) {
                assert(x >= 8 && x < 58 && y >= 8 && y < 53);
                ++ink;
            }
    assert(ink && guard.front() == 255 && guard.back() == 255);
}
void navigation() {
    Navigation n;
    ProductData d;
    GestureReader g;
    int seen = 0;
    for (int size : {4, 4, 5}) {
        const auto group = n.section();
        assert(int(n.page) == seen);
        for (int step : {1, -1}) {
            for (int i = 1; i <= size; ++i) {
                // Finger left advances, finger right goes back, including at either edge.
                assert(g.sample(1, 480, 270, 0).kind == GestureKind::None);
                assert(g.sample(1, 480 - 150 * step, 275, 80).kind == GestureKind::None);
                assert(interact(n, g.sample(0, 0, 0, 150), d));
                assert(n.section() == group && int(n.page) == seen + (size + i * step) % size);
                assert(!interact(n, g.sample(0, 0, 0, 160), d));
            }
        }
        assert(n.adjacent(-1) && int(n.page) == seen + size - 1);
        seen += size;
        n.advanceSection();
    }
    assert(seen == 13 && n.page == Page::Overview);
    std::puts("PASS 26 horizontal swipes, six wrap directions, single release and section button");
    n.open(Page::Calendar);
    assert(n.adjacent(1) && n.page == Page::Focus);
    assert(n.adjacent(-1) && n.page == Page::Calendar);
    assert(Routes[int(Page::GitHub)].section == Section::Work && Routes[int(Page::News)].section == Section::Life);
    n.open(Page::GitHub);
    n.detail = 1;
    n.detailIdSize = 3;
    n.presentedList = true;
    assert(interact(n, {GestureKind::Left, 300, 200}, d) && n.page == Page::Overview);
    assert(n.detail == -1 && !n.detailIdSize && !n.presentedList);
    auto contact = [&](int a, int b, unsigned endTime, unsigned count = 1) {
        g.sample(1, 100, 100, 0);
        g.sample(count, a, b, 50);
        return g.sample(0, 0, 0, endTime).kind;
    };
    assert(contact(190, 107, 150) == GestureKind::Right &&
           contact(30, 102, 150) == GestureKind::Left);
    assert(contact(102, 30, 150) == GestureKind::Up && contact(101, 160, 150) == GestureKind::Down);
    assert(contact(103, 102, 200) == GestureKind::Tap &&
           contact(103, 102, 1000) == GestureKind::None);
    assert(contact(190, 190, 150) == GestureKind::None &&
           contact(201, 100, 150, 2) == GestureKind::None);
    n.open(Page::Hardware);
    assert(interact(n, {GestureKind::Up, 0, 0}, d) && n.scroll == 1);
    n.open(Page::Feed);
    assert(!interact(n, {GestureKind::Tap, 100, 220}, d));
    static Message messages[5];
    for (auto &m : messages)
        m = {"Sample", "ERROR", "Summary", "Details"};
    d.messages = messages;
    d.messageCount = 5;
    assert(interact(n, {GestureKind::Up, 0, 0}, d) && n.scroll == 1);
    assert(interact(n, {GestureKind::Tap, 100, 220}, d) && n.detail == 1);
    assert(!interact(n, {GestureKind::Tap, 100, 400}, d));
    assert(interact(n, {GestureKind::Tap, 820, 145}, d) && n.detail == -1);
    n.open(Page::Maintenance);
    assert(!interact(n, {GestureKind::Tap, 100, 370}, d));
    d.record("Test event");
    assert(interact(n, {GestureKind::Tap, 100, 370}, d) && n.detail == 0);
    assert(interact(n, {GestureKind::Tap, 820, 145}, d) && n.detail == -1);
    assert(interact(n, {GestureKind::Tap, 100, 370}, d) && n.detail == 0);
    assert(interact(n, {GestureKind::Left, 300, 200}, d) && n.page == Page::Device && n.detail == -1);
    assert(interact(n, {GestureKind::Right, 500, 200}, d) && n.page == Page::Maintenance && n.detail == -1);
}
void saveFrame(const std::string &path, const uint8_t *pixels) {
    std::ofstream pgm(path, std::ios::binary);
    pgm << "P5\n960 540\n255\n";
    for (size_t i = 0; i < Canvas::FrameBytes; ++i) {
        pgm.put(char((pixels[i] & 15) * 17));
        pgm.put(char((pixels[i] >> 4) * 17));
    }
    assert(pgm.good());
}
void batteryAndButton() {
    using namespace Battery;
    assert(estimate(2499).percent == -1 && estimate(4351).percent == -1);
    assert(estimate(3100).percent == 0 && estimate(4300).percent == 100);
    for (int mv = 2501; mv <= 4350; ++mv)
        assert(estimate(mv).percent >= estimate(mv - 1).percent && estimate(mv).percent <= 100);
    assert(estimate(3450).level() == Level::Critical && estimate(3700).level() == Level::Low);
    assert(Reading(3700,20).needsRefresh({3710,21}) && Reading(3450,5).needsRefresh({3470,6}));
    assert(!Reading(3900,67).needsRefresh({3910,68}) && Reading(3890,66).needsRefresh({3910,68}));
    assert(Reading().needsRefresh({3800,45}) && !Reading().needsRefresh({}));
    int mv[11] = {1500,1900,1900,1901,1899,1900,1900,1900,1900,1900,2200};
    assert(filter(mv).mv == 3800);
    for (int i = 0; i < 4; ++i) mv[i] = 1700;
    assert(filter(mv).percent == -1);
    assert(!due(59999,0,0) && !due(60000,0,59900) && due(61400,0,59900));
    assert(due(59999, UINT32_MAX, UINT32_MAX));
    ReleaseGuard release(0);
    assert(!release.ready(true, 1000) && !release.ready(false, 1079));
    assert(!release.ready(true, 1080) && !release.ready(false, 1100) && release.ready(false, 1160));
    PowerButton key;
    key.reset(true,0);
    assert(key.update(true,4000) == PowerButton::None);
    key.update(false,4010);
    key.update(false,4050);
    key.update(true,4100);
    key.update(false,4110);
    assert(key.update(false,4180) == PowerButton::None);
    key.update(true,4200);
    key.update(true,4240);
    key.update(false,4300);
    assert(key.update(false,4340) == PowerButton::Section);
    key.update(true,4500);
    key.update(true,4540);
    assert(key.update(true,6499) == PowerButton::None);
    assert(key.update(true,6500) == PowerButton::Shutdown);
    assert(key.update(true,9000) == PowerButton::None);
    key.update(false,9100);
    assert(key.update(false,9150) == PowerButton::None);
    key.update(true,UINT32_MAX - 999);
    key.update(true,UINT32_MAX - 900);
    assert(key.update(true,1000) == PowerButton::Shutdown);
    std::puts("PASS voltage curve/filter/faults, refresh thresholds, panel settling, wake suppression, debounce, short/long and wrap");
}

void deadlineTests() {
    const uint32_t start = UINT32_MAX - 10;
    PowerButton key;
    key.reset(false, start);
    assert(key.nextWaitMs(start + 30) == 5);
    key.update(false, start + 35);
    assert(key.nextWaitMs(start + 35) == UINT32_MAX);
    key.update(true, start + 40);
    assert(key.nextWaitMs(start + 41) == 34);
    key.update(true, start + 75);
    assert(key.nextWaitMs(start + 2000) == 40);
    assert(key.update(true, start + 2040) == PowerButton::Shutdown);
    assert(key.nextWaitMs(start + 2040) == UINT32_MAX);
    assert(Battery::nextWaitMs(start + 60000, start, start + 59400) == 900);
    assert(Battery::alignWait(0, 220) == 0 && Battery::alignWait(900, 650) == 900);
    assert(Battery::alignWait(650, 900) == 900 && Battery::alignWait(650, 901) == 650);
    RefreshGate gate;
    gate.presented(start);
    assert(gate.nextWaitMs(start + 329) == 1 && gate.allows(start + 330));
    Sync::PageChanges batch;
    for (unsigned i = 0; i <= 4800; i += 800) batch.touch(Page::News, start + i);
    assert(batch.visibleWaitMs(start + 4800, Page::Overview) == UINT32_MAX);
    assert(batch.visibleWaitMs(start + 4800, Page::News) == 200);
    assert(batch.nextWaitMs(start + 4800) == 200 && !batch.release(start + 4999));
    assert(batch.release(start + 5000) && batch.nextWaitMs(start + 5000) == UINT32_MAX);
    assert(batch.pending(Page::News)); // Ready offscreen, no busy loop.
    batch.presented(Page::News);
    batch.touch(Page::Music, 100);
    assert(batch.visibleWaitMs(300, Page::Music) == 650);
    batch.presented(Page::Music);
    assert(!batch.release(950) && !batch.pending(Page::Music));
    std::puts("PASS deadlines: rollover, debounce/hold, ADC settle, gate, 5s cap, offscreen");
}

void pages(const char *folder) {
    batteryAndButton();
    deadlineTests();
    std::vector<uint8_t> mem(Canvas::FrameBytes);
    Canvas c(mem.data());
    Navigation n;
    ProductData d;
    d.art = &localArt();
    assert(d.art->alternateCount == 3 && d.art->portraitAt(0) == d.art->idle &&
           d.art->portraitAt(99) == d.art->idle);
    const ImageView invalid{};
    const ArtResources fallback{d.art->idle, &invalid, 1};
    assert(fallback.portraitAt(1) == d.art->idle);
    n.open(Page::Overview);
    std::fill(mem.begin(), mem.end(), 255);
    drawPage(c, n, d);
    for (int k = 1; k <= 4; ++k) {
        auto rotated = mem;
        Canvas patch(rotated.data());
        d.portraitIndex = k % 4;
        drawOverviewPortrait(patch, d);
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, d);
        assert(rotated == mem);
    }
    Sync::PageChanges batch;
    batch.touchReset(0);
    assert(batch.resetOnly() && batch.release(850));
    batch.touch(Sync::ComputerMusic, 851);
    assert(!batch.resetOnly());
    batch.presented(Page::Overview);
    for (auto page : {Page::Overview, Page::Today}) {
        n.open(page);
        d.rtc.valid = true;
        d.rtc.year = 2026;
        d.rtc.month = 12;
        d.rtc.day = 2;
        d.rtc.hour = 9;
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, d);
        for (int minute : {48, 47, 46, 1, 0}) {
            auto overlay = mem;
            Canvas patch(overlay.data());
            d.nextReset = {900, minute, false};
            d.rtc.minute = minute;
            if (page == Page::Overview) drawResetUpdate(patch, d);
            else drawClockUpdate(patch, d);
            auto before = mem;
            std::fill(mem.begin(), mem.end(), 255);
            drawPage(c, n, d);
            assert(mem == overlay);
            LocalRefresh::Plan bounded, full;
            LocalRefresh::compare(bounded, before.data(), mem.data(), true, 51840,
                                  page == Page::Overview ? ResetBox : ClockBox);
            LocalRefresh::compare(full, before.data(), mem.data(), true, 51840);
            assert(full.mode == bounded.mode && full.area == bounded.area && full.count == bounded.count);
        }
    }
    d.rtc = {};
    d.nextReset = {};
    std::puts("PASS isolated clock/reset pixels, bounded plans and mixed batch promotion");
    std::vector<uint32_t> hashes;
    for (int i = 0; i < int(Page::Count); ++i) {
        std::fill(mem.begin(), mem.end(), 255);
        n.open(Page(i));
        drawPage(c, n, d);
        auto original = mem;
        // The current *section*, not list scroll or global page index, sets the dots.
        const int first = i < 4 ? 0 : i < 8 ? 4 : 8, count = first == 8 ? 5 : 4;
        const int start = 480 - 10 * (count - 1);
        for (int dot = 0; dot < count; ++dot) {
            int cx = start + dot * 20;
            assert(c.sample(cx, 517) == (first + dot == i ? 0 : 15));
            assert(c.sample(cx + 4, 517) <= 3);
        }
        for (int y = 496; y < Canvas::Height; ++y)
            for (int x = 0; x < Canvas::Width; ++x)
                if (y < 512 || y > 522 || x < start - 5 || x > start + (count - 1) * 20 + 5)
                    assert(c.sample(x, y) == 15);
        auto previous = d.footer[i];
        d.footer[i] = "live / updated 12-07 15:01 UTC+8";
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, d);
        assert(original == mem); // A heartbeat alone cannot dirty the footer.
        d.footer[i] = previous;
        for (auto reading : {Battery::estimate(4200), Battery::estimate(4050), Battery::estimate(3700),
                             Battery::estimate(3450), Battery::estimate(3200), Battery::Reading{}}) {
            auto before = mem;
            d.battery = reading;
            std::fill(mem.begin(), mem.end(), 255);
            drawPage(c, n, d);
            auto overlay = before;
            Canvas overlayCanvas(overlay.data());
            drawBatteryUpdate(overlayCanvas, n, d);
            assert(overlay == mem);
            LocalRefresh::Plan plan;
            LocalRefresh::compare(plan, before.data(), mem.data(), true, LocalRefresh::MaxPartialPixels);
            assert(plan.mode == LocalRefresh::Mode::Partial);
            LocalRefresh::Plan bounded;
            LocalRefresh::compare(bounded, before.data(), mem.data(), true,
                                  LocalRefresh::MaxPartialPixels, BatteryHeaderBox);
            assert(plan.mode == bounded.mode && plan.area == bounded.area && plan.count == bounded.count);
            if (folder && reading.percent == 88 && !i)
                saveFrame(std::string(folder) + "/battery-normal.pgm", mem.data());
            assert(std::equal(mem.begin() + 54 * 480, mem.end(), original.begin() + 54 * 480));
            if (folder && reading.percent == 20 && !i)
                saveFrame(std::string(folder) + "/battery-low.pgm", mem.data());
        }
        assert(mem == original);
        uint32_t hash = 2166136261u;
        for (auto v : mem)
            hash = (hash ^ v) * 16777619u;
        assert(std::find(hashes.begin(), hashes.end(), hash) == hashes.end());
        hashes.push_back(hash);
        if (folder) saveFrame(std::string(folder) + "/" + std::to_string(i) + ".pgm", mem.data());
    }
    std::puts("PASS 13 section footers (4/4/5), hollow/filled centers, no live timestamp pixels");
    n.open(Page::Hardware);
    for (int row = 0; row < 7; ++row) assert(interact(n, {GestureKind::Up, 0, 0}, d));
    d.battery = Battery::estimate(3700);
    std::fill(mem.begin(), mem.end(), 255);
    drawPage(c, n, d);
    if (folder) saveFrame(std::string(folder) + "/battery-hardware.pgm", mem.data());
    auto low = mem;
    d.battery = Battery::estimate(3450);
    std::fill(mem.begin(), mem.end(), 255);
    drawPage(c, n, d);
    auto patched = low;
    Canvas patchCanvas(patched.data());
    drawBatteryUpdate(patchCanvas, n, d);
    assert(patched == mem);
    LocalRefresh::Plan batteryPlan;
    LocalRefresh::compare(batteryPlan, low.data(), mem.data(), true, LocalRefresh::MaxPartialPixels);
    assert(batteryPlan.mode == LocalRefresh::Mode::Partial);
    std::puts("PASS battery-only partial plans on 13 pages and scrolled Hardware");
    d.battery = {};
    n.open(Page::Overview);
    std::fill(mem.begin(), mem.end(), 255);
    drawPage(c, n, d);
    auto empty = mem;
    for (unsigned i = 0; i < 4; ++i) {
        const auto *asset = d.art->portraitAt(i);
        assert(asset && asset->bytes && asset->width == 288 && asset->height == 384 &&
               asset->stride == 144 && asset->length == 55296 && asset->format == Format::Gray4);
        d.portraitIndex = i;
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, d);
        assert((mem == empty) == (i == 0));
        if (folder) saveFrame(std::string(folder) + "/overview-portrait-" + std::to_string(i) + ".pgm",
                              mem.data());
    }
    d.portraitIndex = 0;
    d.usage.today = 0;
    std::fill(mem.begin(), mem.end(), 255);
    drawPage(c, n, d);
    assert(mem != empty);

    using namespace TypographySamples;
    const std::string longTitle = std::string(Title) + " / " + Title + " / " + Title;
    Message messages[] = {
        {longTitle.c_str(), "progress", Summary, Summary, "feed-1", "2026-12-02T10:30:00+08:00"},
        {Mixed, "completed", Chinese, Chinese, "feed-2", "2026-12-02T09:55:00+08:00"},
        {Narrow, "error", Symbols, Symbols, "feed-3", "2026-12-02T08:15:00+08:00"}
    };
    const std::string longEvent = std::string(Event) + Event + Event + Event;
    AgendaItem agenda[] = {{Event, 9 * 60}, {longEvent.c_str(), 10 * 60},
        {Japanese, -1}, {Narrow, 17 * 60}, {Chinese, 19 * 60}};
    d.currentTask = longTitle.c_str();
    d.messages = messages;
    d.messageCount = 3;
    d.music = {u8"幾億光年 · La Bohème / 晴天 — Live Session", u8"Omoinotake / 藤井風 / 周杰伦", "playing", "Windows Audio"};
    d.events = agenda;
    d.eventCount = 5;
    d.weatherPlace = City;
    d.weather = u8"18.4 ℃";
    d.weatherPlace = u8"兰州附近";
    d.weatherMetrics[0] = u8"体感 17 ℃   湿度 56%   风速 8 km/h";
    d.weatherMetrics[1] = u8"降水 5%   最高 19 ℃   最低 6 ℃";
    d.weatherStamp = u8"更新 12-02 09:00";
    d.forecastCount = 5;
    d.forecast[0] = {"12-03", "clear", u8"晴", u8"18 / 6 ℃", u8"降水 0%"};
    d.forecast[1] = {"12-04", "partly_cloudy", u8"少云", u8"17 / 8 ℃", u8"降水 5%"};
    d.forecast[2] = {"12-05", "rain", u8"雨", u8"14 / 7 ℃", u8"降水 80%"};
    d.forecast[3] = {"12-06", "fog", u8"雾", u8"13 / 7 ℃", u8"降水 20%"};
    d.forecast[4] = {"12-07", "snow", u8"雪", u8"9 / -2 ℃", u8"降水 60%"};
    d.weatherCondition = "partly_cloudy";
    d.rtc.valid = true;
    d.rtc.year = 2026;
    d.rtc.month = 12;
    d.rtc.day = 2;
    d.rtc.hour = 9;
    d.rtc.minute = 8;
    d.usage.fiveHour = 100;
    d.usage.weekly = 42;
    d.usage.yesterday = 965480;
    const char *days[] = {"2026-11-25","2026-11-26","2026-11-27","2026-11-28",
                          "2026-11-29","2026-11-30","2026-12-01"};
    for (int i = 0; i < 7; ++i) {
        d.usage.daily[i].date = days[i];
        d.usage.daily[i].tokens = i == 2 ? -1 : i == 3 ? 0 : (i % 3 + 1) * 1000;
    }
    d.quotaQuality = "stale";
    d.notices.feed = u8"已过期";
    d.quotaStamp = "12-02 09:30";
    d.footer[int(Page::Overview)] = "Quota stale  Usage no_data  Feed stale  Music live";
    d.footer[int(Page::Feed)] = "stale / updated 12-02 09:30 UTC+8";
    d.footer[int(Page::Music)] = "live / updated 12-02 09:00 UTC+8";
    d.touchReady = d.busReady = true;
    d.memorySampled = false; // Screen evidence has no target heap measurement.
    Repository repos[] = {
        {"example-long-repository-name-for-electronic-paper-layout-regression", u8"中文 Hello 世界 · 幾億光年 · Cœur et déjà vu.", "C++",
         "2026-12-02T01:31:00Z", u8"修复示例 / Build 祭り · Noël", "v1.0", 27, 2},
        {"e-paper", u8"屏幕显示与缓存恢复", "Python", "2026-12-02T01:04:00Z", "Update docs", {}, 15, 0},
        {"display-driver", {}, "C", "2026-12-01T01:04:00Z", {}, {}, 0, -1},
        {"demo-tool", u8"日本語と英語", "JavaScript", {}, {}, {}, 1, 0},
        {"font-tools", "Offline fonts and mixed text", "Python", {}, {}, {}, 0, 0}
    };
    d.github = {"example-owner", "ready", repos, 5, 7, 43, 2, false};
    d.githubCache = "RAM only";
    d.footer[int(Page::GitHub)] = "GitHub REST / live / Snapshot 12-02 09:30 UTC+8";
    n.open(Page::GitHub);
    assert(interact(n, {GestureKind::Up, 0, 0}, d) && n.scroll == 1);
    rememberPresentedRows(n, d);
    assert(interact(n, {GestureKind::Tap, 40, Layout::ListY + 12}, d) && n.detail == 1);
    std::swap(repos[0], repos[1]);
    reconcileDetails(n, d);
    assert(n.detail == 0);
    std::swap(repos[0], repos[1]);
    assert(interact(n, {GestureKind::Tap, 820, 145}, d) && n.detail < 0);
    d.wifi = "Connected";
    d.bridge = "Paired";
    d.record("Typography fixture");
    for (int i = 0; i < int(Page::Count); ++i) {
        std::vector<uint8_t> guarded(Canvas::FrameBytes + 2, 255);
        guarded.front() = guarded.back() = 129;
        Canvas rich(guarded.data() + 1);
        n.open(Page(i));
        drawPage(rich, n, d);
        assert(guarded.front() == 129 && guarded.back() == 129);
        for (int y = 0; y < Canvas::Height; ++y)
            for (int x = 0; x < Layout::Margin; ++x) {
                assert(rich.sample(x, y) == 15);
                assert(rich.sample(Canvas::Width - 1 - x, y) == 15);
            }
        if (folder) {
            saveFrame(std::string(folder) + "/rich-" + std::to_string(i) + ".pgm", guarded.data() + 1);
        }
        std::printf("PASS route %02d margins and dense model\n", i + 1);
    }
    if (folder) {
        ProductData preview = d;
        preview.usage.fiveHour = 74;
        preview.quotaQuality = "live";
        preview.notices.usage = u8"缓存";
        preview.quotaStamp = "12-02 21:27";
        preview.footer[int(Page::Overview)] = "Quota live  Usage cache  Feed stale  Music live";
        preview.nextReset = {23 * 60 + 45, 138, false};
        n.open(Page::Overview);
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, preview);
        saveFrame(std::string(folder) + "/next-reset.pgm", mem.data());
        const Message sample{"Finished", "completed", "Codex task finished"};
        preview.messages = &sample;
        preview.messageCount = 1;
        preview.music = {};
        preview.usage.fiveHour = 75;
        preview.usage.weekly = 17;
        preview.usage.yesterday = 0;
        preview.usage.today = -1;
        preview.localTodayTokens = 12200000;
        preview.usage.sevenDays = 496900000;
        preview.usage.lifetime = 1400000000;
        const int64_t sampleDays[] = {0, 42000000, 72000000, 87000000, 171000000, 124900000, 0};
        for (int i = 0; i < 7; ++i)
            preview.usage.daily[i].tokens = sampleDays[i];
        preview.nextReset = {15 * 60 + 37, 141, false};
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, preview);
        saveFrame(std::string(folder) + "/overview-design-fixture.pgm", mem.data());
        const auto withWarnings = mem;
        preview.notices = {};
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, preview);
        assert(withWarnings != mem);
        saveFrame(std::string(folder) + "/overview-clean-live.pgm", mem.data());
    }
    {
        ProductData preview = d;
        preview.music = {u8"アディオス", "DAZBEE", "playing", "Spotify.exe"};
        preview.footer[int(Page::Music)] = u8"Live · Updated 12-07 13:27 UTC+8";
        n.open(Page::Music);
        auto render = [&] {
            std::fill(mem.begin(), mem.end(), 255);
            drawPage(c, n, preview);
        };
        render();
        assert(c.sample(43, 156) == 15 && c.sample(194, 307) == 2);
        assert(c.sample(403, 419) == 3);
        const auto live = mem;
        if (folder)
            saveFrame(std::string(folder) + "/music-poster.pgm", mem.data());
        preview.notices.music = u8"缓存";
        render();
        assert(mem != live);
        assert(std::equal(mem.begin() + 125 * 480, mem.end(), live.begin() + 125 * 480));
        if (folder) saveFrame(std::string(folder) + "/music-cached.pgm", mem.data());
        preview.notices.music = nullptr;
        preview.music.source = "Spotify";
        render();
        assert(mem == live);
        preview.music.source = "Windows Audio";
        preview.music.playback = "paused";
        render();
        assert(mem != live && c.sample(410, 419) == 3);
        preview.music.playback = "stopped";
        render();
        assert(c.sample(410, 419) != 3);
        std::puts("PASS Music vinyl, Spotify display alias and playback states");
    }
    if (folder) {
        ProductData preview = d;
        preview.nextAgenda = preview.events[1].title;
        preview.nextAgendaTime = "12-02 10:00";
        preview.footer[int(Page::Today)] = "Calendar live / 12-02 08:55 UTC+8    Weather live";
        n.open(Page::Today);
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, preview);
        saveFrame(std::string(folder) + "/today-integrated.pgm", mem.data());
        preview.rtc.valid = false;
        preview.agenda = u8"日历读取失败";
        preview.eventCount = 0;
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, preview);
        const auto unavailable = mem;
        preview.rtc.day = 30;
        preview.rtc.month = 2;
        preview.rtc.valid = true;
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, preview);
        assert(mem == unavailable); // No synthetic date, time, or next item on invalid dates.
        saveFrame(std::string(folder) + "/today-unavailable.pgm", mem.data());
        preview.rtc = d.rtc;
        preview.rtc.day = 7;
        preview.rtc.hour = 13;
        preview.rtc.minute = 36;
        preview.weather = u8"-2.4 ℃";
        preview.weatherMetrics[0] = u8"体感 -6 ℃   湿度 79%   风速 7 km/h";
        preview.weatherMetrics[1] = u8"降水 88%   最高 -2 ℃   最低 -4 ℃";
        preview.weatherStamp = u8"更新 12-07 13:00";
        preview.footer[int(Page::Today)] = "Calendar live    Weather live";
        preview.agenda = u8"暂无日程";
        preview.nextAgenda = {};
        preview.forecast[0] = {"12-08", "snow", u8"雪", u8"-1 / -6 ℃", u8"降水 21%"};
        preview.forecast[1] = {"12-09", "clear", u8"晴", u8"1 / -7 ℃", u8"降水 0%"};
        preview.forecast[2] = {"12-10", "cloudy", u8"阴", u8"-1 / -7 ℃", u8"降水 2%"};
        preview.forecast[3] = {"12-11", "cloudy", u8"阴", u8"2 / -8 ℃", u8"降水 0%"};
        preview.forecast[4] = {"12-12", "snow", u8"雪", u8"0 / -4 ℃", u8"降水 24%"};
        const char *icons[] = {"clear", "partly_cloudy", "cloudy", "rain", "snow",
                               "thunderstorm", "fog", "windy", "clear_night"};
        std::vector<std::vector<uint8_t>> iconPixels;
        for (const char *code : icons) {
            preview.weatherCondition = code;
            std::fill(mem.begin(), mem.end(), 255);
            drawPage(c, n, preview);
            std::vector<uint8_t> icon;
            for (int y = 151; y < 275; ++y)
                for (int x = 564; x < 688; ++x)
                    icon.push_back(c.sample(x, y));
            assert(std::find(icon.begin(), icon.end(), 3) != icon.end());
            assert(std::find(iconPixels.begin(), iconPixels.end(), icon) == iconPixels.end());
            iconPixels.push_back(icon);
            saveFrame(std::string(folder) + "/weather-" + code + ".pgm", mem.data());
        }
        std::puts("PASS Today signed temperature, five-day forecast frame and nine distinct weather icons");
    }
    n.open(Page::Today);
    assert(interact(n, {GestureKind::Up, 0, 0}, d) && n.scroll == 1);
    assert(interact(n, {GestureKind::Up, 0, 0}, d) && n.scroll == 2);
    assert(interact(n, {GestureKind::Up, 0, 0}, d) && n.scroll == 3);
    assert(!interact(n, {GestureKind::Up, 0, 0}, d));
    d.eventCount = 1;
    reconcileDetails(n, d);
    assert(n.scroll == 0);

    n.open(Page::Feed);
    rememberPresentedRows(n, d);
    std::swap(messages[0], messages[1]); // Transport updates before the next panel refresh.
    assert(interact(n, {GestureKind::Tap, 42, Layout::ListY + 12}, d));
    assert(n.detail == 1 && n.detailIdSize == 6 && !memcmp(n.detailId, "feed-1", 6));
}
// Deterministic, fictional data for before/after comparisons. Hardware diagnostics
// below are sample readings, never measurements of the connected board.
void posterPages(const char *folder) {
    Message messages[] = {
        {u8"检查电子纸的局部刷新", "progress",
         u8"正在核对时钟走分时的屏幕变化。\n\n对照 14:27 和 14:28 的两帧画面，检查分钟数字是否清晰，并确认日期、天气和日程区域保持原样。",
         {}, "m1", "2026-12-07T06:28:00Z"},
        {"Calendar / 日程同步", "completed", u8"已更新本周日程，全天和跨日事件均已标记。", {}, "m2", "2026-12-07T06:12:00Z"},
        {u8"整理图像资源", "message", u8"四张立绘的预览已放入同一目录。", {}, "m3", "2026-12-07T05:40:00Z"},
        {u8"导出字体样张", "completed", u8"已生成 Open Sans 法语与中文混排样张。", {}, "m4", "2026-12-07T04:53:00Z"}
    };
    Repository repos[] = {
        {"Nivea-Ink", u8"面向电子纸的桌面信息终端", "C++", "2026-12-07T06:20:00Z",
         u8"统一日历和专注页面的日期格式", "v0.4.0", 112, 14},
        {"paper-bridge", u8"通过蓝牙同步桌面数据与日程", "Python", "2026-12-06T08:03:00Z", {}, {}, 36, 5},
        {"type-atlas", "Multilingual glyph atlas generator", "Rust", "2026-12-05T09:27:00Z", {}, {}, 18, 2},
        {"ink-preview", u8"灰阶图像与布局预览工具", "TypeScript", "2026-12-02T05:15:00Z", {}, {}, 9, 0}
    };
    NewsItem stories[] = {
        {u8"城市的夜空，還能看見多少星星？", u8"BBC 中文", "World", u8"從街道照明到自然保護區，研究者正在記錄夜空的變化。",
         "https://example.org/sky", "zh", "2026-12-07T06:25:00Z"},
        {"How birds navigate across the open ocean", "Nature", "Science", "A tracking study follows seabirds on their longest journeys.",
         "https://example.org/ocean", "en", "2026-12-07T05:56:00Z"},
        {"The new generation of electronic paper", "BBC Technology", "Technology", "Lightweight displays are finding a place beyond the e-reader.",
         "https://example.org/paper", "en", "2026-12-07T04:17:00Z"},
        {"A railway through the heart of the Alps", "The Guardian World", "World", "A night train brings mountain towns closer together.",
         "https://example.org/rail", "en", "2026-12-07T02:34:00Z"},
        {"The science of silence", "Nature", "Science", {}, "https://example.org/sound", "en", nullptr}
    };
    ProductData d;
    d.rtc = {true, 2026, 12, 7, 14, 30, 0};
    d.battery = Battery::estimate(4050);
    d.currentTask = u8"对比电子纸刷新前后的画面";
    d.messages = messages;
    d.messageCount = 4;
    d.footer[int(Page::Feed)] = "live / updated 12-07 14:28 UTC+8";
    d.github = {"ink-lab", "ready", repos, 4, 4, 175, 21, false};
    d.githubCache = "SPIFFS";
    d.footer[int(Page::GitHub)] = "GitHub REST / live / Snapshot 12-07 14:25 UTC+8";
    d.news = {stories, 5, nullptr, "12-07 14:26", false};
    d.touchReady = d.busReady = d.localRefresh = d.fsMounted = d.memorySampled = true;
    d.wifi = "Offline";
    d.bridge = "Paired";
    d.bleStatus = "Connected";
    d.buildStamp = "Dec  7 2026 10:25:04";
    d.powerMode = "CONNECTED_IDLE";
    d.cpuMHz = 80;
    d.flashBytes = 16 << 20;
    d.psramBytes = 8 << 20;
    d.internalFree = 82176; d.internalMin = 55488; d.internalBlock = 45056;
    d.spiramFree = 6382912; d.spiramMin = 6225408; d.spiramBlock = 6029312;
    d.cacheMount = "SPIFFS mounted";
    d.fsFree = 2468352;
    d.refreshes = 128; d.queuePeak = 2; d.restored = 7;
    for (const char *event : {"GT911 initialized", "RTC time valid", "Overview", "Today", "Calendar", "Device"})
        d.record(event);

    Navigation n;
    std::vector<uint8_t> frame(Canvas::FrameBytes + 2, 0xA5);
    Canvas c(frame.data() + 1);
    auto render = [&](const std::string &name) {
        std::fill(frame.begin() + 1, frame.end() - 1, 255);
        reconcileDetails(n, d);
        drawPage(c, n, d);
        rememberPresentedRows(n, d);
        assert(frame.front() == 0xA5 && frame.back() == 0xA5);
        if (folder) saveFrame(std::string(folder) + "/beauty-" + name + ".pgm", frame.data() + 1);
    };
    for (auto page : {Page::Feed, Page::GitHub, Page::News, Page::Device, Page::Connections,
                      Page::Hardware, Page::Display, Page::Maintenance}) {
        n.open(page);
        render(std::to_string(int(page)));
        if (page == Page::GitHub) {
            const auto live = frame;
            d.notices.github = u8"缓存";
            render("github-cached");
            assert(live != frame);
            d.notices.github = nullptr;
        }
        if (page == Page::Feed || page == Page::GitHub || page == Page::Maintenance) {
            const Box hit = page == Page::Maintenance ? Layout::logButton :
                            Layout::span(0, 8, Layout::ListY, Layout::ListRow);
            assert(interact(n, {GestureKind::Tap, hit.x + hit.w / 2, hit.y + hit.h / 2}, d) && n.detail == 0);
            render(page == Page::Feed ? "feed-detail" : page == Page::GitHub ? "github-detail" : "maintenance-log");
            assert(interact(n, {GestureKind::Tap, Layout::back.x + 8, Layout::back.y + 8}, d) && n.detail == -1);
        }
    }
    n.open(Page::Hardware);
    for (int i = 0; i < 7; ++i) {
        assert(interact(n, {GestureKind::Up, 400, 320}, d));
        // A battery row may scroll into view before the second one does.
        std::vector<uint8_t> updated(Canvas::FrameBytes, 255), target(Canvas::FrameBytes, 255);
        Canvas partial(updated.data()), full(target.data());
        drawPage(partial, n, d);
        auto low = d;
        low.battery = Battery::estimate(3450);
        drawBatteryUpdate(partial, n, low);
        drawPage(full, n, low);
        assert(updated == target);
        drawBatteryUpdate(partial, n, d);
        std::fill(target.begin(), target.end(), 255);
        drawPage(full, n, d);
        assert(updated == target);
    }
    render("hardware-end");
    assert(!interact(n, {GestureKind::Up, 400, 320}, d));
    n.open(Page::News);
    d.news.status = u8"Bridge 不可用";
    d.news.cached = true;
    render("news-cache");
    assert(interact(n, {GestureKind::Up, 400, 320}, d) && n.scroll == 4);
    render("news-last");
    assert(!interact(n, {GestureKind::Up, 400, 320}, d));
    d.news = {nullptr, 0, u8"暂无新闻", "12-07 14:26", false};
    render("news-empty");
    assert(!n.scroll);
    n.open(Page::GitHub);
    d.github = {"ink-lab", "rate_limited"};
    d.footer[int(Page::GitHub)] = "GitHub REST / no_data / Snapshot 12-07 14:25 UTC+8";
    render("github-error");
    d.github = {"ink-lab", "rate_limited", repos, 4, -1, -1, -1, true};
    repos[0].id = "Nivea-Ink-device-and-bridge-for-monochrome-electronic-paper-displays";
    render("github-cache");
    assert(interact(n, {GestureKind::Tap, 260, Layout::ListY + 9}, d) && n.detail == 0);
    render("github-cached-detail");
    n.open(Page::Feed);
    const std::string longName(90, 'W');
    d.currentTask = messages[0].task = longName.c_str();
    messages[0].summary = TypographySamples::Summary;
    render("feed-long");
    d.currentTask = {};
    d.messageCount = 0;
    d.footer[int(Page::Feed)] = "No data";
    render("feed-empty");
    assert(!interact(n, {GestureKind::Tap, 100, Layout::ListY + 8}, d));
    n.open(Page::Connections);
    d.bleStatus = "Disconnected";
    d.bridge = "Offline";
    render("connections-offline");
    d.bleStatus = "Not initialized";
    d.bridge = "Waiting for receiver";
    render("connections-waiting");
    std::puts("PASS eight poster pages, list/details, cache, empty states and offline fixtures");
}
void calendarPage(const char *folder) {
    using namespace Gregorian;
    Navigation n;
    ProductData d;
    std::vector<uint8_t> mem(Canvas::FrameBytes);
    Canvas c(mem.data());
    auto draw = [&]() {
        std::fill(mem.begin(), mem.end(), 255);
        reconcileDetails(n, d);
        drawPage(c, n, d);
        rememberPresentedRows(n, d);
    };
    auto tap = [&](int x, int y) { return interact(n, {GestureKind::Tap, x, y}, d); };
    auto selected = [&](int y, int m, int day) {
        const auto &s = n.calendar.selected;
        return s.year == y && s.month == m && s.day == day;
    };
    auto preview = [&](const char *name) {
        if (folder) saveFrame(std::string(folder) + "/" + name, mem.data());
    };
    d.rtc.valid = true;
    d.rtc.year = 2024;
    d.rtc.month = 2;
    d.rtc.day = 29;
    n.open(Page::Today);
    draw();
    const auto initialToday = mem;
    assert(interact(n, {GestureKind::Left, 300, 200}, d) && n.page == Page::Calendar);
    draw();
    assert(selected(2024, 2, 29) && n.calendar.month.month == 2);
    const int todayX = Layout::Margin + 3 * 80;
    const int todayY = 215 + 4 * 39;
    assert(c.sample(todayX + 40, todayY + 1) <= 2);    // today outline
    assert(c.sample(todayX + 40, todayY + 3) == 0);  // selection fill
    assert(!tap(546, 150));
    assert(tap(Layout::Margin + 80 + 60, 215 + 3 * 39 + 14)); // February 20
    draw();
    assert(selected(2024, 2, 20) && d.rtc.day == 29);
    assert(c.sample(todayX + 40, todayY + 1) <= 2);
    assert(c.sample(todayX + 40, todayY + 3) == 15);
    assert(c.sample(Layout::Margin + 80 + 40, 215 + 3 * 39 + 3) == 0);
    preview("calendar-leap-selected.pgm");

    assert(tap(472, 150) && n.calendar.month.month == 3 && selected(2024, 3, 20));
    assert(tap(todayX + 60, 225)); // February is still on the physical panel.
    assert(n.calendar.month.month == 2 && selected(2024, 2, 1));
    draw();
    assert(tap(Layout::Margin + 40, 225)); // January spillover cell
    assert(n.calendar.month.month == 1 && selected(2024, 1, 29));
    assert(tap(546, 150) && selected(2024, 2, 29));
    assert(interact(n, {GestureKind::Right, 500, 200}, d) && n.page == Page::Today);
    assert(selected(2024, 2, 29));
    draw();
    assert(mem == initialToday);  // Browsing can't change the TODAY date or weekday.
    assert(interact(n, {GestureKind::Left, 300, 200}, d) && n.page == Page::Calendar);
    d.rtc.month = 1;
    d.rtc.day = 1;
    assert(tap(546, 150));
    draw();
    assert(selected(2024, 1, 1));
    for (int month = 1; month <= 12; ++month) {
        assert(n.calendar.month.year == 2024 && n.calendar.month.month == month);
        MonthGrid expected;
        assert(buildMonthGrid(n.calendar.month, expected));
        assert(weekday(expected.cells[0].date) == Weekday::Monday);
        draw();
        assert(tap(472, 150) && n.calendar.selected.day == 1);
    }
    assert(n.calendar.month.year == 2025 && n.calendar.month.month == 1);
    assert(tap(424, 150));
    assert(n.calendar.month.year == 2024 && n.calendar.month.month == 12);
    assert(tap(546, 150) && selected(2024, 1, 1) && n.calendar.month.month == 1);

    d.rtc.year = 2026;
    d.rtc.month = 12;
    d.rtc.day = 3;
    n.open(Page::Calendar);
    n.calendar = {};
    draw();
    preview("calendar-open.pgm");
    {
        CalendarEvents::Cache cache;
        CalendarEvents::Result empty;
        d.rtc.day = 7;
        n.calendar = {};
        reconcileDetails(n, d);
        empty.key = CalendarPage::request(n.calendar, d.rtc);
        empty.status = CalendarEvents::Status::Empty;
        empty.marks[4] = empty.marks[5] = true;
        cache.apply(empty, 0);
        d.calendarEvents = &cache;
        draw();
        preview("calendar-december.pgm");
        d.calendarEvents = nullptr;
        d.rtc.day = 3;
        n.calendar = {};
        draw();
    }
    d.rtc.day = 4;
    draw();
    assert(selected(2026, 12, 3) && d.rtc.day == 4);  // midnight moves today only

    n.open(Page::Calendar);
    n.calendar = {};
    d.rtc.valid = false;
    draw();
    preview("calendar-rtc-unavailable.pgm");
    assert(!n.calendar.month.year && n.calendar.presented.year == 2000);
    assert(!n.calendar.selected.year && !tap(546, 150));
    assert(tap(424, 150) && n.calendar.month.year == 1999 && n.calendar.month.month == 12);
    n.open(Page::Calendar);
    n.calendar = {};
    d.rtc.valid = true;
    d.rtc.month = 2;
    d.rtc.day = 30;
    draw();
    assert(!n.calendar.selected.year && !tap(546, 150));
    d.rtc.day = 28;
    draw();
    assert(selected(2026, 2, 28));
    n.advanceSection();
    assert(n.page == Page::Device);

    for (uint32_t cp : {uint32_t(U'万'), uint32_t(U'历'), uint32_t(U'周'),
                        uint32_t(U'今'), uint32_t(U'选'), uint32_t(U'网'), uint32_t(U'围')}) {
        Glyph glyph;
        assert(ProductFont.lookup(cp, glyph) && glyph.width > 0);
    }
    std::puts("PASS Calendar 12-month rendering, February 29, selected/today markers, pending frames, RTC fallback and route return");
}

void focusPoster(const char *folder) {
    ProductData data;
    data.focus.dated = true;
    data.focus.todayMinutes = 7;
    Navigation nav;
    nav.open(Page::Focus);
    std::vector<uint8_t> frame(Canvas::FrameBytes, 255);
    Canvas c(frame.data());
    const auto render = [&](const char *name) {
        std::fill(frame.begin(), frame.end(), 255);
        drawPage(c, nav, data);
        if (folder)
            saveFrame(std::string(folder) + "/" + name + ".pgm", frame.data());
    };
    render("focus-poster-ready");
    assert(c.sample(556, 248) == 15 && c.sample(396, 248) == 15 && c.sample(554, 248) == 12);
    data.focus.mode = Focus::Mode::Running;
    data.focus.minutes = 18;
    render("focus-poster-running");
    assert(c.sample(556, 248) == 0 && c.sample(396, 248) == 15);
    data.focus.mode = Focus::Mode::Paused;
    render("focus-poster-paused");
    assert(c.sample(556, 248) == 0 && c.sample(396, 248) == 15);
    data.focus.mode = Focus::Mode::Done;
    data.focus.completed = true;
    data.focus.minutes = 0;
    data.focus.rounds = 1;
    render("focus-poster-done");
    assert(c.sample(556, 248) == 0 && c.sample(396, 248) == 0);
    assert(c.sample(802, 338) == 1 && c.sample(832, 338) == 15);
    data.focus.phase = Focus::Phase::ShortRest;
    data.focus.mode = Focus::Mode::Running;
    data.focus.minutes = 3;
    data.focus.completed = false;
    render("focus-poster-rest");
    assert(c.sample(556, 248) == 0 && c.sample(396, 248) == 15);
    std::puts("PASS Focus poster ready, elapsed minute arc, pause, completion and rest");
}
void newsPage(const char *folder, const char *sample) {
    Navigation n;
    ProductData d;
    n.open(Page::News);
    NewsItem rows[MaxNewsItems]{};
    for (auto &row : rows)
        row = {u8"新闻标题与摘要显示测试", "Publisher", "Science", u8"短摘要", "https://example.invalid/", "en", "2026-12-03T14:00:00Z"};
    d.news.rows = rows;
    d.news.count = MaxNewsItems;
    for (int i = 4; i <= 16; i += 4)
        assert(interact(n, {GestureKind::Up, 400, 320}, d) && n.scroll == i);
    assert(!interact(n, {GestureKind::Up, 400, 320}, d));
    assert(interact(n, {GestureKind::Down, 400, 320}, d) && n.scroll == 12);
    d.news.count = 5;
    reconcileDetails(n, d);
    assert(n.scroll == 4);
    assert(interact(n, {GestureKind::Left, 400, 320}, d) && n.page == Page::Today && n.scroll == 0);
    assert(interact(n, {GestureKind::Right, 400, 320}, d) && n.page == Page::News && n.scroll == 0);
    assert(interact(n, {GestureKind::Up, 400, 320}, d) && n.scroll == 4);
    assert(interact(n, {GestureKind::Right, 400, 320}, d) && n.page == Page::Focus);
    assert(interact(n, {GestureKind::Left, 400, 320}, d) && n.page == Page::News && n.scroll == 0);
    if (sample && folder) {
        std::ifstream file(sample, std::ios::binary);
        assert(file.good());
        std::ostringstream bytes;
        bytes << file.rdbuf();
        const auto payload = bytes.str();
        Sync::Receiver receiver;
        assert(!strcmp(receiver.accept(payload.data(), payload.size(), Sync::News,
                                        Sync::Origin::Bridge, Sync::UnknownTime, true), "OK"));
        Sync::Projection view;
        view.update(d, receiver, Sync::UnknownTime);
        std::vector<uint8_t> mem(Canvas::FrameBytes, 255);
        Canvas c(mem.data());
        drawPage(c, n, d);
        saveFrame(std::string(folder) + "/news-live.pgm", mem.data());
        const auto live = mem;
        receiver.setNewsFault(Sync::NewsFault::Network);
        view.update(d, receiver, Sync::UnknownTime);
        std::fill(mem.begin(), mem.end(), 255);
        drawPage(c, n, d);
        assert(mem != live && d.news.cached);
        saveFrame(std::string(folder) + "/news-cache.pgm", mem.data());
        if (d.news.count > 4) {
            assert(interact(n, {GestureKind::Up, 400, 320}, d));
            std::fill(mem.begin(), mem.end(), 255);
            drawPage(c, n, d);
            saveFrame(std::string(folder) + "/news-next.pgm", mem.data());
        }
    }
    std::puts("PASS NEWS navigation and four-item pagination");
}
void focusApplication(const char *folder) {
    auto swipe = [] {
        send(InputKind::TouchSample, 1, 400, 200);
        send(InputKind::TouchSample, 1, 250, 205);
        send(InputKind::TouchSample, 0);
        ticks += 500;
        loop();
    };
    auto returnToFocus = [] {
        send(InputKind::TouchSample, 1, 250, 200);
        send(InputKind::TouchSample, 1, 400, 205);
        send(InputKind::TouchSample, 0);
        ticks += 500;
        loop();
    };
    auto tap = [](int x, int y) {
        send(InputKind::TouchSample, 1, x, y);
        send(InputKind::TouchSample, 0);
    };
    auto preview = [&](const char *name) {
        if (folder)
            saveFrame(std::string(folder) + "/" + name, frame);
    };
    send(InputKind::UserPressed, 0); // DEVICE -> WORK
    ticks += 340;
    loop(); // Present OVERVIEW before leaving it, respecting the physical refresh gate.
    send(InputKind::UserPressed, 0); // WORK -> TODAY
    swipe(); // CALENDAR
    swipe(); // FOCUS
    auto &view = Application::data().focus;
    assert(view.mode == Focus::Mode::Ready && view.preset == 45);
    preview("focus-ready.pgm");
    tap(70, 341);
    assert(view.preset == 25);
    tap(70, 420); // The preset change may still be pending on the panel.
    assert(view.mode == Focus::Mode::Ready);
    ticks += 500;
    loop();
    tap(70, 420);
    assert(view.mode == Focus::Mode::Running && focusWrites == 2);
    ticks += 500;
    loop();
    preview("focus-running.pgm");
    auto count = draws + partialDraws;
    for (int i = 0; i < 15; ++i) {
        ticks += 1000;
        ++rtc.second;
        loop();
    }
    assert(draws + partialDraws == count && focusWrites == 2);
    tap(70, 420);
    assert(view.mode == Focus::Mode::Paused && focusWrites == 3);
    ticks += 500;
    loop();
    preview("focus-paused.pgm");
    tap(70, 420);
    assert(view.mode == Focus::Mode::Running && focusWrites == 4);
    swipe(); // NEWS
    count = draws + partialDraws;
    ticks += 2 * Focus::Minute;
    rtc.minute += 2;
    loop();
    assert(view.minutes == 23 && draws + partialDraws == count && focusWrites == 4);
    returnToFocus();
    assert(draws + partialDraws == count + 1);
    ticks += Focus::Minute;
    ++rtc.minute;
    loop();
    assert(view.minutes == 22 && draws + partialDraws == count + 2 && focusWrites == 4);
    ticks += 22 * Focus::Minute;
    rtc.minute += 22;
    loop();
    assert(view.mode == Focus::Mode::Done && view.rounds == 1 && focusWrites == 5);
    preview("focus-finished.pgm");
    tap(70, 420);
    assert(view.phase == Focus::Phase::ShortRest && view.mode == Focus::Mode::Ready && focusWrites == 6);
    ticks += 500;
    loop();
    preview("focus-break.pgm");
    for (uint32_t cp : U"待开始进行中已暂停短休长休等待确认计时断专注今日累计完成轮数分钟提前结束跳过休息时间无法可继续保存") {
        Glyph glyph;
        assert(!cp || ProductFont.lookup(cp, glyph));
    }
    std::puts("PASS FOCUS inputs, stale-frame touch rejection, off-page timing, minute redraw and completion redraw");
}

void application(const char *folder) {
    Display failed;
    hasPsram = false;
    assert(!failed.begin());
    hasPsram = true;
    failAlloc = true;
    assert(!failed.begin());
    failAlloc = false;
    pipelineReady = false;
    assert(!failed.begin() && !failed.refresh());
    pipelineReady = true;
    allocations = samples = 0;
    setup();
    assert(draws == 1 && allocations == 2 && samples == 10);
    auto &data = Application::data();
    assert(data.portraitIndex == 0);
    loop();
    assert(nextSleep > 0);
    const auto resetDraws = draws;
    const auto resetSuccesses = data.refreshes;
    // Simulate clock projections, independent of the RTC mock's initial date.
    data.nextReset = {900, 48, false};
    auto showReset = [&](RefreshSource source = RefreshSource::QuotaReset) {
        ticks += 500;
        data.changed(Page::Overview, source);
        loop();
    };
    data.quotaStamp = "12-01 08:30";
    showReset(); // Target time and status outside the mono window change.
    assert(draws == resetDraws + 1 && partialDraws == 0);
    for (const int minutes : {47, 46, 6000, 5999, 60, 59, 41, 40}) {
        if (minutes != 59)
            data.nextReset.remainingMinutes = minutes;
        else
            data.quotaStamp = "12-01 08:32"; // Stamp alone.
        if (minutes == 46)
            data.changed(Page::Today, RefreshSource::SyncBatch);
        if (minutes == 47) {
            data.quotaStamp = "12-01 08:31";
            data.changed(Page::Overview, RefreshSource::QuotaReset);
        }
        showReset(minutes == 47 || minutes == 46 || minutes == 59
                      ? RefreshSource::SyncBatch : RefreshSource::QuotaReset);
    }
    assert(draws == resetDraws + 1 && partialDraws == 8 && erasePasses > 0 && inkPasses > 0);
    data.nextReset.remainingMinutes = 39;
    showReset(); // Bounded run reconditions on this update.
    assert(draws == resetDraws + 2 && partialDraws == 8);
    data.nextReset.remainingMinutes = 0;
    showReset(); // WAITING FOR SYNC extends outside the window.
    assert(draws == resetDraws + 3 && partialDraws == 8);
    data.nextReset = {};
    data.quotaStamp = nullptr;
    showReset();
    assert(draws == resetDraws + 4 && partialDraws == 8);
    assert(data.refreshes == resetSuccesses + 12 && data.portraitIndex == 0);
    std::puts("PASS Quota sparse 48->47->46, hour width change, both polarities, cap and full fallback");
    for (int i = 0; i < 2000; ++i)
        loop();
    assert(draws == 5);
    ticks += 500;
    data.changed(Page::Overview); // A revision alone is not a visible data change.
    loop();
    assert(draws == 5 && data.portraitIndex == 0);
    for (unsigned i = 1; i <= 4; ++i) {
        ticks += 500;
        data.usage.today = i * 1000;
        data.usage.fiveHour = 76 - i;
        data.usage.weekly = 40 - i;
        // A burst with both sparse and out-of-window pixels draws once, in full.
        if (i == 1) {
            data.nextReset = {900, 25, false};
            BridgeClient::background.touch(Sync::Quota, ticks);
            loop();
            assert(draws == 5 && partialDraws == 8);
            assert(nextSleep <= Sync::PageChanges::QuietMs && nextSleep > 0);
            ticks += 400;
            data.music.title = "Latest in batch";
            BridgeClient::background.touch(Sync::ComputerMusic, ticks);
            loop();
            assert(draws == 5 && partialDraws == 8);
            ticks += Sync::PageChanges::QuietMs;
        } else {
            data.changed(Page::Overview, RefreshSource::QuotaReset);
        }
        loop();
        assert(draws == 5 + i && data.portraitIndex == i % 4);
    }
    const auto portraitDraws = draws - 1;
    ticks += 340;
    loop(); // The last data-driven render just restarted the existing refresh gate.
    send(InputKind::TouchSample, 1, 400, 200);
    send(InputKind::TouchSample, 0);
    assert(draws == portraitDraws + 1);
    BridgeClient::background.touch(Page::Feed, ticks);
    send(InputKind::TouchSample, 1, 400, 200);
    send(InputKind::TouchSample, 1, 250, 205);
    send(InputKind::TouchSample, 0);
    assert(draws == portraitDraws + 2);
    assert(!BridgeClient::background.pending(Page::Feed));
    send(InputKind::UserPressed, 0);
    assert(draws == portraitDraws + 2);
    ticks += 340;
    loop();
    assert(draws == portraitDraws + 3 && data.portraitIndex == 0);
    rtc.valid = true;
    rtc.year = 2026;
    rtc.month = 12;
    rtc.day = 1;
    rtc.hour = 8;
    rtc.minute = 30;
    ticks += 1000;
    loop();
    assert(draws == portraitDraws + 4);
    rtc.second = 30;
    ticks += 1000;
    loop();
    assert(draws == portraitDraws + 4);
    Application::data().changed(Page::Music);
    loop();
    assert(draws == portraitDraws + 4);
    Application::data().agenda = "Fixture";
    Application::data().changed(Page::Today);
    loop();
    assert(draws == portraitDraws + 5);
    ticks+=5000;
    Application::data().changed(Page::Today);
    loop();
    assert(draws == portraitDraws + 5); // Same visible frame despite revision.
    const auto todayPartials = partialDraws;
    ++rtc.minute;
    ticks += 1000;
    loop();
    assert(draws == portraitDraws + 5 && partialDraws == todayPartials + 1);
    std::puts("PASS Today clock minute updates through generic partial refresh");
    send(InputKind::TouchSample, 1, 400, 200);
    send(InputKind::TouchSample, 1, 250, 205);
    send(InputKind::TouchSample, 0);
    ticks += 500;
    loop();
    assert(draws == portraitDraws + 6); // Swipe from TODAY to Calendar.
    const auto calendarRevision = Application::data().revision[int(Page::Calendar)];
    ++rtc.minute;
    ticks += 1000;
    loop();
    assert(draws == portraitDraws + 6 && Application::data().revision[int(Page::Calendar)] == calendarRevision);
    ++rtc.day;
    ticks += 1000;
    loop();
    assert(draws == portraitDraws + 7 && Application::data().revision[int(Page::Calendar)] != calendarRevision);
    Application::data().bridge = "Bridge unavailable";
    Application::data().changed(Page::Connections);
    send(InputKind::UserPressed, 0);
    ticks += 500;
    loop();
    assert(draws == portraitDraws + 8); // IO21 leaves Calendar while the Bridge is unavailable.
    focusApplication(folder);
    assert(data.portraitIndex == 1); // Returning from SYSTEM allowed one rotation, LIFE did not.
    std::puts("PASS static portrait boot default, four-frame wrap, visible data/re-entry only, no extra refresh");

    ticks += 1000;
    const auto idleDraws = draws;
    data.changed(Page::Focus);
    loop();
    assert(draws == idleDraws);
    BridgeClient::background.touch(Page::Device, ticks);
    BridgeClient::background.touch(Page::Overview, ticks);
    send(InputKind::UserPressed, 0); // Focus -> Device.
    assert(draws == idleDraws + 1); // An unchanged render did not start a physical cooldown.
    assert(!BridgeClient::background.pending(Page::Device));
    assert(BridgeClient::background.pending(Page::Overview));

    const auto previous = draws;
    const auto priorFaults = data.displayFaults;
    const auto allocated = allocations;
    failDraw = true;
    ticks += 500;
    send(InputKind::UserPressed, 0);
    assert(draws == previous + 1 && panel.empty() && !pipelineReady);
    assert(BridgeClient::background.pending(Page::Overview));
    const auto completed = Application::data().refreshes;
    ticks += 500;
    loop();
    assert(draws == previous + 1 && data.refreshes == completed);
    ticks += 500;
    loop();
    assert(draws == previous + 2 && data.refreshes == completed && !pipelineReady);
    assert(data.displayFaults == priorFaults + 1);

    data.changed(Page::Overview, RefreshSource::QuotaReset);
    failDraw = false;
    ticks += 1998; // Including the previous loop's delay, 1999 ms have elapsed.
    loop();
    assert(draws == previous + 2 && BridgeClient::background.pending(Page::Overview));
    loop();
    assert(draws == previous + 3 && data.refreshes == completed + 1);
    assert(pipelineReady && panel.empty() && allocations == allocated);
    assert(!BridgeClient::background.pending(Page::Overview));
    assert(!data.refreshSources[int(Page::Overview)]);
    std::puts("PASS refresh backoff, retained revision and automatic full redraw using the same buffer");

    // On Overview the isolated reset path must leave the shown battery at 80.
    adcFixture = {3990, 80};
    ticks += 61000;
    loop();
    assert(data.battery.percent == 80);
    data.nextReset = {900, 42, false};
    data.changed(Page::Overview);
    ticks += 2000;
    loop();
    adcFixture = {3980, 79};
    data.nextReset.remainingMinutes = 41;
    BridgeClient::background.touchReset(ticks);
    ticks += 61000;
    loop();
    assert(data.battery.percent == 79 && !BridgeClient::background.pending(Page::Overview));
    auto beforeBattery = data.refreshes;
    adcFixture = {3970, 78};
    ticks += 61000;
    loop();
    assert(data.battery.percent == 78 && data.refreshes == beforeBattery + 1);
    std::puts("PASS 80->79 during reset tick, then 78 refreshes against the displayed 80");
    send(InputKind::UserPressed, 0);
    ticks += 2000;
    loop();
    const auto oldDraws = draws;
    BridgeClient::background.touch(Sync::ComputerMusic, ticks);
    const auto previousStart = data.nextAgendaAt;
    data.nextAgendaAt = previousStart + 60000;
    data.nextAgenda = "Upcoming";
    data.nextAgendaTime = "09:00";
    BridgeClient::background.touchUpcoming(previousStart, data.nextAgendaAt, ticks);
    assert(BridgeClient::background.pending(Page::Today));
    ++rtc.minute;
    ticks += 500;
    data.changed(Page::Today, RefreshSource::Rtc);
    loop();
    assert(draws == oldDraws + 1 && !BridgeClient::background.pending(Page::Today));
    std::puts("PASS RTC and music crossing agenda boundary redraw TODAY with latest event");
    const auto passed = data.refreshes;
    const auto waves = partialDraws + draws;
    ticks += 1000;
    clockAvailable = false;
    ++rtc.minute;
    loop();
    assert(waves == partialDraws + draws && data.refreshes == passed);
    assert(data.refreshSources[int(Page::Today)] && nextSleep == 1000);
    clockAvailable = true;
    ticks += 998;
    loop();
    assert(waves == partialDraws + draws && nextSleep == 1);
    loop();
    assert(waves + 1 == partialDraws + draws && data.refreshes == passed + 1);
    assert(!data.refreshSources[int(Page::Today)]);
    std::puts("PASS rejected CPU boost blocks the waveform and retries the pending frame at deadline");
}
} // namespace
void uiTypography() {
    Glyph glyph{};
    const char32_t letters[] = U"éèêÉëàçÇœŒÆŸ«»’–—€";
    for (char32_t cp : letters)
        if (cp)
            assert(OpenSansUiFont.lookup(cp, glyph) && glyph.width > 0);
    std::vector<uint8_t> pixels(Canvas::FrameBytes, 0xff);
    Canvas c(pixels.data());
    TextStyle numerals;
    numerals.tabular = true;
    numerals.face = &OverviewNumbers70;
    numerals.size = 70;
    assert(c.measure("99.9%", numerals) <= 205);
    assert(c.measure("100.0%", numerals) > 205);
    numerals.face = &OverviewNumbers60;
    numerals.size = 60;
    assert(c.measure("100.0%", numerals) <= 205);
    TextStyle ui;
    ui.face = &OpenSansUiFont;
    ui.tabular = true;
    assert(c.measure("111", ui) == c.measure("888", ui));
    assert(c.measure(u8"News 中文", ui) > c.measure("News ??", ui));
    Text jp(u8"日本語のニュース");
    jp.language = TextLanguage::Japanese;
    TextStyle body;
    body.face = &JapaneseProductFont;
    c.text({0, 0, 400, 32}, jp, body);
    const auto japanese = pixels;
    std::fill(pixels.begin(), pixels.end(), 0xff);
    c.text({0, 0, 400, 32}, jp, ui);
    assert(pixels == japanese);
    const char *samples[] = {u8"La Bohème", u8"Je t’aime, même après toutes ces années.",
        u8"Cœur, Noël, français, œuvre, déjà vu.", u8"« Déjà vu » – ÆŒŸ"};
    ui.ellipsize = true;
    for (const char *sample : samples) {
        std::fill(pixels.begin(), pixels.end(), 0xff);
        c.text({8, 8, 70, 29}, sample, ui);
        bool visible = false;
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 82; ++x)
                if (c.sample(x, y) != 15) {
                    assert(x >= 8 && x < 78 && y >= 8 && y < 37);
                    visible = true;
                }
        assert(visible);
    }
    std::puts("PASS Open Sans French coverage, tabular digits, CJK fallback and clipped titles");
}

#include "overview_quota_tests.h"

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--overview-quota")) {
        overviewQuotaTests(argv[2]);
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "--news-check")) {
        navigation();
        newsPage(argv[2], argv[3]);
        return 0;
    }
    uiTypography();
    mixedText();
    geometry();
    navigation();
    pages(argc > 1 ? argv[1] : nullptr);
    posterPages(argc > 1 ? argv[1] : nullptr);
    calendarPage(argc > 1 ? argv[1] : nullptr);
    focusPoster(argc > 1 ? argv[1] : nullptr);
    newsPage(argc > 1 ? argv[1] : nullptr, argc > 2 ? argv[2] : nullptr);
    application(argc > 1 ? argv[1] : nullptr);
    Display timingDisplay;
    Display::RefreshTiming timing;
    failDraw = false;
    assert(!timingDisplay.refresh(&timing) && !timing.started);
    Display fullOnly;
    failShadow = true;
    assert(fullOnly.begin() && !fullOnly.partialAvailable() && fullOnly.refresh());
    failShadow = false;
    assert(timingDisplay.begin());
    auto canvas = timingDisplay.canvas();
    canvas.pixel(0, 0, 0);
    canvas.pixel(1, 0, 9); // An unchanged gray nibble in the same byte.
    assert(timingDisplay.refresh());
    canvas.pixel(0, 0, 15);
    canvas.pixel(16, 8, 0); // Adjacent tiles merge.
    canvas.pixel(959, 539, 0); // A second aligned region reaches the panel edge.
    LocalRefresh::Plan plan;
    timingDisplay.plan(plan, true);
    assert(plan.mode == LocalRefresh::Mode::Partial && plan.count == 2);
    assert(timingDisplay.refreshPartial(plan, timing) && timing.erased == 1 && timing.drawn == 2);
    assert(Canvas(paper).sample(1, 0) == 9);
    timingDisplay.plan(plan, true);
    assert(plan.mode == LocalRefresh::Mode::Unchanged);
    canvas.pixel(1, 0, 8);
    timingDisplay.plan(plan, true);
    assert(plan.mode == LocalRefresh::Mode::Full && timingDisplay.refresh());
    canvas.fill({0, 16, 960, 100}, 0);
    timingDisplay.plan(plan, true);
    assert(plan.mode == LocalRefresh::Mode::Full);
    canvas.fill({0, 16, 960, 100}, 15);
    for (int x = 64; x < 900; x += 120)
        canvas.pixel(x, 100, 0);
    timingDisplay.plan(plan, true);
    assert(plan.mode == LocalRefresh::Mode::Full); // Region budget.
    canvas.fill({0, 100, 960, 1}, 15);
    canvas.pixel(30, 0, 0);
    timingDisplay.plan(plan, true);
    assert(plan.mode == LocalRefresh::Mode::Partial);
    failDraw = true;
    assert(!timingDisplay.refreshPartial(plan, timing) && timing.started && panel.empty());
    timingDisplay.plan(plan, true);
    assert(plan.mode == LocalRefresh::Mode::Full); // Failed output did not commit the shadow.
    failDraw = false;
    assert(timingDisplay.refresh() && pipelineReady);
    std::puts("PASS merged tiles, distant regions, panel edges, exact gray guard, resource caps and failed shadow invalidation");
    simulatePhaseTime = true;
    ticks = UINT32_MAX - 5;
    assert(timingDisplay.refresh(&timing) && timing.started);
    assert(timing.clearMs == 7 && timing.grayMs == 11 && timing.totalMs == 23);
    failDraw = true;
    assert(!timingDisplay.refresh(&timing) && timing.started && panel.empty());
    assert(timing.clearMs == 7 && timing.grayMs == 11 && timing.totalMs == 23);
    std::puts("PASS refresh phase timings, millis rollover, preflight rejection and failed draw power-off");
    std::puts("PASS: pixel packing, clipping, image formats and dithering, text, 13 routes and "
              "frames, gestures, feed hit tests, RTC/data invalidation, throttle, PSRAM failures "
              "and physical clear.");
}
