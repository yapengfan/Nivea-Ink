#include "layout.h"
#include "sync_view.h"
#include <cassert>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace Sync;

namespace {
const std::string sample = R"({"tokens":45,"source":"local","date":"2026-12-03","timezone":"UTC","observedAt":"2026-12-03T23:59:55.000+00:00"})";

UsageObservation parse(const std::string &body) {
    return parseUsageObservation(body.data(), body.size());
}

void checkClockAndObservation() {
    RtcReading rtc{true, 2026, 12, 4, 7, 59, 59};
    auto before = rtcUtc(rtc, 480);
    auto observation = parse(sample);
    assert(before == timestampMs("2026-12-03T23:59:59Z"));
    assert(observation.tokens == 45 && observation.validAt(before));
    assert(!observation.validAt(observation.observedAt - 1));
    rtc.hour = 8;
    rtc.minute = rtc.second = 0;
    assert(rtcUtc(rtc, 480) == before + 1000 && !observation.validAt(rtcUtc(rtc, 480)));
    rtc.valid = false;
    assert(rtcUtc(rtc, 480) == UnknownTime && !observation.validAt(rtcUtc(rtc, 480)));
    rtc = {true, 2026, 2, 29, 8, 0, 0};
    assert(rtcUtc(rtc, 480) == UnknownTime);
    auto morning = sample;
    morning.replace(morning.find("23:59:55"), 8, "12:00:00");
    observation = parse(morning);
    assert(observation.validAt(observation.observedAt + 30 * 60000LL - 1));
    assert(!observation.validAt(observation.observedAt + 30 * 60000LL));
    for (const auto &replacement : {std::pair{"45", "-1"}, std::pair{"45", "false"},
                                    std::pair{"45", "9007199254740992"},
                                    std::pair{"local", "account"}, std::pair{"UTC", "CST"},
                                    std::pair{"2026-12-03", "2026-12-02"},
                                    std::pair{"23:59:55", "invalid!"}}) {
        auto invalid = sample;
        invalid.replace(invalid.find(replacement.first), std::strlen(replacement.first), replacement.second);
        assert(parse(invalid).tokens == -1);
    }
    assert(parse("").tokens == -1 && parse("{broken").tokens == -1);
    assert(parse(sample + std::string("\0x", 2)).tokens == -1);
    std::string padded = sample + std::string(UsageTodayMaxBody - sample.size(), ' ');
    assert(parse(padded).tokens == 45 && parse(padded + ' ').tokens == -1);
    auto zero = sample;
    zero.replace(zero.find("45"), 2, "0");
    assert(parse(zero).tokens == 0 && parse(zero).validAt(before));
    Receiver empty;
    ProductData ui;
    Projection projection;
    assert(!projection.updateUsageToday(ui, empty, parse(sample), before));
    std::cout << "UTC/RTC, age, bounded parse, and absence PASS\n";
}

void checkRendering() {
    Glyph glyph;
    assert(ProductFont.lookup(U'本', glyph) && glyph.width > 0);
    assert(ProductFont.lookup(U'机', glyph) && glyph.width > 0);
    std::vector<uint8_t> account(Canvas::FrameBytes, 255), local(account);
    Canvas accountCanvas(account.data()), localCanvas(local.data());
    ProductData ui;
    Navigation nav;
    ui.art = &localArt();
    assert(ui.art->idle && ui.art->idle->width == 288 && ui.art->idle->height == 384);
    ui.usage.today = 45;
    drawPage(accountCanvas, nav, ui);
    ui.usage.today = -1;
    ui.localTodayTokens = 45;
    drawPage(localCanvas, nav, ui);
    constexpr Box box{470, 174, 153, 21}; // overviewMetric: label only, above the numeric row.
    size_t changed = 0;
    for (size_t i = 0; i < local.size(); ++i) {
        if (local[i] == account[i])
            continue;
        ++changed;
        const int x = int(2 * i % Canvas::Width), y = int(2 * i / Canvas::Width);
        assert(x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h);
    }
    assert(changed > 20);
    std::cout << "960x540 Overview: same value, label-only pixel changes, CJK glyphs PASS\n";
}

void checkWire() {
    Receiver receiver;
    Projection projection;
    ProductData ui;
    std::string clock, account, observed, expected;
    unsigned cases = 0;
    while (std::getline(std::cin, clock)) {
        assert(std::getline(std::cin, account) && std::getline(std::cin, observed) && std::getline(std::cin, expected));
        int64_t accountValue = -2, localValue = -2;
        assert(std::istringstream(expected) >> accountValue >> localValue);
        const auto now = timestampMs(clock.c_str());
        assert(now != UnknownTime);
        if (!cases) {
            const std::string news = R"({"type":"news.rss","schemaVersion":1,"state":"ready","updatedAt":")" +
                                     clock + R"(","items":[{"id":"m86-04","title":"NEWS stays visible"}]})";
            assert(!std::strcmp(receiver.accept(news.data(), news.size(), News, Origin::Bridge, now, true), "OK"));
        } else if (cases == 3) {
            receiver.setNewsFault(NewsFault::Network);
        }
        const char *decision = receiver.accept(account.data(), account.size(), Sync::Usage, Origin::Bridge, now, true);
        assert(!std::strcmp(decision, "OK") || !std::strcmp(decision, "DUPLICATE"));
        projection.update(ui, receiver, now);
        const auto local = parse(observed);
        const auto previous = ui.localTodayTokens;
        assert(projection.updateUsageToday(ui, receiver, local, now) == (previous != localValue));
        assert(ui.usage.today == accountValue && ui.localTodayTokens == localValue);
        assert(ui.news.count == 1 && !std::strcmp(ui.news.rows[0].title.data, "NEWS stays visible"));
        assert(ui.news.cached == (cases >= 3));
        assert(!projection.updateUsageToday(ui, receiver, local, now));
        assert(ui.usage.yesterday == 1 && ui.usage.lifetime == 300 && ui.usage.sevenDays == 28);
        for (int i = 0; i < 7; ++i)
            assert(ui.usage.daily[i].tokens == 7 - i);
        if (localValue >= 0) {
            assert(projection.updateUsageToday(ui, receiver, local, UnknownTime));
            assert(ui.localTodayTokens < 0);
            assert(projection.updateUsageToday(ui, receiver, local, now));
        }
        ++cases;
    }
    assert(cases == 5);
    std::cout << cases << " wire cases PASS\n";
}
} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && !std::strcmp(argv[1], "--wire"))
        checkWire();
    else {
        checkClockAndObservation();
        checkRendering();
    }
}
