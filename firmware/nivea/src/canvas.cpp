#include "canvas.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

Box intersect(Box a, Box b) {
    const int x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::max(0, std::min(a.x + a.w, b.x + b.w) - x),
            std::max(0, std::min(a.y + a.h, b.y + b.h) - y)};
}
void Canvas::pixel(int x, int y, uint8_t gray) {
    if (unsigned(x) >= Width || unsigned(y) >= Height || !clip.contains(x, y))
        return;
    uint8_t &b = pixels[(y * Width + x) / 2];
    gray = std::min<uint8_t>(15, gray);
    b = (x & 1) ? (b & 15) | (gray << 4) : (b & 240) | gray;
}
uint8_t Canvas::sample(int x, int y) const {
    if (unsigned(x) >= Width || unsigned(y) >= Height)
        return 15;
    return (pixels[(y * Width + x) / 2] >> (4 * (x & 1))) & 15;
}
void Canvas::line(int x, int y, int ex, int ey, uint8_t gray) {
    // Clip before stepping, including lines whose endpoints are far off-screen.
    Box bounds = intersect(clip, {0, 0, Width, Height});
    if (bounds.w == 0 || bounds.h == 0)
        return;
    const int right = bounds.x + bounds.w - 1, bottom = bounds.y + bounds.h - 1;
    auto outside = [&](int px, int py) {
        return (px < bounds.x ? 1 : 0) | (px > right ? 2 : 0) | (py < bounds.y ? 4 : 0) |
               (py > bottom ? 8 : 0);
    };
    while (true) {
        int a = outside(x, y), b = outside(ex, ey);
        if (!(a | b))
            break;
        if (a & b)
            return;
        const int cut = a ? a : b;
        double nx = x, ny = y;
        const double dx = double(ex) - x, dy = double(ey) - y;
        if (cut & 12) {
            ny = (cut & 4) ? bounds.y : bottom;
            nx += dx * (ny - y) / dy;
        } else {
            nx = (cut & 1) ? bounds.x : right;
            ny += dy * (nx - x) / dx;
        }
        if (a) {
            x = int(nx);
            y = int(ny);
        } else {
            ex = int(nx);
            ey = int(ny);
        }
    }
    const int dx = std::abs(ex - x), dy = -std::abs(ey - y);
    const int sx = x < ex ? 1 : -1, sy = y < ey ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        pixel(x, y, gray);
        if (x == ex && y == ey)
            break;
        const int twice = 2 * err;
        if (twice >= dy) {
            err += dy;
            x += sx;
        }
        if (twice <= dx) {
            err += dx;
            y += sy;
        }
    }
}
void Canvas::fill(Box b, uint8_t gray) {
    b = intersect(intersect(b, clip), {0, 0, Width, Height});
    for (int y = b.y; y < b.y + b.h; ++y)
        for (int x = b.x; x < b.x + b.w; ++x)
            pixel(x, y, gray);
}
void Canvas::border(Box b, uint8_t gray) {
    if (b.w <= 0 || b.h <= 0)
        return;
    fill({b.x, b.y, b.w, 1}, gray);
    fill({b.x, b.y + b.h - 1, b.w, 1}, gray);
    fill({b.x, b.y, 1, b.h}, gray);
    fill({b.x + b.w - 1, b.y, 1, b.h}, gray);
}
namespace {
constexpr uint32_t Replacement = 0xfffd;
uint32_t decode(const char *&pos, const char *end) {
    uint8_t first = uint8_t(*pos++);
    if (first < 128)
        return first;
    int count = first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : first >= 0xc2 ? 1 : 0;
    if (!count || first > 0xf4)
        return Replacement;
    uint32_t cp = first & (0x7f >> (count + 1));
    const uint32_t minimum = count == 3 ? 0x10000 : count == 2 ? 0x800 : 0x80;
    while (count--) {
        if (pos == end || (uint8_t(*pos) & 0xc0) != 0x80)
            return Replacement;
        cp = (cp << 6) | (uint8_t(*pos++) & 63);
    }
    return cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)
        ? Replacement : cp;
}
bool between(uint32_t cp, uint32_t lo, uint32_t hi) { return cp >= lo && cp <= hi; }
bool variation(uint32_t cp) {
    return between(cp, 0xfe00, 0xfe0f) || between(cp, 0xe0100, 0xe01ef);
}
bool combining(uint32_t cp) {
    return between(cp, 0x0300, 0x036f) || between(cp, 0x3099, 0x309a)
        || between(cp, 0x1f3fb, 0x1f3ff) || cp == 0x20e3;
}
uint32_t compose(uint32_t base, uint32_t mark) {
    struct Pair { uint16_t base, mark, result; };
    static constexpr Pair pairs[] = {
#include "../assets/compose.inc"
    };
    for (const Pair &p : pairs)
        if (base == p.base && mark == p.mark)
            return p.result;
    return Replacement;
}
uint32_t cluster(const char *&pos, const char *end) {
    uint32_t base = decode(pos, end);
    if (base == '\r') {
        if (pos != end && *pos == '\n')
            ++pos;
        return '\n';
    }
    if (base == '\n' || base == 0x2028 || base == 0x2029)
        return '\n';
    if (base == '\t')
        return ' ';
    if (base < 32 || between(base, 0x7f, 0x9f))
        return Replacement;
    while (pos != end) {
        const char *next = pos;
        uint32_t cp = decode(next, end);
        if (variation(cp)) {
            pos = next;
        } else if (combining(cp)) {
            base = compose(base, cp);
            pos = next;
        } else if (cp == 0x200d) {
            pos = next;
            // A dangling joiner must leave the following line boundary intact.
            if (pos != end && *pos != '\n' && *pos != '\r')
                decode(pos, end);
            base = Replacement;
        } else {
            break;
        }
    }
    return base;
}
bool expandableSpace(uint32_t cp) { return cp == ' ' || cp == 0x3000; }
bool opening(uint32_t cp) {
    switch (cp) {
    case '(': case '[': case '{': case U'（': case U'［': case U'｛':
    case U'«': case U'「': case U'『': case U'《': case U'〈': case U'【': case U'“': case U'‘':
        return true;
    default: return false;
    }
}
bool closing(uint32_t cp) {
    switch (cp) {
    case ')': case ']': case '}': case ',': case '.': case ':': case ';': case '!': case '?': case '%':
    case U'）': case U'］': case U'｝': case U'」': case U'』': case U'》': case U'〉':
    case U'»': case U'】': case U'”': case U'’': case U'，': case U'。': case U'！': case U'？':
    case U'、': case U'：': case U'；': case U'％': case U'・': case U'…':
        return true;
    default: return false;
    }
}
bool eastAsian(uint32_t cp) {
    return between(cp, 0x2e80, 0x9fff) || between(cp, 0xf900, 0xfaff)
        || between(cp, 0xff01, 0xffef) || between(cp, 0x20000, 0x323af);
}
int scale(int n, const TextStyle &s) {
    const int magnitude = (std::abs(n) * s.size + s.face->em / 2) / s.face->em;
    return n < 0 ? -magnitude : magnitude;
}
bool glyphFor(uint32_t cp, const TextStyle &s, Glyph &g) {
    if (cp == 0xa0)
        cp = ' ';
    return s.face->lookup(cp, g) || s.face->lookup('?', g);
}
int advance(uint32_t cp, const Glyph &g, const TextStyle &s) {
    Glyph zero;
    int width = g.advance;
    if (s.tabular && between(cp, '0', '9') && s.face->lookup('0', zero))
        width = zero.advance;
    return std::max(1, scale(width, s) + s.spacing + (s.bold ? 1 : 0));
}
int widthOf(uint32_t cp, const TextStyle &s) {
    Glyph g;
    return glyphFor(cp, s, g) ? advance(cp, g, s) : 0;
}
struct Line { const char *last, *next; int width; };
Line fit(const char *first, const char *end, int limit, const TextStyle &s) {
    const char *pos = first;
    int width = 0, inkWidth = 0;
    const char *inkEnd = first;
    Line preferred{first, first, 0}, safe = preferred;
    uint32_t previous = 0;
    while (pos != end) {
        const char *next = pos;
        const uint32_t cp = cluster(next, end);
        if (cp == '\n')
            return {inkEnd, next, inkWidth};
        const bool spaced = expandableSpace(cp);
        if (pos != first && !opening(previous) && !closing(cp) && !spaced &&
            cp != 0xa0 && previous != 0xa0 && cp != 0x202f && previous != 0x202f) {
            safe = {inkEnd, pos, inkWidth};
            if (expandableSpace(previous) || eastAsian(previous) || eastAsian(cp) || previous == '-')
                preferred = safe;
        }
        const int step = widthOf(cp, s);
        if (width + step > limit) {
            if (s.wrap && preferred.next != first)
                return preferred;
            if (s.wrap && safe.next != first)
                return safe;
            if (spaced && pos != first) {
                while (next != end) {
                    const char *after = next;
                    if (!expandableSpace(cluster(after, end)))
                        break;
                    next = after;
                }
                return {inkEnd, next, inkWidth};
            }
            return pos == first ? Line{first, next, 0} : Line{inkEnd, pos, inkWidth};
        }
        width += step;
        if (!spaced) {
            inkEnd = next;
            inkWidth = width;
        }
        previous = cp;
        pos = next;
    }
    return {inkEnd, end, inkWidth};
}
Line fitEllipsis(const char *first, const char *last, int limit, const TextStyle &s) {
    const char *pos = first;
    Line fitted{first, first, 0};
    int width = 0;
    while (pos != last) {
        auto cp = cluster(pos, last);
        width += widthOf(cp, s);
        if (width > limit)
            break;
        if (!expandableSpace(cp) && !opening(cp))
            fitted = {pos, pos, width};
    }
    return fitted;
}
// Decisions apply to a single text run. Unlabelled Han-only runs use SC.
TextStyle regionalStyle(Text run, TextStyle style) {
    const bool ui = style.face == &OpenSansUiFont;
    if ((!ui && style.face != &ProductFont) || run.language == TextLanguage::Chinese)
        return style;
    bool japanese = run.language == TextLanguage::Japanese;
    const char *p = run.data, *end = p + run.size;
    while (!japanese && p != end) {
        uint32_t cp = decode(p, end);
        japanese = between(cp, 0x3041, 0x3096) || between(cp, 0x30a1, 0x30fa);
    }
    if (japanese)
        style.face = ui ? &JapaneseOpenSansUiFont : &JapaneseProductFont;
    return style;
}
} // namespace

int Canvas::measure(Text str, const TextStyle &style) const {
    const TextStyle s = regionalStyle(str, style);
    if (!s.face || s.face->em <= 0 || s.size <= 0)
        return 0;
    int width = 0;
    const char *pos = str.data, *end = pos + str.size;
    while (pos != end) {
        auto cp = cluster(pos, end);
        if (cp == '\n')
            break;
        width += widthOf(cp, s);
    }
    return width;
}
int Canvas::lineCount(Text str, int width, const TextStyle &style) {
    const TextStyle s = regionalStyle(str, style);
    if (!s.face || s.face->em <= 0 || width <= 0 || s.size <= 0)
        return 0;
    int lines = 0;
    const char *pos = str.data, *end = pos + str.size;
    while (pos != end) {
        pos = fit(pos, end, width, s).next;
        ++lines;
        if (!s.wrap)
            break;
    }
    return lines;
}
void Canvas::text(Box b, Text str, const TextStyle &style, int skipLines) {
    const TextStyle s = regionalStyle(str, style);
    if (!str || s.size <= 0 || s.lineHeight <= 0 || !s.face || s.face->em <= 0 ||
        b.w <= 0 || b.h <= 0)
        return;
    const Box old = clip;
    clip = intersect(clip, b);
    const char *pos = str.data, *end = pos + str.size;
    while (skipLines-- > 0 && pos != end)
        pos = fit(pos, end, b.w, s).next;
    const int rows = s.wrap ? std::max(1, b.h / s.lineHeight) : 1;
    for (int row = 0; row < rows && pos != end; ++row) {
        Line line = fit(pos, end, b.w, s);
        const char *next = line.next;
        const int markerWidth = widthOf(0x2026, s);
        const bool truncated = s.ellipsize && markerWidth <= b.w && next != end &&
            row + 1 == rows;
        if (truncated && line.width + markerWidth > b.w)
            line = fitEllipsis(pos, line.last, b.w - markerWidth, s);
        const int width = line.width + (truncated ? markerWidth : 0);
        int x = b.x, y = b.y + row * s.lineHeight;
        if (s.align == Align::Right)
            x += b.w - width;
        else if (s.align == Align::Center)
            x += (b.w - width) / 2;
        auto draw = [&](uint32_t cp) {
            Glyph g;
            if (!glyphFor(cp, s, g))
                return;
            const int w = scale(g.width, s), h = scale(g.height, s);
            const int step = advance(cp, g, s);
            const int center = (s.tabular && between(cp, '0', '9'))
                ? (step - scale(g.advance, s) - s.spacing - (s.bold ? 1 : 0)) / 2 : 0;
            const int left = x + center + scale(g.left, s);
            const int top = y + scale(s.face->ascent - g.top, s);
            for (int j = 0; j < h; ++j) {
                const int py = top + j;
                if (py < clip.y || py >= clip.y + clip.h)
                    continue;
                for (int i = 0; i < w; ++i) {
                    const int sx = i * g.width / w, sy = j * g.height / h;
                    const uint8_t a = g.opacity(sx, sy);
                    if (!a)
                        continue;
                    const int px = left + i;
                    auto blend = [&](int col) {
                        pixel(col, py, (sample(col, py) * (15 - a) + s.ink * a + 7) / 15);
                    };
                    blend(px);
                    if (s.bold)
                        blend(px + 1);
                }
            }
            x += step;
        };
        while (pos < line.last)
            draw(cluster(pos, line.last));
        if (truncated)
            draw(0x2026);
        pos = next;
    }
    clip = old;
}
namespace {
// Two bounded error rows shared by the single rendering task.
int16_t errors[2][Canvas::Width + 2];
int luminance(const ImageView &s, int x, int y) {
    const uint8_t *row = s.bytes + size_t(y) * s.stride;
    switch (s.format) {
    case Format::Mono1:
        return (row[x / 8] & (128 >> (x & 7))) ? 255 : 0;
    case Format::Gray4:
        return ((row[x / 2] >> (x & 1 ? 0 : 4)) & 15) * 17;
    case Format::Gray8:
        return row[x];
    case Format::RGB888:
        return (77 * row[x * 3] + 150 * row[x * 3 + 1] + 29 * row[x * 3 + 2] + 128) >> 8;
    }
    return 255;
}
} // namespace
bool Canvas::image(Box dst, const ImageView &s, Box crop, Tone tone) {
    if (!s.bytes || s.width <= 0 || s.height <= 0 || s.width > 32767 || s.height > 32767)
        return false;
    const int pitch = s.format == Format::Mono1    ? (s.width + 7) / 8
                      : s.format == Format::Gray4  ? (s.width + 1) / 2
                      : s.format == Format::RGB888 ? s.width * 3
                                                   : s.width;
    if (s.stride < pitch || uint64_t(s.height - 1) * s.stride + pitch > s.length)
        return false;
    crop = intersect(crop, {0, 0, s.width, s.height});
    if (dst.w <= 0 || dst.h <= 0 || crop.w <= 0 || crop.h <= 0)
        return false;
    Box area = intersect(intersect(dst, clip), {0, 0, Width, Height});
    if (tone == Tone::Diffuse)
        std::memset(errors, 0, sizeof(errors));
    for (int y = 0; y < area.h; ++y) {
        int16_t *cur = errors[y & 1], *next = errors[(y + 1) & 1];
        if (tone == Tone::Diffuse)
            std::memset(next, 0, (area.w + 2) * sizeof(*next));
        for (int x = 0; x < area.w; ++x) {
            int sx = crop.x + (int64_t(area.x + x - dst.x) * crop.w) / dst.w;
            int sy = crop.y + (int64_t(area.y + y - dst.y) * crop.h) / dst.h;
            int lum = luminance(s, sx, sy);
            int q = (lum + 8) / 17;
            if (tone != Tone::Gray) {
                if (tone == Tone::Diffuse)
                    lum = std::max(0, std::min(255, lum + cur[x + 1] / 16));
                q = lum >= 128 ? 15 : 0;
                if (tone == Tone::Diffuse) {
                    int e = lum - q * 17;
                    cur[x + 2] += 7 * e;
                    next[x] += 3 * e;
                    next[x + 1] += 5 * e;
                    next[x + 2] += e;
                }
            }
            pixel(area.x + x, area.y + y, q);
        }
    }
    return true;
}
