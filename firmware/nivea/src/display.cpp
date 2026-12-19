#include "display.h"

#include <Arduino.h>
#include <cstdlib>
#include <epd_driver.h>
#include <esp_heap_caps.h>


static_assert(Display::Width == EPD_WIDTH && Display::Height == EPD_HEIGHT,
              "Logical canvas must match the LILYGO landscape driver");
static_assert(EPD_WIDTH % 2 == 0, "LILYGO uses two pixels per framebuffer byte");

namespace {
static_assert(Canvas::FrameBytes == Display::FrameBytes, "Canvas and panel storage must match");
constexpr uint8_t White = 0xff;

struct HeapSnapshot {
    size_t internal;
    size_t spiram;
};

HeapSnapshot logHeap(const char *stage)
{
    const HeapSnapshot free = {
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
    };
    Serial.printf("[DISPLAY] %s: internal_free=%u B, spiram_free=%u B\n",
                  stage, static_cast<unsigned>(free.internal), static_cast<unsigned>(free.spiram));
    return free;
}
}

bool Display::begin()
{
#if defined(ARDUINO_ARCH_ESP32) && defined(LILYGO_T5_EPD47_S3)
    // A software reset may leave the external latch powered. Establish a
    // safe idle state before either framebuffer failure can return.
    epd_supply_init();
#endif
    logHeap("begin");
    if (!psramFound()) {
        Serial.println("[DISPLAY] Framebuffer not allocated: PSRAM unavailable after Arduino startup");
        return false;
    }

    frame_ = static_cast<uint8_t *>(ps_malloc(FrameBytes));
    Serial.printf("[DISPLAY] framebuffer=%s, requested=%u B\n",
                  frame_ ? "allocated" : "failed", static_cast<unsigned>(FrameBytes));
    if (!frame_) {
        logHeap("allocation failure");
        return false;
    }

    clearFrame();
    const auto before = logHeap("before epd_init");
    epd_init();
    const auto after = logHeap("after epd_init");
    Serial.printf("[DISPLAY] epd_init free delta: internal=%+ld B, spiram=%+ld B\n",
                  static_cast<long>(after.internal) - static_cast<long>(before.internal),
                  static_cast<long>(after.spiram) - static_cast<long>(before.spiram));
    if (!epd_pipeline_ready()) {
        Serial.println("[DISPLAY] driver unavailable");
        std::free(frame_);
        frame_ = nullptr;
        return false;
    }
    shadow_ = static_cast<uint8_t *>(ps_malloc(FrameBytes + LocalRefresh::ScratchBytes));
    if (!shadow_)
        Serial.println("[DISPLAY] shadow allocation failed; full refresh only");
    return true;
}

void Display::clearFrame()
{
    memset(frame_, White, FrameBytes);
}

void Display::plan(LocalRefresh::Plan &result, bool samePage, Box dirty) const
{
    LocalRefresh::compare(result, shadowValid_ ? shadow_ : nullptr, frame_,
                          samePage && partials_ < LocalRefresh::MaxPartials,
                          LocalRefresh::MaxAccumulatedPixels - partialArea_, dirty);
}

void Display::commit()
{
    if (shadow_) {
        memcpy(shadow_, frame_, FrameBytes);
        shadowValid_ = true;
    }
}

bool Display::refreshPartial(const LocalRefresh::Plan &plan, RefreshTiming &timing)
{
    timing = {};
    if (!frame_ || !shadowValid_ || !epd_pipeline_ready() || plan.mode != LocalRefresh::Mode::Partial ||
        !plan.count || plan.count > LocalRefresh::MaxRegions)
        return false;
    // The driver traverses the panel for each 15-phase call. Small fragments
    // sharing scanlines (e.g. percentage and battery fill) can share one pair
    // of passes. Only the original tiles may drive pixels or advance shadow.
    Box band = plan.regions[0];
    int commonTop = band.y, commonBottom = band.y + band.h;
    for (unsigned i = 1; i < plan.count; ++i) {
        const Box r = plan.regions[i];
        commonTop = std::max(commonTop, r.y);
        commonBottom = std::min(commonBottom, r.y + r.h);
        const int x = std::min(band.x, r.x), y = std::min(band.y, r.y);
        band = {x, y, std::max(band.x + band.w, r.x + r.w) - x,
                      std::max(band.y + band.h, r.y + r.h) - y};
    }
    constexpr int bandWidth = 128, bandHeight = 48;
    static_assert(bandWidth * bandHeight <= LocalRefresh::ScratchBytes, "Two packed G4 masks must fit");
    const bool compact = plan.count > 1 && commonTop < commonBottom &&
                         band.w <= bandWidth && band.h <= bandHeight;
    auto *const sparse = shadow_ + FrameBytes;
    const auto prepare = [&](Box box, Box window, bool erase, uint8_t *dst) {
        unsigned changed = 0;
        for (int y = box.y; y < box.y + box.h; ++y) {
            size_t pos = size_t(y) * (Width / 2) + box.x / 2;
            size_t out = size_t(y - window.y) * (window.w / 2) + (box.x - window.x) / 2;
            for (int x = 0; x < box.w / 2; ++x, ++pos) {
                const uint8_t before = shadow_[pos], after = frame_[pos];
                const auto active = (before ^ after) & (erase ? after : before);
                const bool lo = (active & 0x0f) == 0x0f, hi = (active & 0xf0) == 0xf0;
                dst[out++] = uint8_t((lo ? 0 : 0x0f) | (hi ? 0 : 0xf0));
                changed += unsigned(lo) + unsigned(hi);
            }
        }
        return changed;
    };
    const auto start = millis();
    shadowValid_ = false;
    for (unsigned i = 0; i < plan.count && epd_pipeline_ready(); ++i) {
        const Box box = compact ? band : plan.regions[i];
        const size_t bytes = size_t(box.w / 2) * box.h;
        // Reuse existing scratch. Prepare both masks before power-on when
        // they fit, otherwise stream one at a time as before.
        auto *const ink = 2 * bytes <= LocalRefresh::ScratchBytes ? sparse + bytes : nullptr;
        unsigned eraseCount = 0, inkCount = 0;
        if (compact) {
            // White is the no-op nibble in both existing waveforms.
            memset(sparse, White, 2 * bytes);
            for (unsigned j = 0; j < plan.count; ++j) {
                eraseCount += prepare(plan.regions[j], box, true, sparse);
                inkCount += prepare(plan.regions[j], box, false, ink);
            }
        } else {
            eraseCount = prepare(box, box, true, sparse);
            if (ink) inkCount = prepare(box, box, false, ink);
        }
        if (!timing.started) {
            epd_poweron();
            timing.started = true;
        }
        if (eraseCount)
            epd_draw_image({box.x, box.y, box.w, box.h}, sparse, WHITE_ON_WHITE);
        timing.erased += eraseCount;
        if (!epd_pipeline_ready()) break;
        if (!ink) inkCount = prepare(box, box, false, sparse);
        if (inkCount)
            epd_draw_image({box.x, box.y, box.w, box.h}, ink ? ink : sparse, BLACK_ON_WHITE);
        timing.drawn += inkCount;
        if (compact) break;
    }
    if (timing.started) epd_poweroff();
    timing.totalMs = millis() - start;
    if (!epd_pipeline_ready())
        return false;
    ++partials_;
    partialArea_ += plan.area;
    // Only successful, tile-aligned drives advance the committed shadow.
    for (unsigned i = 0; i < plan.count; ++i) {
        const auto r = plan.regions[i];
        for (int y = r.y; y < r.y + r.h; ++y) {
            const auto offset = (y * Width + r.x) / 2;
            memcpy(shadow_ + offset, frame_ + offset, r.w / 2);
        }
    }
    shadowValid_ = true;
    return true;
}

bool Display::refresh(RefreshTiming *timing)
{
    if (timing)
        *timing = {};
    if (!frame_ || !epd_recover_pipeline())
        return false;
    if (firstRefresh_) {
        logHeap("before first refresh");
    }
    const auto start = timing ? millis() : 0;
    if (timing) timing->started = true;
    shadowValid_ = false;
    epd_poweron();
    const auto clearStart = timing ? millis() : 0;
    // The BLACK_ON_WHITE waveform needs a white panel to replace old text.
    epd_clear();
    const auto grayStart = timing ? millis() : 0;
    epd_draw_grayscale_image(epd_full_screen(), frame_);
    const auto grayEnd = timing ? millis() : 0;
    epd_poweroff();
    if (timing) {
        timing->clearMs = grayStart - clearStart;
        timing->grayMs = grayEnd - grayStart;
        timing->totalMs = millis() - start;
    }
    if (firstRefresh_) {
        firstRefresh_ = false;
        logHeap("after first refresh");
    }
    if (!epd_pipeline_ready())
        return false;
    partials_ = 0;
    partialArea_ = 0;
    commit();
    return true;
}
