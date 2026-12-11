#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct Box {
    int x, y, w, h;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
Box intersect(Box a, Box b);

enum class Format { Mono1, Gray4, Gray8, RGB888 };
enum class Tone { Gray, Threshold, Diffuse };
// Packed input assets are MSB-first; the panel framebuffer is even-pixel-low.
struct ImageView {
    const uint8_t *bytes;
    size_t length;
    int width, height, stride;
    Format format;
};
struct Glyph {
    const uint8_t *alpha;
    int width, height, advance, left, top;
    bool packed2; // Omitted by legacy aggregate initializers (4-bit alpha).
    uint8_t opacity(int x, int y) const {
        if (packed2)
            return ((alpha[y * ((width + 3) / 4) + x / 4] >> (2 * (x & 3))) & 3) * 5;
        return (alpha[y * ((width + 1) / 2) + x / 2] >> (4 * (x & 1))) & 15;
    }
};
struct Typeface {
    int em, ascent;
    bool (*lookup)(uint32_t codepoint, Glyph &out);
};
extern const Typeface ProductFont, JapaneseProductFont;
extern const Typeface OpenSansUiFont, JapaneseOpenSansUiFont;
// Protocol text carries an explicit byte length and may contain embedded NUL.
enum class TextLanguage : uint8_t { Unspecified, Chinese, Japanese };
struct Text {
    const char *data;
    size_t size;
    TextLanguage language = TextLanguage::Unspecified;
    Text(const char *text = nullptr) : data(text ? text : ""), size(text ? strlen(text) : 0) {}
    Text(const char *text, size_t bytes) : data(text ? text : ""), size(text ? bytes : 0) {}
    explicit operator bool() const { return size != 0; }
};
enum class Align { Left, Center, Right };
struct TextStyle {
    int size = 21, lineHeight = 27, spacing = 0;
    bool bold = false, tabular = false, wrap = false, ellipsize = false;
    Align align = Align::Left;
    uint8_t ink = 0;
    const Typeface *face = &ProductFont;
};

class Canvas {
  public:
    static constexpr int Width = 960, Height = 540;
    static constexpr size_t FrameBytes = Width / 2 * Height;
    explicit Canvas(uint8_t *frame) : pixels(frame) {}
    Box clip{0, 0, Width, Height};
    void pixel(int x, int y, uint8_t gray);
    uint8_t sample(int x, int y) const;
    void line(int x, int y, int endX, int endY, uint8_t gray = 0);
    void fill(Box box, uint8_t gray);
    void border(Box box, uint8_t gray = 0);
    int measure(Text text, const TextStyle &style) const;
    static int lineCount(Text text, int width, const TextStyle &style);
    void text(Box box, Text text, const TextStyle &style, int skipLines = 0);
    bool image(Box dst, const ImageView &src, Box crop, Tone tone = Tone::Gray);

  private:
    uint8_t *pixels;
};
