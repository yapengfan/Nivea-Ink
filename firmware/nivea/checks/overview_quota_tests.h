#pragma once

// Use the normal V1 receiver, projection and 4-bit renderer, with no live account.
inline void overviewQuotaTests(const char *folder) {
    using namespace Sync;
    Receiver receiver;
    Projection view;
    ProductData ui;
    ui.art = &localArt();
    Navigation nav;
    const Message message{"Finished", "completed", "Codex task finished"};
    const auto now = timestampMs("2026-12-02T05:16:00Z");
    auto apply = [&](const char *observed, const char *five, const char *shortReset, const char *week,
                     const char *weekReset, bool online = true) {
        const std::string wire = std::string(R"({"type":"codex.quota","schemaVersion":1,"source":"computer","updatedAt":")") +
            observed + R"(","data":{"fiveHour":{"remainingPercent":)" + five + R"(,"resetAt":)" + shortReset +
            R"(},"weekly":{"remainingPercent":)" + week + R"(,"resetAt":)" + weekReset + "}}}";
        const auto at = timestampMs(observed);
        assert(!strcmp(receiver.accept(wire.data(), wire.size(), Quota, Origin::Bridge, at, online), "OK"));
        view.update(ui, receiver, at);
        // The other columns match the accepted Overview fixture.
        ui.messages = &message;
        ui.messageCount = 1;
        ui.localTodayTokens = 12200000;
        ui.usage.yesterday = 0;
        ui.usage.sevenDays = 496900000;
        ui.usage.lifetime = 1400000000;
        const int64_t amounts[] = {0, 42000000, 72000000, 87000000, 171000000, 124900000, 0};
        const char *dates[] = {"2026-11-25", "2026-11-26", "2026-11-27", "2026-11-28",
                               "2026-11-29", "2026-11-30", "2026-12-01"};
        for (int i = 0; i < 7; ++i)
            ui.usage.daily[i] = {dates[i], amounts[i]};
    };
    auto render = [&](const char *name) {
        std::vector<uint8_t> image(Canvas::FrameBytes, 255);
        Canvas c(image.data());
        drawPage(c, nav, ui);
        if (name) saveFrame(std::string(folder) + "/" + name + ".pgm", image.data());
        return image;
    };
    const auto &reset = ui.nextReset;
    const char *weekAt = R"("2026-12-08T17:35:00Z")";
    const char *shortAt = R"("2026-12-02T07:37:00Z")";
    apply("2026-12-02T05:16:00Z", "75", shortAt, "17", weekAt);
    assert(!reset.weeklyOnly && reset.localMinute == 937 && reset.remainingMinutes == 141);
    const auto dual = render("dual");
    apply("2026-12-02T05:16:01Z", "null", "null", "82", weekAt);
    assert(reset.weeklyOnly && ui.usage.fiveHour < 0 && ui.usage.weekly == 82);
    assert(reset.localDay == civil("2026-12-09") && reset.localMinute == 95 &&
           reset.remainingMinutes == 6 * 1440 + 12 * 60 + 19);
    auto weekly = render("weekly");
    assert(dual != weekly);
    const Box quota{32, 140, 208, 222};
    for (int y = 0; y < Canvas::Height; ++y)
        for (int x = 0; x < Canvas::Width; x += 2)
            if (!quota.contains(x, y) && !ResetBox.contains(x, y)) {
                const auto i = (y * Canvas::Width + x) / 2;
                assert(dual[i] == weekly[i]);
            }
    std::puts("PASS dual -> weekly; UTC+8 date rollover; no change outside quota and reset");

    const auto revision = ui.revision[int(Page::Overview)];
    assert(!view.updateReset(ui, receiver, now + 59999));
    assert(view.updateReset(ui, receiver, now + 60000) && reset.remainingMinutes == 6 * 1440 + 12 * 60 + 18);
    assert(ui.revision[int(Page::Overview)] == revision + 1);
    const auto before = weekly;
    Canvas partial(weekly.data());
    drawResetUpdate(partial, ui);
    assert(weekly == render("next-minute"));
    LocalRefresh::Plan plan;
    LocalRefresh::compare(plan, before.data(), weekly.data(), true, LocalRefresh::MaxPartialPixels, ResetBox);
    assert(plan.mode == LocalRefresh::Mode::Partial);
    apply("2026-12-02T05:17:00Z", "null", "null", "82", weekAt);
    const auto stamped = render(nullptr);
    LocalRefresh::compare(plan, weekly.data(), stamped.data(), true, LocalRefresh::MaxPartialPixels);
    assert(plan.mode == LocalRefresh::Mode::Partial);
    std::puts("PASS weekly countdown and sample stamp independently qualify for monochrome refresh");
    auto tick = [&](int64_t at, int expected, const char *name) {
        auto image = render(nullptr);
        assert(view.updateReset(ui, receiver, at) && reset.remainingMinutes == expected);
        Canvas canvas(image.data());
        drawResetUpdate(canvas, ui);
        assert(image == render(name));
    };
    apply("2026-12-07T17:35:00Z", "null", "null", "100", weekAt);
    assert(reset.weeklyOnly && reset.remainingMinutes == 1440);
    render("full");
    tick(timestampMs("2026-12-07T17:36:00Z"), 1439, "under-day");
    apply("2026-12-08T17:34:59Z", "null", "null", "0", weekAt);
    assert(reset.weeklyOnly && ui.usage.weekly == 0 && reset.remainingMinutes == 1);
    tick(timestampMs("2026-12-08T17:35:00Z"), 0, "due");
    assert(ui.usage.weekly == 0);
    std::puts("PASS minute boundary, 24h -> 23h59, due without refill; partial equals full");

    apply("2026-12-08T17:36:00Z", "null", "null", "42", "null");
    assert(reset.weeklyOnly && reset.localMinute == -1 && reset.remainingMinutes == -1);
    render("missing-reset");
    apply("2026-12-31T15:59:00Z", "null", "null", "37", R"("2027-01-01T00:02:00+08:00")", false);
    assert(reset.weeklyOnly && reset.cached && reset.localDay == civil("2027-01-01") &&
           reset.localMinute == 2 && reset.remainingMinutes == 3);
    render("cached");
    for (auto at : {UnknownTime, receiver.entries[Quota].at - 121000, receiver.entries[Quota].at + 600000}) {
        view.update(ui, receiver, at);
        assert(reset.weeklyOnly && reset.localMinute == -1 && reset.remainingMinutes == -1);
    }
    assert(!strcmp(ui.quotaQuality, "stale"));
    render("stale");
    std::puts("PASS absent weekly reset, cached New Year, invalid RTC, future and stale sample");

    apply("2027-01-01T02:00:00Z", "0", "null", "60", R"("2027-01-03T16:00:00Z")");
    assert(!reset.weeklyOnly && ui.usage.fiveHour == 0 && reset.remainingMinutes == -1);
    render("five-zero");
    apply("2027-01-01T02:00:10Z", "null", R"("2027-01-01T02:05:00Z")", "60", weekAt);
    assert(!reset.weeklyOnly && reset.remainingMinutes == 5);
    apply("2027-01-01T02:01:00Z", "null", "null", "null", "null");
    assert(!reset.weeklyOnly && reset.localMinute == -1);
    apply("2027-01-01T02:02:00Z", "49", R"("2027-01-01T03:02:00Z")", "62", "null");
    assert(!reset.weeklyOnly && reset.remainingMinutes == 60 && reset.localMinute == 662);
    std::puts("PASS weekly -> explicit five-hour zero; no cross-window borrowing; no data -> dual");
}
