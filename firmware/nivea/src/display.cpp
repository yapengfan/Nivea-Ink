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
    return true;
}

void Display::clearFrame()
{
    memset(frame_, White, FrameBytes);
}

bool Display::refreshQuota(QuotaMono::Delta &delta, uint32_t &elapsedMs)
{
    elapsedMs = 0;
    if (!frame_ || !epd_pipeline_ready() || (!delta.removed && !delta.added))
        return false;
    constexpr auto box = QuotaMono::Window;
    constexpr Rect_t area{box.x, box.y, box.w, box.h};
    // A row-time value from the existing gray waveform tables. The 1-bit
    // API takes it directly, unlike epd_push_pixels' scaled clear time.
    constexpr int PulseTime = 50;
    const auto start = millis();
    epd_poweron();
    if (delta.removed)
        epd_draw_frame_1bit(area, delta.erase.data(), WHITE_ON_BLACK, PulseTime);
    if (delta.added)
        epd_draw_frame_1bit(area, delta.ink.data(), BLACK_ON_WHITE, PulseTime);
    epd_poweroff();
    elapsedMs = millis() - start;
    return epd_pipeline_ready();
}

bool Display::refresh(RefreshTiming *timing)
{
    if (timing)
        *timing = {};
    if (!frame_ || !epd_pipeline_ready())
        return false;
    if (firstRefresh_) {
        logHeap("before first refresh");
    }
    const auto start = timing ? millis() : 0;
    if (timing) timing->started = true;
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
    if (!epd_pipeline_ready()) {
        std::free(frame_);
        frame_ = nullptr;
        return false;
    }
    return true;
}
