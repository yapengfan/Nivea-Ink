#include "http_tests.h"
#include "layout.h"
#include "sync_view.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <set>
#include <string_view>
#include <vector>

namespace {
using namespace Sync;
using Frame = std::vector<uint8_t>;
const auto now = timestampMs("2026-12-04T01:00:00Z");
std::vector<uint32_t> lookups;

std::string load(const char *path) {
    std::ifstream file(path, std::ios::binary);
    assert(file.good());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
std::vector<uint32_t> trace(const char *stage, const char *id, const char *field, Text text) {
    rapidjson::MemoryStream stream(text.data, text.size);
    std::vector<uint32_t> codepoints;
    std::set<uint32_t> absent;
    unsigned questions = 0;
    while (stream.Tell() < text.size) {
        unsigned cp;
        assert(rapidjson::UTF8<>::Decode(stream, &cp));
        codepoints.push_back(cp);
        questions += cp == '?';
        Glyph glyph;
        if (!ProductFont.lookup(cp, glyph))
            absent.insert(cp);
    }
    assert(!questions);
    std::cout << stage << ' ' << id << ' ' << field << " bytes=" << text.size
              << " scalars=" << codepoints.size() << " U+003F=" << questions << " utf8=";
    for (size_t n = 0; n < text.size; ++n)
        std::cout << std::hex << std::setw(2) << std::setfill('0') << unsigned(uint8_t(text.data[n])) << ' ';
    std::cout << "codepoints=";
    for (auto cp : codepoints)
        std::cout << "U+" << std::setw(4) << cp << ' ';
    std::cout << "glyphs=" << std::dec << codepoints.size() - std::count_if(codepoints.begin(), codepoints.end(),
                [&](uint32_t cp) { return absent.count(cp); }) << '/' << codepoints.size() << " missing=";
    for (auto cp : absent)
        std::cout << "U+" << std::hex << cp << ' ';
    std::cout << std::dec << '\n';
    return codepoints;
}
bool track(uint32_t cp, Glyph &glyph) {
    lookups.push_back(cp);
    return ProductFont.lookup(cp, glyph);
}
std::string_view view(Text t) { return {t.data, t.size}; }
Text valueText(const V &v) { return {v.GetString(), v.GetStringLength()}; }

void writeFrame(const std::string &path, Frame &memory) {
    Canvas c(memory.data());
    std::ofstream out(path, std::ios::binary);
    out << "P5\n960 540\n255\n";
    for (int y = 0; y < Canvas::Height; ++y)
        for (int x = 0; x < Canvas::Width; ++x)
            out.put(static_cast<char>(c.sample(x, y) * 17));
    assert(out.good());
}
void render(const std::string &folder, const char *name, const Navigation &n, const ProductData &d) {
    Frame bytes(Canvas::FrameBytes, 255);
    Canvas c(bytes.data());
    drawPage(c, n, d);
    writeFrame(folder + '/' + name + ".pgm", bytes);
}
void checkClipping(const NewsItem &longItem) {
    const char *prefix[] = {u8"黃", u8"國"};
    const Text longText[] = {longItem.title, longItem.summary};
    for (int i = 0; i < 2; ++i) {
        Frame actual(Canvas::FrameBytes, 255), expected(actual);
        Canvas a(actual.data()), b(expected.data());
        TextStyle style;
        style.size = i ? 18 : 23;
        style.lineHeight = style.size + 6;
        style.ellipsize = true;
        std::string clipped = std::string(prefix[i]) + prefix[i] + u8"…";
        const Box box{33, 14, a.measure(clipped.c_str(), style), style.lineHeight};
        a.text(box, longText[i], style);
        b.text(box, clipped.c_str(), style);
        assert(actual == expected);
        style.wrap = true;
        assert(Canvas::lineCount(u8"黃之鋒國", a.measure(u8"黃之", style), style) == 2);
    }
    std::puts("PASS NEWS UTF-8 clipping, ellipsis and existing CJK wrap boundaries");
}
} // namespace

int main(int argc, char **argv) {
    assert(argc == 4);
    unsigned extra = 0;
    for (uint32_t cp = 0x4e00; cp <= 0x9fff; ++cp) {
        Glyph glyph;
        assert(ProductFont.lookup(cp, glyph) && glyph.advance == 24);
        if (!glyph.packed2)
            continue;
        ++extra;
        bool ink = false;
        for (int y = 0; y < glyph.height; ++y)
            for (int x = 0; x < glyph.width; ++x) {
                const auto alpha = glyph.opacity(x, y);
                assert(alpha <= 15 && alpha % 5 == 0);
                ink |= alpha != 0;
            }
        assert(ink);
    }
    assert(extra == 15950);
    std::puts("PASS U+4E00..U+9FFF, 15950 nonempty supplementary bitmaps");
    const std::string fixture = load(argv[1]), wire = load(argv[2]), folder = argv[3];
    Doc expected;
    expected.Parse<rapidjson::kParseValidateEncodingFlag>(fixture.data(), fixture.size());
    assert(expected.IsArray() && expected.Size() == 3);
    HttpTests::Socket socket{wire};
    HttpTests::Reply reply;
    assert(HttpTests::read(socket, reply, NewsMaxBytes, true) == 200 && reply.online);
    const size_t headerEnd = wire.find("\r\n\r\n");
    assert(headerEnd != std::string::npos && wire.substr(headerEnd + 4) == std::string(reply.body, reply.size));
    const std::string_view response(reply.body, reply.size);
    Doc parsed;
    parsed.Parse<rapidjson::kParseValidateEncodingFlag>(reply.body, reply.size);
    assert(parsed.IsObject());
    Receiver receiver;
    assert(!std::strcmp(receiver.accept(reply.body, reply.size, News, Origin::Bridge, now, true), "OK"));
    Projection projection;
    ProductData data;
    projection.update(data, receiver, now);
    assert(data.news.count == 6 && !data.news.cached);
    Canvas measure(nullptr);
    const Typeface tracer{ProductFont.em, ProductFont.ascent, track};
    TextStyle style;
    style.face = &tracer;
    std::set<uint32_t> targets, missing;
    for (rapidjson::SizeType index = 0; index < expected.Size(); ++index) {
        const auto &test = expected[index];
        const auto &stored = (*receiver.entries[News].packet)["items"][index];
        const auto &row = data.news.rows[index];
        for (auto field : {"title", "summary"}) {
            if (!test.HasMember(field))
                continue;
            const char *id = test["id"].GetString();
            const auto sample = view(valueText(test[field]));
            assert(response.find(sample) != std::string_view::npos);
            trace("HTTP_BUFFER", id, field, {sample.data(), sample.size()});
            const auto json = valueText(parsed["items"][index][field]);
            assert(view(json) == sample);
            trace("JSON_PARSED", id, field, json);
            const auto valid = valueText(stored[field]);
            assert(view(valid) == sample);
            trace("FILTERED_STORED", id, field, valid);
            const auto text = !std::strcmp(field, "title") ? row.title : row.summary;
            assert(view(text) == sample);
            const auto decoded = trace("DRAW_TEXT", id, field, text);
            std::vector<uint32_t> expectedLookups;
            for (auto cp : decoded) {
                targets.insert(cp);
                expectedLookups.push_back(cp);
                Glyph glyph;
                if (!ProductFont.lookup(cp, glyph)) {
                    missing.insert(cp);
                    expectedLookups.push_back('?');
                }
            }
            lookups.clear();
            assert(measure.measure(text, style) > 0 && lookups == expectedLookups);
            std::cout << "CANVAS_DECODE " << id << ' ' << field << " scalars=" << decoded.size()
                      << " fallback_calls=" << lookups.size() - decoded.size() << '\n';
        }
    }
    assert(view(data.news.rows[3].title) == u8"BBC 25%：黃仁勳在聽證會承認「晶片被走私到中國」");
    assert(view(data.news.rows[3].summary) == u8"News 10年，俄羅斯襲烏克蘭多處25人死亡，德國駐基輔大使館受損");
    assert(data.news.rows[4].title.size == 480 && data.news.rows[4].summary.size == 540);
    assert(view(data.news.rows[4].title).substr(477) == u8"勳" && view(data.news.rows[4].summary).substr(537) == u8"變");
    assert(view(data.news.rows[5].title) == "BBC" && !data.news.rows[5].summary);
    checkClipping(data.news.rows[4]);

    Navigation nav;
    nav.open(Page::News);
    render(folder, "news-traditional", nav, data);
    assert(interact(nav, {GestureKind::Up, 400, 320}, data) && nav.scroll == 4);
    render(folder, "news-overflow", nav, data);
    assert(interact(nav, {GestureKind::Down, 400, 320}, data) && nav.scroll == 0);
    receiver.setNewsFault(NewsFault::Network);
    projection.update(data, receiver, now);
    assert(data.news.cached && data.news.count == 6 && view(data.news.rows[1].title) == expected[1]["title"].GetString());
    render(folder, "news-cached", nav, data);

    NewsItem control{};
    data.news = {};
    data.news.count = 1;
    data.news.rows = &control;
    control.title = "English headline: 25 percent";
    control.summary = "London news, Science and World.";
    render(folder, "news-english", nav, data);
    control.title = u8"简体新闻：北京天气与设备同步";
    control.summary = u8"今日更新，包含数字 25。";
    render(folder, "news-simplified", nav, data);
    control.title = u8"臺灣鐵路調整週末班次，旅客請留意轉乘資訊";
    control.summary = u8"颱風過後，鐵路與機場陸續恢復營運。氣象署提醒山區慎防豪雨。";
    render(folder, "news-han-extra", nav, data);
    data.art = &localArt();
    data.usage.yesterday = 10000;
    data.usage.sevenDays = 80000;
    data.usage.lifetime = 900000;
    data.localTodayTokens = 1000;
    nav.open(Page::Overview);
    render(folder, "overview-usage", nav, data);
    std::cout << "PASS NEWS mixed text, pagination, cache and control frames\n"
              << "TARGET_COVERAGE " << targets.size() - missing.size() << '/' << targets.size()
              << " MISSING=" << missing.size() << '\n';
    return missing.empty() ? 0 : 1;
}
