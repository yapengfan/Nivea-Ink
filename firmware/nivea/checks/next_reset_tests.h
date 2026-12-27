#pragma once
#include "cache_tests.h"
#include "sync_view.h"

namespace ResetTests {
inline std::string packet(const char *observed, const char *reset) {
    std::string result = R"({"type":"codex.quota","schemaVersion":1,"source":"computer","updatedAt":")";
    result += observed;
    result += R"(","data":{"fiveHour":{"remainingPercent":37)";
    if (reset) result += std::string(",\"resetAt\":") + reset;
    return result + R"(},"weekly":{"remainingPercent":62,"resetAt":null}}})";
}
inline void run() {
    using namespace Sync;
    const char *observed = "2026-12-02T15:59:30Z";
    const int64_t at = timestampMs(observed);
    const auto quota = packet(observed, "\"2026-12-02T16:01:31Z\"");
    Receiver receiver;
    ProductData ui;
    Projection view;
    auto receive = [&](const std::string &raw, int64_t now) {
        return receiver.accept(raw.data(), raw.size(), Quota, Origin::Bridge, now, true);
    };
    assert(!strcmp(receive(quota, at), "OK"));
    view.update(ui, receiver, at);
    assert(ui.nextReset.localMinute == 1 && ui.nextReset.remainingMinutes == 3 && !ui.nextReset.cached);
    const auto rev = ui.revision[int(Page::Overview)];
    view.updateReset(ui, receiver, at + 999);
    assert(ui.revision[int(Page::Overview)] == rev);
    view.updateReset(ui, receiver, at + 1000);
    assert(ui.nextReset.remainingMinutes == 2 && ui.revision[int(Page::Overview)] == rev + 1);
    view.updateReset(ui, receiver, at + 120999);
    assert(ui.nextReset.remainingMinutes == 1);
    view.updateReset(ui, receiver, at + 121000);
    assert(ui.nextReset.remainingMinutes == 0 && ui.usage.fiveHour == 37);
    view.update(ui, receiver, at + 122000);
    assert(ui.nextReset.remainingMinutes == 0 && ui.usage.fiveHour == 37);
    // Returning to the page or correcting the RTC recalculates from the instant.
    view.updateReset(ui, receiver, at + 30000);
    assert(ui.nextReset.remainingMinutes == 2);
    for (auto clock : {UnknownTime, at - 121000, at + 600000}) {
        view.updateReset(ui, receiver, clock);
        assert(ui.nextReset.localMinute == -1 && ui.nextReset.remainingMinutes == -1);
    }
    const auto replacement = packet("2026-12-02T16:02:00Z", "\"2026-12-02T21:02:00Z\"");
    for (bool compressed : {false, true}) {
        const auto file = std::string(std::getenv("NIVEA_CACHE_TEST_DIR")) + "/reset-cache";
        CacheTests::save(file, quota, compressed);
        Receiver boot;
        assert(CacheTests::load(file, compressed, boot, 7, at + 60000));
        view.update(ui, boot, at + 60000);
        assert(ui.nextReset.cached && ui.nextReset.remainingMinutes == 2);
        view.updateReset(ui, boot, at + 600000);
        assert(ui.nextReset.localMinute == -1);
        assert(!strcmp(boot.accept(replacement.data(), replacement.size(), Quota, Origin::Bridge,
                                  at + 150000, true), "OK"));
        view.update(ui, boot, at + 150000);
        assert(!ui.nextReset.cached && ui.nextReset.localMinute == 302 && ui.nextReset.remainingMinutes == 300);
        assert(std::remove(file.c_str()) == 0);
    }
    receiver.entries[Quota].sourceStale = true;
    view.updateReset(ui, receiver, at);
    assert(ui.nextReset.localMinute == -1);
    auto invalid = packet("2026-12-02T16:02:00Z", "\"2026-02-30T00:00:00Z\"");
    assert(!strcmp(receive(invalid, at + 150000), "SCHEMA"));
    assert(receiver.entries[Quota].at == at);
    for (auto reset : {static_cast<const char *>(nullptr), "null"}) {
        Receiver legacy;
        const auto raw = packet(observed, reset);
        assert(!strcmp(legacy.accept(raw.data(), raw.size(), Quota, Origin::Bridge, at, true), "OK"));
        view.update(ui, legacy, at);
        assert(ui.nextReset.localMinute == -1 && ui.usage.fiveHour == 37);
    }
    // The packet determines the active window, independent of plan names.
    Receiver shared;
    assert(!strcmp(shared.accept(quota.data(), quota.size(), Quota, Origin::Bridge, at, true), "OK"));
    view.update(ui, shared, at);
    assert(ui.nextReset.remainingMinutes == 3);
    const std::string weekly = R"({"type":"codex.quota","schemaVersion":1,"source":"computer",)"
        R"("updatedAt":"2026-12-02T16:00:00Z","data":{"fiveHour":{"remainingPercent":null,"resetAt":null},)"
        R"("weekly":{"remainingPercent":82,"resetAt":"2026-12-08T16:00:00Z"}}})";
    assert(!strcmp(shared.accept(weekly.data(), weekly.size(), Quota, Origin::Bridge, at + 30000, true), "OK"));
    view.update(ui, shared, at + 30000);
    assert(ui.usage.weekly == 82 && ui.usage.fiveHour < 0 && ui.nextReset.weeklyOnly);
    assert(ui.nextReset.localMinute == 0 && ui.nextReset.localDay == civil("2026-12-09") &&
           ui.nextReset.remainingMinutes == 6 * 1440);
    assert(!strcmp(shared.accept(replacement.data(), replacement.size(), Quota, Origin::Bridge,
                                 at + 150000, true), "OK"));
    view.update(ui, shared, at + 150000);
    assert(!ui.nextReset.weeklyOnly && ui.nextReset.remainingMinutes == 300);
    std::puts("PASS dual window -> weekly only -> dual window, no invented reset.");
    std::puts("PASS next reset: UTC+8 midnight, minute ceiling, due without refill, RTC corrections, "
              "unchanged minute, stale/invalid, missing/null, NVS/SPIFFS host reboot and live replacement.");
}
} // namespace ResetTests
