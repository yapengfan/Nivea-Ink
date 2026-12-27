#include "clock_format.h"
#include "pages.h"
#include "local_refresh.h"
#include "layout.h"
#include "firmware_version.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
using namespace Layout;
const char *const titles[] = {
    u8"工作概览", u8"Codex 消息", u8"音乐详情", u8"GitHub 仓库", u8"今日", u8"万年历",
    u8"专注", u8"新闻", u8"设备状态", u8"连接管理", u8"硬件管理", u8"显示设置", u8"系统维护"
};
static_assert(sizeof(titles) / sizeof(*titles) == int(Page::Count), "Missing page title");
const char *sectionName(Section section) {
    switch (section) {
    case Section::Work: return "WORK";
    case Section::Life: return "LIFE";
    case Section::System: return "SYSTEM";
    }
    return "";
}
Text orText(Text text, Text fallback) { return text ? text : fallback; }

TextStyle type(int size, bool bold = false, Align align = Align::Left) {
    TextStyle style;
    style.size = size;
    style.lineHeight = size + 6;
    style.bold = bold;
    style.align = align;
    style.ellipsize = true;
    return style;
}
TextStyle uiType(int size, bool bold = false, Align align = Align::Left) {
    auto style = type(size, bold, align);
    style.face = &OpenSansUiFont;
    return style;
}
void heading(Canvas &c, Box box, Text text, int size = 23) {
    c.text(box, text, uiType(size));
}
void uiLabel(Canvas &c, Box box, Text text, Align align = Align::Left) {
    auto style = uiType(16, true, align);
    style.ink = 3;
    c.text(box, text, style);
}
void uiNumber(Canvas &c, Box box, Text text, int size, Align align = Align::Left) {
    auto style = uiType(size, false, align);
    style.tabular = true;
    c.text(box, text, style);
}
void label(Canvas &c, Box b, Text str, Align align = Align::Left) {
    auto style = type(16, true, align);
    style.ink = 4;
    c.text(b, str, style);
}
void value(Canvas &c, Box b, Text str, int size = 23, bool tabular = false,
           Align align = Align::Left) {
    auto style = type(size, false, align);
    style.tabular = tabular;
    c.text(b, str, style);
}
constexpr uint8_t DividerInk = 7;
void rule(Canvas &c, Box b) { c.fill({b.x, b.y, b.w, 1}, DividerInk); }
// Major divisions span the grid. Hairlines within a section stay lighter.
void hairline(Canvas &c, int y, int column = 0, int columns = 8) {
    c.fill(span(column, columns, y, 1), 11);
}
void backLink(Canvas &c, Text text) {
    const int x = back.x + 32, y = back.y + back.h / 2;
    c.fill({x, y - 1, 30, 2}, 0);
    for (int i = 0; i < 2; ++i) {
        c.line(x + i, y - 1, x + i + 9, y - 10);
        c.line(x + i, y, x + i + 9, y + 9);
    }
    c.text({x + 46, y - 11, back.w - 80, 28}, text, uiType(21));
    c.fill({back.x, back.y + back.h - 1, back.w, 1}, DividerInk);
}
constexpr int FocusActionsY = 402;
constexpr Box FocusPrimary = span(0, 2, FocusActionsY, 58);
constexpr Box FocusSecondary = span(2, 2, FocusActionsY, 58);
constexpr Box FocusPresets[] = {
    span(0, 1, 317, 58), span(1, 1, 317, 58), span(2, 1, 317, 58), span(3, 1, 317, 58)
};

Focus::Command primary(const Focus::View &view) {
    using Focus::Command;
    switch (view.mode) {
    case Focus::Mode::Ready: return Command::Start;
    case Focus::Mode::Running: return Command::Pause;
    case Focus::Mode::Paused: case Focus::Mode::Recovery: return Command::Resume;
    case Focus::Mode::Done: return Command::Confirm;
    }
    return Command::None;
}

const char *focusLabel(Focus::Command command) {
    using Focus::Command;
    switch (command) {
    case Command::Start: return u8"开始 / START";
    case Command::Pause: return u8"暂停 / PAUSE";
    case Command::Resume: return u8"继续 / RESUME";
    case Command::Confirm: return u8"确认 / CONFIRM";
    case Command::End: return u8"提前结束 / END";
    case Command::Skip: return u8"跳过休息 / SKIP";
    default: return "";
    }
}

Focus::Command secondary(const Focus::View &view) {
    using Focus::Command;
    if (view.mode == Focus::Mode::Done)
        return Command::None;
    if (view.phase != Focus::Phase::Work)
        return Command::Skip;
    return view.mode != Focus::Mode::Ready ? Command::End : Command::None;
}

void focusCaption(Canvas &c, Box box, Text text, Align align = Align::Left, int tracking = 0) {
    auto style = uiType(15, false, align);
    style.ink = 6;
    style.spacing = tracking;
    c.text(box, text, style);
}
void focusRing(Canvas &c, const Focus::View &view) {
    constexpr int cx = 476, cy = 248, outer = 83, track = 79, inner = 77;
    const unsigned total = Focus::phaseMinutes(view.phase, view.preset);
    const unsigned elapsed = view.mode == Focus::Mode::Ready ? 0 :
        total - std::min(total, view.minutes);
    constexpr double turn = 6.283185307179586;
    const double angle = total ? turn * elapsed / total : 0;
    const int ex = int(std::lround(std::sin(angle) * 1024));
    const int ey = int(std::lround(-std::cos(angle) * 1024));
    for (int y = -outer; y <= outer; ++y)
        for (int x = -outer; x <= outer; ++x) {
            const int distance = x*x + y*y;
            if (distance < inner*inner || distance > outer*outer)
                continue;
            const bool clockwise = x * ey - y * ex >= 0;
            const bool filled = elapsed && (elapsed == total ||
                (elapsed * 2 <= total ? x >= 0 && clockwise : x >= 0 || clockwise));
            if (distance < track*track)
                c.pixel(cx + x, cy + y, 12); // Static gray reference track.
            else if (filled)
                c.pixel(cx + x, cy + y, 0);
        }
    const char *en = "READY", *zh = u8"待开始";
    switch (view.mode) {
    case Focus::Mode::Ready:
        if (view.phase != Focus::Phase::Work) {
            en = "REST";
            zh = view.phase == Focus::Phase::LongRest ? u8"长休待开始" : u8"短休待开始";
        }
        break;
    case Focus::Mode::Running:
        en = view.phase == Focus::Phase::Work ? "FOCUS" : "REST";
        zh = view.phase == Focus::Phase::Work ? u8"专注中" : u8"休息中";
        break;
    case Focus::Mode::Paused: en = "PAUSED"; zh = u8"已暂停"; break;
    case Focus::Mode::Done: en = view.completed ? "DONE" : "ENDED"; zh = u8"等待确认"; break;
    case Focus::Mode::Recovery: en = "RECOVERY"; zh = u8"计时中断"; break;
    }
    auto state = uiType(18, true, Align::Center);
    state.spacing = 1;
    c.text({cx - 67, cy - 22, 134, 28}, en, state);
    auto detail = type(15, false, Align::Center);
    detail.ink = 6;
    c.text({cx - 67, cy + 8, 134, 24}, zh, detail);
}
void focusButton(Canvas &c, Box box, Focus::Command command, bool prominent) {
    if (prominent)
        c.fill(box, 1);
    else
        c.border(box, 6);
    auto style = uiType(20, prominent, Align::Center);
    style.ink = prominent ? 15 : 1;
    c.text({box.x + 5, box.y + 16, box.w - 10, 32}, focusLabel(command), style);
}
void focusPage(Canvas &c, const Focus::View &view) {
    const char *sessions[] = {u8"FOCUS SESSION / 专注", u8"SHORT REST / 短休", u8"LONG REST / 长休"};
    focusCaption(c, {32, 149, 335, 24}, sessions[unsigned(view.phase)], Align::Left, 1);
    char reading[24];
    std::snprintf(reading, sizeof reading, "%02u", view.minutes);
    auto timer = uiType(166);
    timer.face = &FocusNumbers166;
    timer.tabular = true;
    constexpr Box timerBox{32, 174, 207, 149};
    c.text(timerBox, reading, timer);
    LocalRefresh::monochrome(c, timerBox);
    focusCaption(c, {249, 280, 69, 25}, "MIN", Align::Left, 2);
    focusRing(c, view);

    if (view.phase == Focus::Phase::Work && view.mode == Focus::Mode::Ready) {
        const unsigned minutes[] = {25, 45, 60, 90};
        for (unsigned i = 0; i < 4; ++i) {
            const Box box = FocusPresets[i];
            const bool active = view.preset == minutes[i];
            std::snprintf(reading, sizeof reading, "%u", minutes[i]);
            auto style = uiType(23, active, Align::Center);
            style.ink = active ? 1 : 6;
            c.text({box.x, box.y + 18, box.w, 30}, reading, style);
            if (active)
                c.fill({box.x + box.w / 2 - 19, box.y + 46, 38, 2}, 1);
        }
    } else if (view.mode == Focus::Mode::Recovery) {
        value(c, {32, 349, 590, 29}, u8"时间无法确认，可继续或结束", 20);
    }
    constexpr int statsX = 690;
    focusCaption(c, {statsX, 149, 238, 24}, u8"TODAY / 今日", Align::Left, 2);
    focusCaption(c, {statsX, 184, 238, 24}, u8"累计专注");
    std::snprintf(reading, sizeof reading, "%u", view.todayMinutes);
    auto total = uiType(56);
    total.face = &TodayNumbers56;
    total.tabular = true;
    constexpr Box totalBox{statsX, 202, 155, 67};
    c.text(totalBox, view.dated ? reading : "—", total);
    LocalRefresh::monochrome(c, totalBox);
    if (view.dated)
        focusCaption(c, {850, 240, 60, 23}, "MIN");
    c.fill({statsX, 281, 238, 1}, 10);
    focusCaption(c, {statsX, 294, 238, 24}, u8"完成轮数");
    std::snprintf(reading, sizeof reading, "%02u", view.rounds);
    uiNumber(c, {statsX, 317, 91, 45}, view.dated ? reading : "—", 34);
    for (unsigned i = 0; view.dated && i < 4; ++i) {
        const int cx = 802 + 30 * int(i);
        for (int y = -8; y <= 8; ++y)
            for (int x = -8; x <= 8; ++x) {
                const int distance = x*x + y*y;
                if (distance <= 64 && (i < view.rounds || distance > 43))
                    c.pixel(cx + x, 338 + y, i < view.rounds ? 1 : 6);
            }
    }
    c.fill({32, 388, 896, 1}, 10);
    if (view.storageError)
        label(c, {statsX, 405, 238, 24}, u8"无法保存专注状态");
    if (!view.dated)
        label(c, {statsX, 431, 238, 24}, u8"时钟不可用");
    focusButton(c, FocusPrimary, primary(view), true);
    if (secondary(view) != Focus::Command::None)
        focusButton(c, FocusSecondary, secondary(view), false);
}
void artPanel(Canvas &c, Box b, const ImageView *asset) {
    if (!asset || asset->width <= 0 || asset->height <= 0) {
        label(c, b, u8"暂无立绘");
        return;
    }
    int w = b.w, h = w * asset->height / asset->width;
    if (h > b.h) {
        h = b.h;
        w = h * asset->width / asset->height;
    }
    c.image({b.x + (b.w - w) / 2, b.y + (b.h - h) / 2, w, h}, *asset,
             {0, 0, asset->width, asset->height});
}
void formatMetric(char (&text)[22], int64_t count) {
    std::snprintf(text, sizeof text, "%s", "—");
    if (count >= 0) {
        if (count < 1000000)
            std::snprintf(text, sizeof text, "%lld", (long long)count);
        else if (count < 1000000000)
            std::snprintf(text, sizeof text, "%.1fM", double(count) / 1000000);
        else
            std::snprintf(text, sizeof text, "%.1fB", double(count) / 1000000000);
    }
}
void overviewCaption(Canvas &c, Box box, Text text, Align align = Align::Left) {
    auto style = uiType(15, false, align);
    style.ink = 6;
    c.text(box, text, style);
}
// Keep an exceptional condition next to the label it qualifies.
void annotatedCaption(Canvas &c, Box box, const char *name, const char *notice) {
    if (!notice) return overviewCaption(c, box, name);
    char label[64];
    std::snprintf(label, sizeof label, u8"%s · %s", name, notice);
    overviewCaption(c, box, label);
}
TextStyle overviewNumbers(const Typeface &face) {
    auto style = uiType(face.em);
    style.face = &face;
    style.tabular = true;
    return style;
}
void overviewMetric(Canvas &c, int x, int y, const char *name, int64_t count) {
    char text[22];
    formatMetric(text, count);
    overviewCaption(c, {x, y, 153, 21}, name);
    c.text({x, y + 21, 153, 32}, text, overviewNumbers(OverviewNumbers29));
}
void percentage(Canvas &c, Box b, double remaining, bool primary) {
    char reading[12] = "—";
    if (remaining >= 0 && remaining <= 100)
        std::snprintf(reading, sizeof reading, "%.1f%%", remaining);
    auto style = overviewNumbers(primary ? OverviewNumbers70 : OverviewNumbers37);
    if (primary && c.measure(reading, style) > b.w)
        style = overviewNumbers(OverviewNumbers60);
    c.text(b, reading, style);
}
void chart(Canvas &c, Box b, const Usage &usage) {
    overviewCaption(c, b, u8"每日用量 / 7 日");
    int64_t peak = -1;
    for (const auto &entry : usage.daily)
        peak = std::max(peak, entry.tokens);
    if (peak < 0) {
        value(c, {b.x, b.y + 28, b.w, 23}, u8"暂无用量记录", 17);
        return;
    }
    const int baseline = b.y + b.h - 20, pitch = b.w / 7;
    c.fill({b.x, baseline, b.w, 1}, 10);
    for (int i = 0; i < 7; ++i) {
        const auto &entry = usage.daily[i];
        const int x = b.x + i * pitch;
        const int h = entry.tokens > 0
            ? std::max(1, int(double(entry.tokens) / double(peak) * (b.h - 44))) : 0;
        if (h > 0)
            c.fill({x + (pitch - 22) / 2, baseline - h, 22, h}, i == 6 ? 0 : 4);
        Text date = entry.date && std::strlen(entry.date) == 10 ? Text(entry.date + 8, 2) : Text();
        value(c, {x, baseline + 5, pitch, 17}, date ? date : Text("—"),
              13, true, Align::Center);
    }
}
void resetPanel(Canvas &c, Box b, const ResetReading &reset) {
    const int split = 144;
    overviewCaption(c, {b.x, b.y, split, 21}, reset.weeklyOnly ? "WEEKLY RESET" : "NEXT RESET");
    overviewCaption(c, {b.x + split, b.y, b.w - split, 21}, "RESETS IN");
    char local[12] = "--:--", remaining[32] = "--";
    if (reset.localMinute >= 0) {
        std::snprintf(local, sizeof local, "%02d:%02d", reset.localMinute / 60, reset.localMinute % 60);
        if (reset.remainingMinutes == 0)
            std::snprintf(remaining, sizeof remaining, "RESET DUE");
        else if (reset.weeklyOnly && reset.remainingMinutes >= 1440)
            std::snprintf(remaining, sizeof remaining, "%lldD %02lldH %02lldM",
                          (long long)(reset.remainingMinutes / 1440),
                          (long long)(reset.remainingMinutes / 60 % 24), (long long)(reset.remainingMinutes % 60));
        else
            std::snprintf(remaining, sizeof remaining, "%02lldH %02lldM",
                          (long long)(reset.remainingMinutes / 60), (long long)(reset.remainingMinutes % 60));
    }
    uiNumber(c, {b.x, b.y + 22, split, 32}, local, 26);
    const int size = reset.weeklyOnly && reset.remainingMinutes >= 1440 ? 20 : 22;
    uiNumber(c, {b.x + split, b.y + 22, b.w - split, 32}, remaining, size);
    const char *status = reset.localMinute < 0 ? "UNAVAILABLE" : reset.cached ? "UTC+8 / CACHED" : "UTC+8";
    char date[24];
    Gregorian::Date day{};
    if (reset.weeklyOnly && reset.localMinute >= 0 && Gregorian::fromDayNumber(reset.localDay, day)) {
        std::snprintf(date, sizeof date, "%02d-%02d  UTC+8", day.month, day.day);
        status = date; // Cached and stale readings stay labelled beside the sample time.
    }
    overviewCaption(c, {b.x, b.y + 53, split, 20}, status);
    if (reset.remainingMinutes == 0)
        overviewCaption(c, {b.x + split, b.y + 53, b.w - split, 20}, "AWAITING SYNC");
}
void overview(Canvas &c, const ProductData &d) {
    const auto &u = d.usage;
    constexpr int usageX = 300, usageRight = 470;
    const bool weekly = d.nextReset.weeklyOnly;
    if (weekly) {
        overviewCaption(c, {32, 141, 205, 23}, u8"每周额度剩余");
        percentage(c, {32, 179, 205, 70}, u.weekly, true);
    } else {
        overviewCaption(c, {32, 141, 205, 23}, u8"5 小时额度剩余");
        percentage(c, {32, 166, 205, 70}, u.fiveHour, true);
        overviewCaption(c, {32, 249, 205, 23}, u8"每周额度剩余");
        percentage(c, {32, 271, 205, 41}, u.weekly, false);
    }
    const int stampY = weekly ? 298 : 341;
    if (u.weekly >= 0 && u.weekly <= 100) {
        const Box bar{32, stampY - 15, 205, 5};
        c.fill(bar, 12);
        c.fill({bar.x, bar.y, int(bar.w * u.weekly / 100), bar.h}, 3);
    }
    if (d.quotaStamp) {
        const auto *source = d.quotaQuality && !std::strcmp(d.quotaQuality, "cache") ? u8"缓存" :
            d.quotaQuality && !std::strcmp(d.quotaQuality, "stale") ? u8"已过期" : u8"更新";
        overviewCaption(c, {32, stampY, 63, 20}, source);
        uiNumber(c, {102, stampY, 135, 20}, d.quotaStamp, 16);
    }
    c.text({usageX, 140, 240, 24}, u8"CODEX 用量 / TOKEN", uiType(18, true));
    if (d.notices.usage)
        overviewCaption(c, {usageX + 212, 141, 108, 21}, d.notices.usage);
    overviewMetric(c, usageX, 174, u8"昨日", u.yesterday);
    const bool local = u.today < 0 && d.localTodayTokens >= 0;
    overviewMetric(c, usageRight, 174, local ? u8"今日 · 本机 / UTC" : u8"今日 / UTC",
           local ? d.localTodayTokens : u.today);
    overviewMetric(c, usageX, 235, u8"近 7 日", u.sevenDays);
    overviewMetric(c, usageRight, 235, u8"累计用量", u.lifetime);
    chart(c, {usageX, 298, 323, 91}, u);
    drawOverviewPortrait(c, d);
    c.fill({32, 403, 896, 1}, 10);
    drawResetUpdate(c, d);
    LocalRefresh::monochrome(c, {96, stampY, 144, 20});
    annotatedCaption(c, {32, 413, 342, 21}, u8"最新 Codex 消息", d.notices.feed);
    value(c, {32, 436, 342, 34},
          d.messageCount ? d.messages[0].summary : Text(u8"暂无消息"), 20);
    const auto *playback = d.music.playback ? d.music.playback : "";
    const auto *songLabel = d.notices.music ? u8"音乐" :
        !std::strcmp(playback, "playing") ? u8"正在播放" :
        !std::strcmp(playback, "paused") ? u8"已暂停" : u8"音乐";
    annotatedCaption(c, {391, 413, 248, 21}, songLabel, d.notices.music);
    heading(c, {391, 436, 248, 34}, orText(d.music.title, u8"暂无播放"), 20);
}
constexpr Box DetailBody = span(0, 8, Top + 108, Bottom - Top - 108);
TextStyle detailStyle() {
    auto style = type(23);
    style.lineHeight = 30;
    style.wrap = true;
    style.ellipsize = false;
    return style;
}
// Keep the metadata rail aligned between Feed, repositories and the bulletin.
void eventTime(Canvas &c, Box b, Text stamp) {
    char raw[30]{}, time[16];
    if (stamp.size < sizeof raw)
        std::memcpy(raw, stamp.data, stamp.size);
    Sync::beijingTime(raw, time);
    auto style = uiType(16);
    style.tabular = true;
    style.ink = 5;
    c.text(b, time, style);
}
void story(Canvas &c, Box column, Text title, Text summary) {
    // Keep one complete line for the title and one for the excerpt. Text
    // carries the language and the byte limit through ellipsis and fallback.
    auto headline = uiType(22, true);
    auto excerpt = type(17);
    excerpt.ink = 4;
    c.text({column.x, column.y + 6, column.w, 28}, title, headline);
    c.text({column.x, column.y + 35, column.w, 24}, summary, excerpt);
}
void detailTitle(Canvas &c, Text title) {
    const auto box = span(0, 6, Top + 28, 55);
    auto style = uiType(28);
    if (c.measure(title, style) > box.w) {
        style = uiType(22, true);
        style.wrap = true;
        style.lineHeight = 27;
    }
    c.text(box, title, style);
}
void feed(Canvas &c, const Navigation &n, const ProductData &d) {
    if (d.messages && n.detail >= 0 && n.detail < d.messageCount) {
        const auto &m = d.messages[n.detail];
        uiLabel(c, span(0, 2, Top + 1, 24), m.status);
        eventTime(c, span(2, 2, Top + 1, 24), m.occurredAt);
        backLink(c, u8"返回列表");
        detailTitle(c, m.task);
        hairline(c, Top + 87);
        c.text(DetailBody, orText(m.detail, m.summary), detailStyle(), n.scroll);
        return;
    }
    overviewCaption(c, span(0, 2, Top + 7, 22), "CURRENT TASK");
    uiLabel(c, span(0, 2, Top + 32, 25), u8"当前任务");
    heading(c, span(2, 6, Top + 13, 42), orText(d.currentTask, u8"暂无任务"), 28);
    rule(c, span(0, 8, ListY, 1));
    if (!d.messages || !d.messageCount) {
        heading(c, span(2, 6, ListY + 54, 42), u8"暂无 Codex 消息", 28);
        return;
    }
    for (int i = 0; i < VisibleMessages && i + n.scroll < d.messageCount; ++i) {
        const auto &m = d.messages[i + n.scroll];
        const int y = ListY + i * ListRow;
        if (i) hairline(c, y, 2, 6);
        c.text(span(0, 2, y + 9, 25), m.status, uiType(18, true));
        eventTime(c, span(0, 2, y + 36, 23), m.occurredAt);
        story(c, span(2, 6, y, ListRow), m.task, m.summary);
    }
}
void vinyl(Canvas &c) {
    constexpr int cx = 194, cy = 307, radius = 151;
    for (int y = -radius; y <= radius; ++y) {
        int groove = 60;
        for (int x = 0; x <= radius; ++x) {
            const int distance = x * x + y * y;
            if (distance > radius * radius)
                break;
            uint8_t ink = 2;
            if (distance <= 56 * 56) {
                ink = distance <= 5 * 5 ? 2 : distance <= 53 * 53 ? 13 : 10;
            } else if (distance < 148 * 148 && distance >= 59 * 59) {
                while (distance >= (groove + 4) * (groove + 4))
                    groove += 4;
                ink = distance >= groove * groove && distance < (groove + 1) * (groove + 1) ? 5 : 2;
            }
            c.pixel(cx + x, cy + y, ink);
            if (x)
                c.pixel(cx - x, cy + y, ink);
        }
    }
    auto imprint = uiType(12, false, Align::Center);
    imprint.ink = 3;
    imprint.spacing = 2;
    c.text({cx - 48, cy - 28, 96, 19}, "NIVEA", imprint);
}
Text musicSource(Text source) {
    if (source.size > 4) {
        const char *end = source.data + source.size;
        if (end[-4] == '.' && (end[-3] == 'e' || end[-3] == 'E') &&
            (end[-2] == 'x' || end[-2] == 'X') && (end[-1] == 'e' || end[-1] == 'E'))
            source.size -= 4;
    }
    if (source.size == 7 && std::equal(source.data, source.data + source.size, "spotify",
        [](char actual, char lower) { return actual == lower || actual == lower - 'a' + 'A'; }))
        return "Spotify";
    return orText(source, u8"未连接");
}
void music(Canvas &c, const Music &m) {
    vinyl(c);
    constexpr int x = 403, width = 525;
    overviewCaption(c, {x, 163, width, 24}, u8"当前曲目 / NOW PLAYING");
    c.fill({x, 197, 43, 2}, 3);
    const Text title = orText(m.title, u8"暂无音乐来源");
    auto titleStyle = uiType(46, true);
    titleStyle.lineHeight = 52;
    titleStyle.wrap = true;
    c.text({x, 216, width, 104}, title, titleStyle);
    const int titleLines = std::min(2, Canvas::lineCount(title, width, titleStyle));
    value(c, {x, 216 + titleLines * 52 + 4, width, 35},
          orText(m.artist, u8"暂无歌手信息"), 25);
    c.fill({x, 368, width, 1}, 10);
    overviewCaption(c, {x, 384, 258, 22}, u8"播放状态 / STATUS");
    overviewCaption(c, {720, 384, 208, 22}, u8"来源 / SOURCE");
    const char *state = m.playback ? m.playback : "";
    Text playback = *state ? Text(state) : Text(u8"未知");
    int textX = x;
    if (std::strcmp(state, "playing") == 0) {
        playback = "Playing";
        for (int i = 0; i < 11; ++i)
            c.line(x + i, 419 + i / 2, x + i, 430 - i / 2, 3);
        textX += 23;
    } else if (std::strcmp(state, "paused") == 0) {
        playback = "Paused";
        c.fill({x, 419, 3, 12}, 3);
        c.fill({x + 7, 419, 3, 12}, 3);
        textX += 23;
    } else if (std::strcmp(state, "stopped") == 0) {
        playback = "Stopped";
    }
    value(c, {textX, 412, 258 - (textX - x), 34}, playback, 22);
    value(c, {720, 412, 208, 34}, musicSource(m.source), 22);
}
void clockText(const RtcReading &r, char *out, size_t n) {
    if (r.valid)
        std::snprintf(out, n, "%02u:%02u", r.hour, r.minute);
    else
        std::snprintf(out, n, "--:--");
}
const char *weatherCondition(const char *code) {
    const char *codes[] = {"clear", "partly_cloudy", "cloudy", "rain", "showers",
                           "snow", "fog", "thunderstorm", "windy", "clear_night"};
    const char *names[] = {u8"晴 / CLEAR", u8"少云 / PARTLY CLOUDY", u8"阴 / CLOUDY",
                           u8"雨 / RAIN", u8"阵雨 / SHOWERS", u8"雪 / SNOW",
                           u8"雾 / FOG", u8"雷雨 / THUNDERSTORM", u8"大风 / WIND", u8"晴夜 / CLEAR NIGHT"};
    for (unsigned i = 0; code && i < sizeof codes / sizeof *codes; ++i)
        if (std::strcmp(code, codes[i]) == 0)
            return names[i];
    return u8"天气状况未知";
}

struct WeatherPoint { int x, y; };
void weatherIcon(Canvas &c, int x, int y, int size, const char *code) {
    const auto is = [&](const char *name) { return code && std::strcmp(code, name) == 0; };
    const auto line = [&](int ax, int ay, int bx, int by) {
        const int x1 = x + (ax * size + 50) / 100, y1 = y + (ay * size + 50) / 100;
        const int x2 = x + (bx * size + 50) / 100, y2 = y + (by * size + 50) / 100;
        const int thick = size >= 100 ? 3 : 2;
        for (int i = 0; i < thick; ++i) {
            const int offset = i - thick / 2;
            c.line(x1 + offset, y1, x2 + offset, y2, 3);
            c.line(x1, y1 + offset, x2, y2 + offset, 3);
        }
    };
    const auto path = [&](const WeatherPoint *points, size_t count) {
        for (size_t i = 1; i < count; ++i)
            line(points[i-1].x, points[i-1].y, points[i].x, points[i].y);
    };
    const auto sun = [&](int cx, int cy, int radius) {
        constexpr WeatherPoint circle[] = {{100,0},{92,38},{71,71},{38,92},{0,100},
            {-38,92},{-71,71},{-92,38},{-100,0},{-92,-38},{-71,-71},{-38,-92},{0,-100},
            {38,-92},{71,-71},{92,-38},{100,0}};
        for (int i = 0; i < 16; ++i) {
            const auto a = circle[i], b = circle[i+1];
            line(cx + a.x * radius / 100, cy + a.y * radius / 100,
                 cx + b.x * radius / 100, cy + b.y * radius / 100);
            if (i % 2 == 0 && (radius > 15 || i < 4 || i > 8))
                line(cx + a.x * (radius+5) / 100, cy + a.y * (radius+5) / 100,
                     cx + a.x * (radius+13) / 100, cy + a.y * (radius+13) / 100);
        }
    };
    if (is("clear")) {
        sun(50, 49, 23);
        return;
    }
    if (is("fog")) {
        line(17,30,72,30); line(10,43,88,43);
        line(24,57,94,57); line(13,70,68,70);
        return;
    }
    if (is("windy")) {
        constexpr WeatherPoint upper[] = {{12,35},{65,35},{75,31},{79,24},{77,18},{71,15},{65,18}};
        constexpr WeatherPoint middle[] = {{8,51},{81,51},{89,47},{93,40},{90,34},{84,32}};
        constexpr WeatherPoint lower[] = {{20,67},{62,67},{70,71},{73,78},{69,84},{62,86}};
        path(upper, sizeof upper / sizeof *upper);
        path(middle, sizeof middle / sizeof *middle);
        path(lower, sizeof lower / sizeof *lower);
        return;
    }
    if (is("clear_night")) {
        constexpr WeatherPoint moon[] = {{59,12},{45,13},{32,18},{22,28},{16,42},{15,56},
            {19,70},{29,82},{42,89},{57,91},{70,88},{82,81},{88,73},{74,72},{62,67},
            {53,58},{47,47},{45,35},{49,23},{59,12}};
        path(moon, sizeof moon / sizeof *moon);
        return;
    }
    const bool partly = is("partly_cloudy"), rain = is("rain") || is("showers");
    const bool snow = is("snow"), thunder = is("thunderstorm");
    if (!(partly || rain || snow || thunder || is("cloudy"))) {
        line(37,50,63,50);
        return;
    }
    if (partly)
        sun(30, 32, 13);
    constexpr WeatherPoint cloud[] = {{22,63},{16,61},{11,56},{9,49},{10,42},{14,36},
        {20,32},{26,31},{28,24},{33,18},{40,14},{48,13},{56,15},{63,20},{69,28},
        {76,27},{83,29},{89,34},{93,41},{95,49},{94,55},{90,60},{83,63},{22,63}};
    // Offsetting the cloud on partly cloudy days exposes the sun above it.
    if (partly) {
        WeatherPoint shifted[sizeof cloud / sizeof *cloud];
        for (size_t i = 0; i < sizeof cloud / sizeof *cloud; ++i)
            shifted[i] = {22 + cloud[i].x * 3 / 4, 22 + cloud[i].y * 3 / 4};
        const Box mask{ x + size * 30 / 100, y + size * 32 / 100, size * 23 / 100, size * 21 / 100 };
        c.fill(mask, 15);
        path(shifted, sizeof shifted / sizeof *shifted);
    } else {
        path(cloud, sizeof cloud / sizeof *cloud);
    }
    if (rain || snow) {
        for (int column = 0; column < 3; ++column) {
            const int px = 29 + column * 22, py = column == 1 ? 88 : 78;
            if (rain) {
                line(px + 3, py - 4, px - 3, py + 6);
            } else {
                line(px - 6, py, px + 6, py);
                line(px - 3, py - 5, px + 3, py + 5);
                line(px + 3, py - 5, px - 3, py + 5);
            }
        }
    } else if (thunder) {
        line(57,67,44,81); line(44,81,57,81); line(57,81,47,94);
    }
}

// Today formats the existing projection strings for display. Their producer
// and the protocol payload continue to serve the same fields.
void weatherReading(char (&out)[24], const char *text, const char *marker, const char *unit) {
    const char *start = text ? (marker[0] ? std::strstr(text, marker) : text) : nullptr;
    if (start) {
        start += std::strlen(marker);
        while (*start == ' ') ++start;
        size_t length = std::strspn(start, "+-0123456789.");
        if (length && std::strcspn(start, "0123456789") < length) {
            std::snprintf(out, sizeof out, "%.*s%s", int(std::min<size_t>(length, 12)), start, unit);
            return;
        }
    }
    std::snprintf(out, sizeof out, "%s", "—");
}
void todayNumber(Canvas &c, Box box, Text text) {
    auto style = overviewNumbers(TodayNumbers70);
    if (c.measure(text, style) > box.w)
        style = overviewNumbers(TodayNumbers56);
    c.text(box, text, style);
}
void today(Canvas &c, const Navigation &n, const ProductData &d) {
    const auto localDate = Services::localDate(d.rtc);
    overviewCaption(c, {32, 135, 268, 23}, u8"本地时间 / LOCAL TIME");
    if (localDate.year) {
        constexpr const char *weekdays[] = {u8"星期一 / MONDAY", u8"星期二 / TUESDAY",
            u8"星期三 / WEDNESDAY", u8"星期四 / THURSDAY", u8"星期五 / FRIDAY",
            u8"星期六 / SATURDAY", u8"星期日 / SUNDAY"};
        char date[16];
        std::snprintf(date, sizeof date, "%04d.%02d.%02d", localDate.year, localDate.month, localDate.day);
        drawClockUpdate(c, d);
        uiNumber(c, {32, 229, 268, 25}, date, 19);
        overviewCaption(c, {32, 255, 268, 22}, weekdays[int(Gregorian::weekday(localDate))]);
    } else {
        value(c, {32, 175, 262, 35}, u8"时钟不可用", 23);
    }
    if (d.weatherPlace) {
        overviewCaption(c, {318, 135, d.weatherStamp ? 205 : 370, 22}, d.weatherPlace);
        if (d.weatherStamp)
            overviewCaption(c, {528, 135, 160, 22}, d.weatherStamp, Align::Right);
        char reading[24];
        weatherReading(reading, d.weather, "", u8"°C");
        constexpr Box temperatureBox{318, 157, 246, 69};
        todayNumber(c, temperatureBox, reading);
        LocalRefresh::monochrome(c, temperatureBox);
        heading(c, {318, 229, 250, 25}, weatherCondition(d.weatherCondition), 19);
        char high[24], low[24], range[68];
        weatherReading(high, d.weatherMetrics[1], u8"最高", u8"°");
        weatherReading(low, d.weatherMetrics[1], u8"最低", u8"°");
        std::snprintf(range, sizeof range, u8"最高 %s    最低 %s", high, low);
        overviewCaption(c, {318, 255, 250, 22}, range);
        weatherIcon(c, 564, 151, 124, d.weatherCondition);
        constexpr const char *captions[] = {u8"体感温度", u8"相对湿度", u8"风速", u8"降水概率"};
        constexpr const char *markers[] = {u8"体感", u8"湿度", u8"风速", u8"降水"};
        constexpr const char *units[] = {u8"°C", "%", " km/h", "%"};
        for (int i = 0; i < 4; ++i) {
            const int x = 712 + 111 * (i % 2), y = 135 + 63 * (i / 2);
            overviewCaption(c, {x, y, 105, 21}, captions[i]);
            weatherReading(reading, d.weatherMetrics[i == 3], markers[i], units[i]);
            uiNumber(c, {x, y + 21, 105, 34}, reading, 23);
        }
    } else {
        overviewCaption(c, {318, 135, 370, 22}, u8"室外天气");
        value(c, {318, 175, 610, 35}, orText(d.weather, u8"天气来源未接入"), 22);
    }
    c.fill({32, 287, 896, 1}, 10);
    c.text({32, 297, 896, 25}, u8"未来五日 / FORECAST", uiType(17, true));
    if (!d.forecastCount)
        value(c, {32, 345, 896, 28}, u8"暂无预报", 18);
    for (int i = 0; i < d.forecastCount && i < 5; ++i) {
        const auto &day = d.forecast[i];
        const int x = Margin + 180 * i;
        overviewCaption(c, {x, 325, 164, 21}, day.date);
        weatherIcon(c, x, 343, 53, day.code);
        char high[24], low[24];
        weatherReading(high, day.range, "", u8"°");
        weatherReading(low, day.range, "/", u8"°");
        uiNumber(c, {x + 58, 346, 56, 28}, high, 21);
        auto lowStyle = uiType(21);
        lowStyle.tabular = true;
        lowStyle.ink = 6;
        c.text({x + 116, 346, 58, 28}, low, lowStyle);
        overviewCaption(c, {x + 58, 375, 117, 22}, day.rain);
    }
    c.fill({32, 410, 896, 1}, 10);
    overviewCaption(c, {32, 417, 264, 22}, u8"今日日程 / NEXT EVENT");
    if (localDate.year && d.nextAgenda) {
        uiNumber(c, {302, 417, 114, 22}, d.nextAgendaTime, 16);
        heading(c, {416, 416, d.eventCount ? 264 : 512, 24}, d.nextAgenda, 18);
    }
    if (!d.eventCount) {
        value(c, {32, 448, 896, 33}, orText(d.agenda, u8"日历来源未接入"), 22);
        return;
    }
    if (d.eventCount > VisibleAgenda) {
        char count[40];
        std::snprintf(count, sizeof count, "%02d–%02d / %02d", n.scroll + 1,
                      std::min(n.scroll + VisibleAgenda, d.eventCount), d.eventCount);
        uiNumber(c, {802, 419, 126, 22}, count, 14, Align::Right);
    }
    if (d.agendaNotice)
        overviewCaption(c, {690, 419, 105, 22}, d.agendaNotice, Align::Right);
    for (int i = 0; i < VisibleAgenda && i + n.scroll < d.eventCount; ++i) {
        const auto &item = d.events[i + n.scroll];
        const int y = 444 + i * 20;
        char start[16];
        Text when(item.minute == -1 ? u8"全天" : u8"跨日");
        if (item.minute >= 0) {
            std::snprintf(start, sizeof start, "%02d:%02d", item.minute / 60, item.minute % 60);
            when = start;
        }
        uiNumber(c, {32, y, 91, 24}, when, 16);
        heading(c, {132, y, 796, 24}, item.title, 17);
    }
}
void life(Canvas &c, const Navigation &n, const ProductData &d) {
    if (n.page == Page::Today) {
        today(c, n, d);
    } else {
        focusPage(c, d.focus);
    }
}
void batteryHeader(Canvas &c, Battery::Reading b) {
    char text[24] = "--";
    if (b.percent >= 0) {
        const char *alert = b.level() == Battery::Level::Critical ? "!! " :
                            b.level() == Battery::Level::Low ? "! " : "";
        std::snprintf(text, sizeof text, "%s%d%%", alert, b.percent);
    }
    // At 18 px the Open Sans digits occupy rows 2..14 of their text box.
    // Align the outline to that ink and center the shorter "--" separately.
    constexpr Box box = BatteryHeaderBox;
    constexpr Box icon{box.x + 84, box.y + 5, 32, 13};
    constexpr int fillWidth = icon.w - 6;
    uiNumber(c, {box.x, icon.y - (b.percent < 0 ? 4 : 2), icon.x - 8 - box.x, 20}, text, 18, Align::Right);
    c.border(icon, 0);
    c.fill({icon.x + icon.w, icon.y + 3, 3, icon.h - 6}, 0);
    if (b.percent > 0)
        c.fill({icon.x + 3, icon.y + 3, std::max(1, (fillWidth * b.percent + 50) / 100), icon.h - 6}, 0);
    LocalRefresh::monochrome(c, box);
}

// System readouts use the same Open Sans captions and native numeric faces
// as the Work / Life posters. Never initiate a sample from a paint function.
void devicePage(Canvas &c, const ProductData &d) {
    char buffer[24];
    overviewCaption(c, span(0, 3, 137, 24), "CPU / MHz");
    overviewCaption(c, span(3, 3, 137, 24), u8"实时时钟 / RTC");
    overviewCaption(c, span(6, 2, 137, 24), u8"设备型号 / BOARD");
    if (d.cpuMHz)
        std::snprintf(buffer, sizeof buffer, "%u", d.cpuMHz);
    else
        std::snprintf(buffer, sizeof buffer, "--");
    todayNumber(c, span(0, 3, 157, 69), buffer);
    clockText(d.rtc, buffer, sizeof buffer);
    todayNumber(c, span(3, 3, 157, 69), buffer);
    heading(c, span(0, 3, 235, 27), d.powerMode, 18);
    if (!d.rtc.valid) value(c, span(3, 3, 235, 27), u8"时钟不可用", 18);
    c.text(span(6, 2, 177, 45), "H716", uiType(35, true));
    value(c, span(6, 2, 235, 27), "LILYGO T5-4.7-S3", 18);

    hairline(c, 273);
    overviewCaption(c, span(0, 4, 287, 22), u8"固件版本 / FIRMWARE");
    heading(c, span(0, 4, 312, 31), Firmware::Version, 21);
    overviewCaption(c, span(4, 4, 287, 22), "BUILD");
    value(c, span(4, 4, 312, 31), d.buildStamp, 21, true);
    hairline(c, 353);

    overviewCaption(c, span(0, 2, 366, 22), "MEMORY / B");
    const char *headers[] = {"FREE", "MINIMUM", "LARGEST BLOCK"};
    const unsigned heap[] = {d.internalFree, d.internalMin, d.internalBlock};
    const unsigned psram[] = {d.spiramFree, d.spiramMin, d.spiramBlock};
    uiLabel(c, span(0, 2, 402, 24), "HEAP");
    uiLabel(c, span(0, 2, 445, 24), "PSRAM");
    for (int i = 0; i < 3; ++i) {
        const int col = 2 + i * 2;
        overviewCaption(c, span(col, 2, 366, 22), headers[i], Align::Right);
        for (int j = 0; j < 2; ++j) {
            std::snprintf(buffer, sizeof buffer, "%u", j ? psram[i] : heap[i]);
            uiNumber(c, span(col, 2, 396 + 43 * j, 32),
                     d.memorySampled ? buffer : "--", 24, Align::Right);
        }
    }
}

void connectionsPage(Canvas &c, const ProductData &d) {
    // A paired BLE link does not identify the peer as Windows or Android.
    // A phone snapshot can also outlive its connection.
    for (int i = -3; i <= 3; ++i) {
        c.line(78 + i, 169, 78 + i, 269, 2);
        c.line(78 + i, 169, 103 + i, 194, 2);
        c.line(103 + i, 194, 48 + i, 249, 2);
        c.line(48 + i, 189, 103 + i, 244, 2);
        c.line(103 + i, 244, 78 + i, 269, 2);
    }
    for (int i = -3; i <= 3; ++i) {
        c.line(493, 200 + i, 571, 200 + i, 2);
        c.line(550, 179 + i, 571, 200 + i, 2);
        c.line(571, 238 + i, 493, 238 + i, 2);
        c.line(514, 259 + i, 493, 238 + i, 2);
    }
    for (int i = 0; i < 2; ++i) {
        const int col = 1 + i * 4;
        overviewCaption(c, span(col, 3, 181, 25), i ? u8"同步 / LINK" : u8"蓝牙 / BLE");
        const Text status = i ? d.bridge : d.bleStatus;
        const Box box = span(col, 3, 220, 54);
        auto style = uiType(29, true);
        while (style.size > 21 && c.measure(status, style) > box.w) --style.size;
        c.text(box, status, style);
    }
    hairline(c, 311);
    overviewCaption(c, span(0, 2, 348, 25), "WI-FI");
    overviewCaption(c, span(3, 2, 348, 25), u8"支持的音乐来源");
    overviewCaption(c, span(6, 2, 348, 25), u8"手机音乐");
    value(c, span(0, 3, 385, 36), d.wifi, 23);
    value(c, span(3, 3, 385, 36), u8"电脑 / 手机", 23);
    value(c, span(6, 2, 385, 36), d.phoneData ? u8"已有快照" : u8"暂无数据", 23);
}

constexpr int SystemHardwareFields = 14;
void hardwarePage(Canvas &c, const Navigation &n, const ProductData &d, bool batteryOnly) {
    char flash[32], psram[32], measured[40] = "--";
    const auto b = d.battery;
    if (b.percent >= 0)
        std::snprintf(measured, sizeof measured, "%d%% / %d.%03d V", b.percent, b.mv / 1000, b.mv % 1000);
    const char *level = b.level() == Battery::Level::Unknown ? u8"不可用" :
                        b.level() == Battery::Level::Critical ? u8"极低电量" :
                        b.level() == Battery::Level::Low ? u8"低电量" : u8"正常";
    std::snprintf(flash, sizeof flash, "%u MiB", d.flashBytes / 1048576u);
    std::snprintf(psram, sizeof psram, "%u MiB", d.psramBytes / 1048576u);
    const char *fields[] = {u8"画面面板", u8"电容触控", u8"实时时钟", u8"用户按键",
        u8"I²C 总线", "MCU", "PCB", "Flash", "PSRAM", u8"外接传感器", u8"TF 存储", u8"电量估算 / 电压", u8"电池标称", u8"电量状态"};
    const char *values[] = {"ED047TC1 / 4.7 in", d.touchReady ? "GT911 / IRQ GPIO47" : u8"不可用",
        d.rtc.valid ? "PCF8563 / valid" : u8"时钟不可用", "IO21 / WORK · LIFE · SYSTEM",
        d.busReady ? u8"已初始化" : u8"不可用", "ESP32-S3", "H716 / V2.4",
        d.flashBytes ? flash : "--", d.psramBytes ? psram : "--", u8"未接入", u8"未接入", measured, "1000 mAh / 3.7 V", level};
    static_assert(sizeof(fields) / sizeof(*fields) == SystemHardwareFields, "Hardware field count");
    static_assert(sizeof(values) / sizeof(*values) == SystemHardwareFields, "Hardware value count");
    if (!batteryOnly) {
        char range[32];
        std::snprintf(range, sizeof range, u8"%02d—%02d", n.scroll + 1, n.scroll + HardwareRows);
        overviewCaption(c, span(0, 2, 149, 22), "INDEX");
        c.text(span(0, 2, 179, 68), range, overviewNumbers(OverviewNumbers60));
        std::snprintf(range, sizeof range, u8"共 %d 项", SystemHardwareFields);
        value(c, span(0, 2, 288, 28), range, 18);
        for (int i = 0; i < SystemHardwareFields; ++i)
            c.fill({Margin + 14 * i, 263, 11, 5}, i >= n.scroll && i < n.scroll + HardwareRows ? 1 : 12);
    }
    for (int i = n.scroll; i < std::min(SystemHardwareFields, n.scroll + HardwareRows); ++i) {
        const bool batteryField = i == 11 || i == 13;
        if (batteryOnly && !batteryField) continue;
        const int y = Top + (i - n.scroll) * Row;
        const auto box = span(4, 4, y + 9, 34);
        if (batteryOnly) {
            c.fill(box, 15);
        } else {
            if (i != n.scroll) hairline(c, y, 2, 6);
            uiLabel(c, span(2, 2, y + 15, 27), fields[i]);
        }
        value(c, box, values[i], 22, true, Align::Right);
        if (batteryField) LocalRefresh::monochrome(c, box);
    }
}

void displayPage(Canvas &c, const ProductData &d) {
    overviewCaption(c, span(0, 4, 136, 24), u8"画布 / PX");
    const auto big = overviewNumbers(TodayNumbers70);
    c.text({32, 158, 123, 69}, "960", big);
    for (int i = 0; i < 5; ++i) {
        c.line(172 + i, 181, 198 + i, 207, 3);
        c.line(172 + i, 207, 198 + i, 181, 3);
    }
    c.text({218, 158, 123, 69}, "540", big);
    value(c, {360, 195, 100, 30}, u8"横屏", 19);
    overviewCaption(c, span(4, 4, 136, 24), u8"灰阶格式 / GRAYSCALE");
    c.text(span(4, 1, 158, 69), "4", big);
    heading(c, {538, 194, 208, 32}, u8"bit / 16 级灰阶", 21);

    hairline(c, 249);
    const auto third = [](int col, int y) {
        constexpr int pitch = (Body.w + Gap) / 3;
        return Box{Margin + col * pitch, y, pitch - Gap, 32};
    };
    overviewCaption(c, third(0, 269), u8"帧缓冲 / FRAMEBUFFER");
    overviewCaption(c, third(1, 269), u8"刷新方式 / REFRESH");
    overviewCaption(c, third(2, 269), "FONT ATLAS");
    char memory[32];
    std::snprintf(memory, sizeof memory, "%u B / PSRAM",
                  unsigned(Canvas::FrameBytes * (d.localRefresh ? 2 : 1) +
                           (d.localRefresh ? LocalRefresh::ScratchBytes : 0)));
    value(c, third(0, 299), memory, 20, true);
    value(c, third(1, 299), d.localRefresh ? u8"黑白局刷 / 灰阶全刷" : u8"事件驱动 / 全屏清除", 20);
    value(c, third(2, 299), "Flash mapped / 0 B heap", 20);

    overviewCaption(c, span(0, 8, 355, 24), u8"灰阶校验 / 16 LEVELS");
    constexpr int step = Body.w / 16;
    for (int i = 0; i < 16; ++i) {
        char number[4];
        std::snprintf(number, sizeof number, "%02d", i);
        const int x = Margin + i * step;
        c.fill({x, 385, step, 54}, i);
        overviewCaption(c, {x, 450, step, 22}, number, Align::Center);
    }
    c.border(span(0, 8, 385, 54), 7);
}

void maintenancePage(Canvas &c, const Navigation &n, const ProductData &d) {
    if (n.detail == 0) {
        heading(c, span(0, 5, 145, 36), u8"设备事件日志 / EVENT LOG", 22);
        backLink(c, u8"返回");
        for (unsigned i = 0; i < d.logCount; ++i) {
            const int y = Top + 69 + int(i) * 46;
            char number[12];
            std::snprintf(number, sizeof number, "%02u", d.logCount - i);
            if (i) hairline(c, y, 1, 7);
            overviewCaption(c, span(0, 1, y + 15, 22), number);
            value(c, span(1, 7, y + 10, 32), d.log[d.logCount - i - 1], 20);
        }
        return;
    }
    char buffer[64];
    overviewCaption(c, span(0, 4, 138, 22), u8"固件版本 / FIRMWARE");
    heading(c, span(0, 4, 168, 34), Firmware::Version, 21);
    value(c, span(0, 4, 205, 28), "OTA / Not configured", 18);
    overviewCaption(c, span(4, 4, 138, 22), u8"缓存 / CACHE");
    std::snprintf(buffer, sizeof buffer, "SPIFFS %u B free", d.fsFree);
    if (d.nvsCache)
        std::snprintf(buffer, sizeof buffer, "NVS fallback / %u free entries", d.nvsFreeEntries);
    heading(c, span(4, 4, 168, 34), d.fsMounted || d.nvsCache ? buffer : "Not mounted", 21);
    value(c, span(4, 2, 205, 28), d.cacheMount, 17);
    std::snprintf(buffer, sizeof buffer, "GitHub / %s", d.githubCache);
    value(c, span(6, 2, 205, 28), buffer, 16, false, Align::Right);
    hairline(c, 252);
    overviewCaption(c, span(0, 4, 277, 22), u8"最新设备事件 / LATEST EVENT");
    value(c, span(0, 4, 306, 36), d.logCount ? d.log[d.logCount - 1] : u8"暂无事件", 21);
    if (d.logCount) {
        c.fill(logButton, 1);
        auto button = uiType(20, true, Align::Center);
        button.ink = 15;
        c.text({logButton.x, logButton.y + 18, logButton.w, 28}, u8"查看事件日志", button);
    }
    const char *labels[] = {"REFRESHES", "EVENTS", "QUEUE", "QUEUE PEAK", "RESTORED", "DISPLAY FAULTS"};
    const unsigned counters[] = {d.refreshes, d.logCount, d.queued, d.queuePeak, d.restored, d.displayFaults};
    for (int i = 0; i < 6; ++i) {
        const int x = span(4, 4, 0, 0).x + 149 * (i % 3);
        const int y = 277 + 96 * (i / 3);
        overviewCaption(c, {x, y, 142, 22}, labels[i]);
        std::snprintf(buffer, sizeof buffer, i == 2 ? "%u / 3" : "%u", counters[i]);
        const Box box{x, y + 29, 142, 40};
        auto number = overviewNumbers(OverviewNumbers29);
        if (i == 2 || c.measure(buffer, number) > box.w)
            uiNumber(c, box, buffer, i == 2 ? 27 : 21);
        else
            c.text(box, buffer, number);
    }
}

void systemPage(Canvas &c, const Navigation &n, const ProductData &d) {
    switch (n.page) {
    case Page::Device: devicePage(c, d); break;
    case Page::Connections: connectionsPage(c, d); break;
    case Page::Hardware: hardwarePage(c, n, d, false); break;
    case Page::Display: displayPage(c, d); break;
    case Page::Maintenance: maintenancePage(c, n, d); break;
    default: break;
    }
}

// Count columns share the same right edge in the summary and every row.
void repoCount(Canvas &c, int column, int y, int64_t count, bool total) {
    char text[22];
    formatMetric(text, count);
    const Box box = span(column, 1, y, 35);
    auto style = total ? overviewNumbers(OverviewNumbers29) : uiType(21);
    style.align = Align::Right;
    style.tabular = true;
    if (c.measure(text, style) > box.w) {
        style = uiType(19, false, Align::Right);
        style.tabular = true;
        while (style.size > 14 && c.measure(text, style) > box.w) --style.size;
    }
    c.text(box, text, style);
}
void githubPage(Canvas &c, const Navigation &n, const ProductData &d) {
    const auto &gh = d.github;
    const bool ready = !std::strcmp(gh.state, "ready");
    const char *error = !std::strcmp(gh.state, "unconfigured") ? "GitHub is not configured" :
        !std::strcmp(gh.state, "auth_failed") ? "GitHub authorization failed" :
        !std::strcmp(gh.state, "rate_limited") ? "GitHub rate limit reached" : "GitHub unavailable";
    if (n.detail >= 0 && n.detail < gh.count) {
        const auto &repo = gh.rows[n.detail];
        overviewCaption(c, span(0, ready ? 6 : 3, Top + 2, 23), orText(gh.account, "GITHUB REST"));
        detailTitle(c, repo.id);
        backLink(c, u8"返回列表");
        if (!ready)
            uiLabel(c, span(3, 3, Top + 2, 24), error, Align::Right);
        const int y = Top + 99;
        overviewCaption(c, span(0, 2, y, 23), "LANGUAGE");
        overviewCaption(c, span(2, 2, y, 23), "ACTIVITY / UTC+8");
        overviewCaption(c, span(6, 1, y, 23), "STARS", Align::Right);
        overviewCaption(c, span(7, 1, y, 23), "FORKS", Align::Right);
        heading(c, span(0, 2, y + 24, 30), orText(repo.language, "--"), 21);
        eventTime(c, span(2, 2, y + 28, 23), repo.activityAt);
        repoCount(c, 6, y + 19, repo.stars, true);
        repoCount(c, 7, y + 19, repo.forks, true);
        hairline(c, Top + 166);
        auto description = type(20);
        description.wrap = true;
        c.text(span(0, 8, Top + 184, 78), orText(repo.description, "No description"), description);
        hairline(c, Top + 271);
        overviewCaption(c, span(0, 2, Top + 289, 23), "LATEST COMMIT");
        value(c, span(2, 6, Top + 285, 28), orText(repo.commit, "--"), 20);
        overviewCaption(c, span(0, 2, Top + 326, 23), "LATEST RELEASE");
        value(c, span(2, 6, Top + 322, 28), orText(repo.release, "--"), 20);
        return;
    }

    const bool totals = gh.account && ready;
    overviewCaption(c, span(0, 2, Top + 3, 22), "ACCOUNT");
    if (gh.partial) uiLabel(c, span(2, 2, Top + 2, 23), "Partial inventory");
    heading(c, span(0, 4, Top + 25, 36), orText(gh.account, "GITHUB REST"), 26);
    if (totals) {
        overviewCaption(c, span(4, 2, Top + 3, 22), "OWNED PUBLIC", Align::Right);
        repoCount(c, 5, Top + 24, gh.owned, true);
    }
    if (totals || gh.count) {
        overviewCaption(c, span(6, 1, Top + 3, 22), "STARS", Align::Right);
        overviewCaption(c, span(7, 1, Top + 3, 22), "FORKS", Align::Right);
        if (totals) {
            repoCount(c, 6, Top + 24, gh.stars, true);
            repoCount(c, 7, Top + 24, gh.forks, true);
        }
    }
    rule(c, span(0, 8, ListY, 1));
    if (!gh.count) {
        heading(c, span(0, 8, ListY + 49, 44), !ready ? error :
                gh.owned == 0 ? "No public repositories" : "No selected repositories", 28);
        return;
    }
    // A failed refresh can still have a usable snapshot.
    if (!ready) uiLabel(c, span(4, 4, Top + 30, 25), error, Align::Right);
    for (int i = 0; i < VisibleMessages && n.scroll + i < gh.count; ++i) {
        const auto &repo = gh.rows[n.scroll + i];
        const int y = ListY + i * ListRow;
        if (i) hairline(c, y);
        c.text(span(0, 2, y + 9, 25), orText(repo.language, "--"), uiType(17, true));
        eventTime(c, span(0, 2, y + 36, 23), repo.activityAt);
        story(c, span(2, 4, y, ListRow), repo.id, orText(repo.description, "No description"));
        repoCount(c, 6, y + 18, repo.stars, false);
        repoCount(c, 7, y + 18, repo.forks, false);
    }
}
constexpr int NewsRows = 4;
constexpr int NewsListY = Top + 38;
constexpr int NewsRowHeight = (Bottom - NewsListY) / NewsRows;
void newsPage(Canvas &c, const Navigation &n, const NewsData &news) {
    const auto *status = news.status ? news.status : u8"尚未获取新闻";
    if (news.updatedAt) {
        char observed[48];
        std::snprintf(observed, sizeof observed, u8"更新 %s UTC+8", news.updatedAt);
        overviewCaption(c, span(0, 2, Top + 3, 24), observed);
    }
    if (news.count && news.status)
        uiLabel(c, span(2, 2, Top + 2, 25), status);
    if (news.cached)
        overviewCaption(c, span(4, 2, Top + 3, 24), u8"缓存");
    rule(c, span(0, 8, NewsListY, 1));
    if (!news.count) {
        heading(c, span(0, 8, NewsListY + 52, 44), status, 28);
        return;
    }
    if (news.count > NewsRows) {
        char range[32];
        const int last = std::min(n.scroll + NewsRows, news.count);
        if (last == n.scroll + 1)
            std::snprintf(range, sizeof range, "%d / %d", last, news.count);
        else
            std::snprintf(range, sizeof range, "%d–%d / %d", n.scroll + 1, last, news.count);
        uiNumber(c, span(6, 2, Top + 1, 28), range, 17, Align::Right);
    }
    for (int i = 0; i < NewsRows && i + n.scroll < news.count; ++i) {
        const auto &item = news.rows[i + n.scroll];
        const int y = NewsListY + i * NewsRowHeight;
        if (i) hairline(c, y);
        c.text(span(0, 2, y + 7, 24), item.source, uiType(17, true));
        overviewCaption(c, span(0, 2, y + 30, 21), item.category);
        if (item.publishedAt)
            eventTime(c, span(0, 2, y + 51, 22), item.publishedAt);
        // Share three lines between headline and excerpt. Even a two-line
        // headline leaves a full summary line inside the row.
        auto headline = uiType(22, true);
        const Box article = span(2, 6, y + 6, NewsRowHeight - 8);
        if (c.measure(item.title, headline) > article.w) {
            headline = uiType(20, true);
            headline.lineHeight = 24;
            headline.wrap = true;
        }
        const int lines = headline.wrap && c.measure(item.title, headline) > article.w ? 2 : 1;
        const int titleHeight = lines * headline.lineHeight;
        c.text({article.x, article.y, article.w, titleHeight}, item.title, headline);
        if (item.summary) {
            auto summary = type(16);
            summary.ink = 4;
            summary.lineHeight = 20;
            summary.wrap = true;
            c.text(span(2, 6, article.y + titleHeight, (3 - lines) * summary.lineHeight), item.summary, summary);
        }
    }
}
int scrollLimit(const Navigation &n, const ProductData &d) {
    if (n.page == Page::Hardware)
        return SystemHardwareFields - HardwareRows;
    if (n.page == Page::News)
        return d.news.count ? (d.news.count - 1) / NewsRows * NewsRows : 0;
    if (n.page == Page::Today)
        return std::max(0, d.eventCount - VisibleAgenda);
    if (n.page == Page::GitHub)
        return n.detail < 0 ? std::max(0, d.github.count - VisibleMessages) : 0;
    if (n.page != Page::Feed || !d.messages)
        return 0;
    if (n.detail < 0)
        return std::max(0, d.messageCount - VisibleMessages);
    if (n.detail >= d.messageCount)
        return 0;
    const auto &m = d.messages[n.detail];
    const auto style = detailStyle();
    const int lines = Canvas::lineCount(orText(m.detail, m.summary), DetailBody.w, style);
    return std::max(0, lines - DetailBody.h / style.lineHeight);
}
int listCount(Page page, const ProductData &d) {
    return page == Page::GitHub ? d.github.count : d.messageCount;
}
Text listId(Page page, const ProductData &d, int index) {
    return page == Page::GitHub ? d.github.rows[index].id : d.messages[index].id;
}
bool sameText(Text left, Text right) {
    return left.size == right.size && std::memcmp(left.data, right.data, left.size) == 0;
}
} // namespace

void ProductData::record(const char *message) {
    if (logCount == 6) {
        for (unsigned i = 1; i < 6; ++i)
            log[i - 1] = log[i];
        --logCount;
    }
    log[logCount++] = message;
changed(Page::Maintenance, RefreshSource::Maintenance);
}
void drawResetUpdate(Canvas &c, const ProductData &d) {
    c.fill(ResetBox, 15);
    resetPanel(c, ResetBox, d.nextReset);
    LocalRefresh::monochrome(c, {800, 435, 128, 32});
}

void drawClockUpdate(Canvas &c, const ProductData &d) {
    char time[16];
    clockText(d.rtc, time, sizeof time);
    c.fill(ClockBox, 15);
    todayNumber(c, ClockBox, time);
    LocalRefresh::monochrome(c, ClockBox);
}

void drawOverviewPortrait(Canvas &c, const ProductData &d) {
    c.fill({662, 88, 253, 293}, 15);
    artPanel(c, {662, 88, 253, 293},
             d.art ? d.art->portraitAt(d.portraitIndex) : nullptr);
}

void drawBatteryUpdate(Canvas &c, const Navigation &n, const ProductData &d) {
    drawBatteryHeader(c, d.battery);
    if (n.page == Page::Hardware) hardwarePage(c, n, d, true);
}

void drawBatteryHeader(Canvas &c, Battery::Reading reading) {
    c.fill(BatteryHeaderBox, 15);
    batteryHeader(c, reading);
}

// Mark only the horizontal section. Vertical scroll, article detail and
// calendar agenda paging never change which of the 4 / 4 / 5 dots is filled.
static void sectionDots(Canvas &c, Page page) {
    const int index = int(page);
    const Section section = Routes[index].section;
    int first = index, last = index;
    while (first > 0 && Routes[first - 1].section == section) --first;
    while (last + 1 < int(Page::Count) && Routes[last + 1].section == section) ++last;
    constexpr int pitch = 20, cy = 517;
    const int left = Canvas::Width / 2 - (last - first) * pitch / 2;
    for (int item = first; item <= last; ++item) {
        const int cx = left + (item - first) * pitch;
        for (int y = -5; y <= 5; ++y) {
            for (int x = -5; x <= 5; ++x) {
                const int r2 = x*x + y*y;
                if (r2 > 29) continue;
                // A single gray edge sample keeps the rings legible on G4.
                const int ink = r2 > 25 ? 11 : r2 > 20 ? 5 :
                    item == index ? 0 : r2 >= 13 ? 3 : r2 >= 10 ? 9 : 15;
                c.pixel(cx + x, cy + y, ink);
            }
        }
    }
}

void drawPage(Canvas &c, const Navigation &n, const ProductData &d) {
    const auto &route = Routes[int(n.page)];
    const bool isOverview = n.page == Page::Overview;
    const bool isCalendar = n.page == Page::Calendar;
    auto wordmark = uiType(22, true);
    wordmark.spacing = 4;
    c.text(span(0, 3, 16, 31), "NIVEA INK", wordmark);
    uiLabel(c, span(4, 4, 20, 26), sectionName(route.section), Align::Right);
    drawBatteryHeader(c, d.battery);
    rule(c, span(0, 8, 53, 1));
    overviewCaption(c, {32, 65, 250, 20}, route.name);
    c.text({32, 84, 300, 36}, titles[int(n.page)], uiType(29, true));
    const auto *notice = n.page == Page::Music ? d.notices.music :
                         n.page == Page::Feed ? d.notices.feed :
                         n.page == Page::GitHub ? d.notices.github : nullptr;
    if (notice)
        overviewCaption(c, span(6, 2, 92, 22), notice, Align::Right);

    const Box saved = c.clip;
    const Box content = isCalendar ? Box{32, 103, 896, 390} :
        isOverview ? Box{32, 88, 896, 400} : Body;
    c.clip = intersect(c.clip, content);
    switch (n.page) {
    case Page::Overview: overview(c, d); break;
    case Page::Feed: feed(c, n, d); break;
    case Page::Music: music(c, d.music); break;
    case Page::GitHub: githubPage(c, n, d); break;
    case Page::Calendar: {
        const auto key = CalendarPage::request(n.calendar, d.rtc);
        const auto view = d.calendarEvents ? d.calendarEvents->view(key, d.calendarNow) :
            CalendarEvents::View{d.calendarEventsConfigured ? CalendarEvents::Status::Error :
                                 CalendarEvents::Status::Unconfigured, nullptr, nullptr};
        CalendarPage::draw(c, n.calendar, d.rtc, view);
        break;
    }
    case Page::News: newsPage(c, n, d.news); break;
    default:
        if (route.section == Section::Life)
            life(c, n, d);
        else
            systemPage(c, n, d);
    }
    c.clip = saved;

    c.fill(span(0, 8, 495, 1), 10);
    sectionDots(c, n.page);
}
void reconcileDetails(Navigation &n, const ProductData &d) {
    if (n.page == Page::Calendar)
        CalendarPage::reconcile(n.calendar, d.rtc);
    if ((n.page == Page::Feed || n.page == Page::GitHub) && n.detail >= 0 && n.detailIdSize) {
        int i = 0;
        Text selected(n.detailId, n.detailIdSize);
        while (i < listCount(n.page, d) && !sameText(listId(n.page, d, i), selected))
            ++i;
        if (i == listCount(n.page, d)) {
            n.detail = -1;
            n.detailIdSize = 0;
            n.scroll = 0;
        } else
            n.detail = i;
    }
    n.scroll = std::min(n.scroll, scrollLimit(n, d));
}
void rememberPresentedRows(Navigation &n, const ProductData &d) {
    if (n.page == Page::Calendar)
        CalendarPage::remember(n.calendar, d.rtc);
    n.presentedList = (n.page == Page::Feed || n.page == Page::GitHub) && n.detail < 0;
    if (!n.presentedList)
        return;
    for (int i = 0; i < VisibleMessages; ++i) {
        auto &row = n.presentedRows[i];
        const auto id = i + n.scroll < listCount(n.page, d) ? listId(n.page, d, i + n.scroll) : Text();
        row.size = std::min(id.size, sizeof row.data);
        std::memcpy(row.data, id.data, row.size);
    }
}
Focus::Command focusAction(Gesture g, const Focus::View &view) {
    using Focus::Command;
    if (g.kind != GestureKind::Tap)
        return Command::None;
    if (FocusPrimary.contains(g.x, g.y))
        return primary(view);
    if (FocusSecondary.contains(g.x, g.y))
        return secondary(view);
    if (view.phase == Focus::Phase::Work && view.mode == Focus::Mode::Ready) {
        const Command choices[] = {Command::Set25, Command::Set45, Command::Set60, Command::Set90};
        for (unsigned i = 0; i < 4; ++i)
            if (FocusPresets[i].contains(g.x, g.y))
                return choices[i];
    }
    return Command::None;
}

bool interact(Navigation &n, Gesture g, const ProductData &d) {
    if (g.kind == GestureKind::Left)
        return n.adjacent(1);
    if (g.kind == GestureKind::Right)
        return n.adjacent(-1);
    if (n.page == Page::Calendar) {
        const auto key = CalendarPage::request(n.calendar, d.rtc);
        const auto *list = d.calendarEvents ? d.calendarEvents->view(key, d.calendarNow).list : nullptr;
        if (g.kind == GestureKind::Tap)
            return CalendarPage::tap(n.calendar, g.x, g.y, d.rtc, list);
        if (g.kind == GestureKind::Up || g.kind == GestureKind::Down)
            return CalendarPage::moveEvents(n.calendar, g.kind == GestureKind::Up ? 1 : -1, list);
        return false;
    }
    if (g.kind == GestureKind::Up || g.kind == GestureKind::Down)
        return n.moveScroll((g.kind == GestureKind::Up ? 1 : -1) * (n.page == Page::News ? NewsRows : 1),
                            scrollLimit(n, d));
    if (g.kind != GestureKind::Tap)
        return false;
    if (n.page == Page::Maintenance) {
        if (n.detail == 0 && back.contains(g.x, g.y)) {
            n.detail = -1;
            return true;
        }
        if (n.detail == -1 && d.logCount && logButton.contains(g.x, g.y)) {
            n.detail = 0;
            return true;
        }
        return false;
    }
    if (n.page != Page::Feed && n.page != Page::GitHub)
        return false;
    if (n.detail >= 0) {
        if (!back.contains(g.x, g.y))
            return false;
        n.detail = -1;
        n.detailIdSize = 0;
        n.scroll = 0;
        return true;
    }
    if (!listCount(n.page, d) || !Box{Margin, ListY, Body.w, ListRow * VisibleMessages}.contains(g.x, g.y))
        return false;
    int row = (g.y - ListY) / ListRow;
    int selected = n.scroll + row;
    if (n.presentedList) {
        const auto &shown = n.presentedRows[row];
        Text id(shown.data, shown.size);
        if (!id)
            return false;
        selected = 0;
        while (selected < listCount(n.page, d) && !sameText(listId(n.page, d, selected), id))
            ++selected;
    }
    if (selected >= listCount(n.page, d))
        return false;
    n.detail = selected;
    const auto id = listId(n.page, d, selected);
    n.detailIdSize = std::min(id.size, sizeof n.detailId);
    std::memcpy(n.detailId, id.data, n.detailIdSize);
    n.scroll = 0;
    return true;
}
