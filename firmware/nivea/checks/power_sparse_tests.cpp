// The mock panel rejects *any* driven pixel whose old or new nibble is wrong.
// Pass an optional reference display.cpp and --baseline for the same workload.
#include <Arduino.h>
#include <epd_driver.h>
#include <cassert>
#include <cstdlib>
#include "display.h"
#include "pages.h"

namespace {
bool powered = false, healthy = true;
unsigned passes, rejectAt, activations;
uint8_t glass[Display::FrameBytes];
const uint8_t *target;
}
TestSerial Serial;
uint32_t millis() { return 0; }
bool psramFound() { return true; }
void *ps_malloc(size_t n) { return std::malloc(n); }
size_t heap_caps_get_free_size(unsigned) { return 100000; }
void epd_init() {}
bool epd_pipeline_ready() { return healthy; }
bool epd_recover_pipeline() { return healthy = true; }
Rect epd_full_screen() { return {960, 540}; }
void epd_poweron() { assert(!powered); powered = true; ++activations; }
void epd_poweroff() { assert(powered); powered = false; }
void epd_clear() { assert(powered); }
void epd_draw_grayscale_image(Rect, uint8_t *p) { assert(powered); std::memcpy(glass, p, sizeof glass); }
void epd_draw_image(Rect_t r, uint8_t *mask, DrawMode_t mode) {
    assert(powered && healthy && r.x >= 0 && r.y >= 0 && r.x % 16 == 0 && r.w % 16 == 0);
    assert(r.x + r.w <= 960 && r.y + r.h <= 540 && r.w * r.h <= LocalRefresh::MaxRegionPixels);
    assert(mode == WHITE_ON_WHITE || mode == BLACK_ON_WHITE);
    const uint8_t next = mode == WHITE_ON_WHITE ? 15 : 0;
    Canvas real(glass);
    unsigned driven = 0;
    for (int y = 0; y < r.h; ++y) {
        for (int x = 0; x < r.w; ++x) {
            const auto value = mask[(y * r.w + x) / 2] >> (4 * (x % 2)) & 15;
            if (value == 15) continue;
            const int px = r.x + x, py = r.y + y;
            assert(!value && real.sample(px, py) == 15 - next);
            assert(((target[py * 480 + px / 2] >> (4 * (px % 2))) & 15) == next);
            real.pixel(px, py, next);
            ++driven;
        }
    }
    assert(driven);
    if (++passes == rejectAt) healthy = false;
}

int main(int argc, char **argv) {
    const bool baseline = argc == 2 && !std::strcmp(argv[1], "--baseline");
    Display screen;
    assert(screen.begin());
    auto canvas = screen.canvas();
    target = screen.pixels();
    LocalRefresh::Plan p;
    Display::RefreshTiming timing;
    auto apply = [&]() {
        screen.plan(p, true);
        assert(p.mode == LocalRefresh::Mode::Partial);
        unsigned before = passes, rails = activations;
        assert(screen.refreshPartial(p, timing) && timing.started);
        assert(!powered && activations == rails + 1 && !std::memcmp(glass, target, sizeof glass));
        screen.plan(p, true);
        assert(p.mode == LocalRefresh::Mode::Unchanged);
        return passes - before;
    };
    Navigation nav;
    ProductData data;
    data.art = &localArt();
    unsigned updates = 0;
    for (int i = 0; i < int(Page::Count); ++i) {
        nav.open(Page(i));
        screen.clearFrame();
        data.battery = Battery::estimate(4200);
        drawPage(canvas, nav, data);
        assert(screen.refresh());
        for (int pct : {98, 89, 75, 51, 20, 10, 5, 0}) {
            data.battery = Battery::Reading{3500, pct};
            drawBatteryUpdate(canvas, nav, data);
            apply();
            ++updates;
        }
    }
    std::printf("13 pages, battery updates=%u, image passes=%u, phases=%u\n", updates, passes, passes * 15);
    auto change = [&](int x, int y) {
        canvas.pixel(x, y, 15); canvas.pixel(x+1, y, 0);
    };
    auto seed = [&](int x, int y) {
        canvas.pixel(x, y, 0); canvas.pixel(x+1, y, 15);
    };
    for (int x : {96, 128}) {
        screen.clearFrame();
        seed(0, 0); seed(x, 0);
        canvas.pixel(56, 0, 8);
        assert(screen.refresh());
        change(0, 0); change(x, 0);
        const auto calls = apply();
        assert(calls == (x == 96 && !baseline ? 2u : 4u));
        assert(timing.erased == 2 && timing.drawn == 2);
    }
    screen.clearFrame();
    seed(0, 0); seed(96, 32);
    assert(screen.refresh());
    change(0, 0); change(96, 32);
    assert(apply() == 4);
    for (int h : {64, 72, 128}) {
        screen.clearFrame();
        canvas.fill({0, 0, 128, h}, 0);
        assert(screen.refresh());
        canvas.fill({0, 0, 128, h}, 15);
        canvas.fill({128, 0, 128, h}, 0);
        assert(apply() == 2 && timing.erased == 128 * h && timing.drawn == 128 * h);
    }
    for (unsigned step : {1u, 2u}) {
        screen.clearFrame();
        seed(848, 539); seed(944, 539);
        assert(screen.refresh());
        change(848, 539); change(944, 539);
        screen.plan(p, true);
        rejectAt = passes + step;
        assert(!screen.refreshPartial(p, timing) && timing.started && !powered && passes == rejectAt);
        screen.plan(p, true);
        assert(p.mode == LocalRefresh::Mode::Full && screen.refresh());
        assert(!std::memcmp(glass, target, sizeof glass));
    }
    std::puts("PASS sparse masks, gray gap, unmerged boxes, scratch boundaries and recovery");
}
