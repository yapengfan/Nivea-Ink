#include "resources.h"
#include <algorithm>

namespace {
const uint8_t alpha[] = {
#include "../assets/roboto-alpha.inc"
};
struct Metric {
    uint16_t offset;
    uint8_t w, h, advance;
    int8_t left, top;
};
const Metric metrics[] = {
#include "../assets/roboto-metrics.inc"
};
const uint8_t cjkAlpha[] = {
#include "../assets/cjk-alpha.inc"
};
struct CjkMetric {
    uint32_t codepoint, offset;
    uint8_t w, h, advance;
    int8_t left, top;
};
static_assert(sizeof(CjkMetric) == 16, "Font report assumes 16-byte metrics");
const CjkMetric cjkMetrics[] = {
#include "../assets/cjk-metrics.inc"
};
// Only basic Han characters absent from the original atlas. Like the main
// atlas this stays in flash, including during measurement and line wrapping.
struct HanMetric {
    uint32_t offset;
    uint16_t codepoint;
    uint8_t w, h;
    int8_t left, top;
};
static_assert(sizeof(HanMetric) == 12, "Unexpected Han metric alignment");
const HanMetric hanMetrics[] = {
#include "../assets/han-extra-metrics.inc"
};
const uint8_t hanAlpha[] = {
#include "../assets/han-extra-alpha.inc"
};
bool extraHan(uint32_t cp, Glyph &glyph) {
    if (cp < 0x4e00 || cp > 0x9fff)
        return false;
    const auto *end = hanMetrics + sizeof(hanMetrics) / sizeof(*hanMetrics);
    const auto *m = std::lower_bound(hanMetrics, end, cp, [](const HanMetric &entry, uint32_t key) {
        return entry.codepoint < key;
    });
    if (m == end || m->codepoint != cp)
        return false;
    glyph = {hanAlpha + m->offset, m->w, m->h, 24, m->left, m->top, true};
    return true;
}
bool lookup(uint32_t cp, Glyph &glyph) {
    if (cp >= 32 && cp <= 126) {
        const auto &m = metrics[cp - 32];
        glyph = {alpha + m.offset, m.w, m.h, m.advance, m.left, m.top};
        return true;
    }
    const auto *end = cjkMetrics + sizeof(cjkMetrics) / sizeof(*cjkMetrics);
    const auto *m = std::lower_bound(cjkMetrics, end, cp, [](const CjkMetric &entry, uint32_t codepoint) {
        return entry.codepoint < codepoint;
    });
    if (m == end || m->codepoint != cp)
        return extraHan(cp, glyph);
    glyph = {cjkAlpha + m->offset, m->w, m->h, m->advance, m->left, m->top};
    return true;
}
bool japaneseLookup(uint32_t cp, Glyph &glyph) {
    return lookup(cp + 0x110000, glyph) || lookup(cp, glyph);
}
const uint8_t openSansAlpha[] = {
#include "../assets/open-sans-alpha.inc"
};
const CjkMetric openSansMetrics[] = {
#include "../assets/open-sans-metrics.inc"
};
template <size_t N>
bool atlasGlyph(uint32_t cp, Glyph &glyph, const CjkMetric (&metrics)[N], const uint8_t *alpha) {
    const auto *end = metrics + N;
    const auto *m = std::lower_bound(metrics, end, cp, [](const CjkMetric &entry, uint32_t codepoint) {
        return entry.codepoint < codepoint;
    });
    if (m == end || m->codepoint != cp)
        return false;
    glyph = {alpha + m->offset, m->w, m->h, m->advance, m->left, m->top};
    return true;
}
bool openSansGlyph(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, openSansMetrics, openSansAlpha);
}
const uint8_t overviewAlpha29[] = {
#include "../assets/open-sans-overview-29-alpha.inc"
};
const CjkMetric overviewMetrics29[] = {
#include "../assets/open-sans-overview-29-metrics.inc"
};
bool overviewLookup29(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, overviewMetrics29, overviewAlpha29);
}
const uint8_t overviewAlpha37[] = {
#include "../assets/open-sans-overview-37-alpha.inc"
};
const CjkMetric overviewMetrics37[] = {
#include "../assets/open-sans-overview-37-metrics.inc"
};
bool overviewLookup37(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, overviewMetrics37, overviewAlpha37);
}
const uint8_t overviewAlpha60[] = {
#include "../assets/open-sans-overview-60-alpha.inc"
};
const CjkMetric overviewMetrics60[] = {
#include "../assets/open-sans-overview-60-metrics.inc"
};
bool overviewLookup60(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, overviewMetrics60, overviewAlpha60);
}
const uint8_t overviewAlpha70[] = {
#include "../assets/open-sans-overview-70-alpha.inc"
};
const CjkMetric overviewMetrics70[] = {
#include "../assets/open-sans-overview-70-metrics.inc"
};
bool overviewLookup70(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, overviewMetrics70, overviewAlpha70);
}
bool openSansLookup(uint32_t cp, Glyph &glyph) {
    return openSansGlyph(cp, glyph) || lookup(cp, glyph);
}
bool japaneseOpenSansLookup(uint32_t cp, Glyph &glyph) {
    return openSansGlyph(cp, glyph) || japaneseLookup(cp, glyph);
}
const uint8_t todayAlpha56[] = {
#include "../assets/open-sans-today-56-alpha.inc"
};
const CjkMetric todayMetrics56[] = {
#include "../assets/open-sans-today-56-metrics.inc"
};
bool todayLookup56(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, todayMetrics56, todayAlpha56);
}
const uint8_t todayAlpha70[] = {
#include "../assets/open-sans-today-70-alpha.inc"
};
const CjkMetric todayMetrics70[] = {
#include "../assets/open-sans-today-70-metrics.inc"
};
bool todayLookup70(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, todayMetrics70, todayAlpha70);
}
const uint8_t calendarAlpha76[] = {
#include "../assets/open-sans-calendar-76-alpha.inc"
};
const CjkMetric calendarMetrics76[] = {
#include "../assets/open-sans-calendar-76-metrics.inc"
};
bool calendarLookup76(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, calendarMetrics76, calendarAlpha76);
}
const uint8_t calendarAlpha91[] = {
#include "../assets/open-sans-calendar-91-alpha.inc"
};
const CjkMetric calendarMetrics91[] = {
#include "../assets/open-sans-calendar-91-metrics.inc"
};
bool calendarLookup91(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, calendarMetrics91, calendarAlpha91);
}
const uint8_t focusAlpha166[] = {
#include "../assets/open-sans-focus-166-alpha.inc"
};
const CjkMetric focusMetrics166[] = {
#include "../assets/open-sans-focus-166-metrics.inc"
};
bool focusLookup166(uint32_t cp, Glyph &glyph) {
    return atlasGlyph(cp, glyph, focusMetrics166, focusAlpha166);
}
const uint8_t portraitPixels[] = {
#include "../assets/portrait-g4.inc"
};
static_assert(sizeof(portraitPixels) == 288 * 384 / 2, "Invalid portrait size");
const ImageView portrait = {portraitPixels, sizeof(portraitPixels), 288, 384, 144, Format::Gray4};
#include "../assets/portrait-alternates.inc"
const ArtResources art = {&portrait, alternatePortraits, sizeof(alternatePortraits) / sizeof(*alternatePortraits)};
} // namespace
const Typeface ProductFont = {24, 20, lookup};
const ArtResources &localArt() { return art; }
const ImageView *ArtResources::portraitAt(size_t index) const {
    if (index == 0 || index > alternateCount || !alternates || !idle)
        return idle;
    const auto &image = alternates[index - 1];
    if (!image.bytes || image.width != idle->width || image.height != idle->height ||
        image.stride != idle->stride || image.length != idle->length || image.format != idle->format)
        return idle;
    return &image;
}

const Typeface JapaneseProductFont = {24, 20, japaneseLookup};
// The rasterizer uses a 24 px EM and baseline-relative glyph bearings.
const Typeface OpenSansUiFont = {24, 20, openSansLookup};
const Typeface JapaneseOpenSansUiFont = {24, 20, japaneseOpenSansLookup};
const Typeface OverviewNumbers29 = {29, 25, overviewLookup29};
const Typeface OverviewNumbers37 = {37, 32, overviewLookup37};
const Typeface OverviewNumbers60 = {60, 60, overviewLookup60};
const Typeface OverviewNumbers70 = {70, 60, overviewLookup70};
const Typeface TodayNumbers56 = {56, 60, todayLookup56};
const Typeface TodayNumbers70 = {70, 60, todayLookup70};
const Typeface CalendarNumbers76 = {76, 64, calendarLookup76};
const Typeface CalendarNumbers91 = {91, 77, calendarLookup91};
const Typeface FocusNumbers166 = {166, 139, focusLookup166};
