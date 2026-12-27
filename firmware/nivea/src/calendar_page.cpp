#include "calendar_page.h"
#include "layout.h"
#include "resources.h"
#include "services.h"
#include <algorithm>
#include <cstdio>

namespace CalendarPage {
namespace {
using namespace Gregorian;
using namespace Layout;

constexpr YearMonth FallbackMonth{2000, 1};
constexpr Box Previous{400, 127, 48, 48};
constexpr Box Next{448, 127, 48, 48};
constexpr Box Today{500, 127, 92, 48};
constexpr int CellWidth = 80;
constexpr int CellHeight = 39;
constexpr Box Grid{Margin, 215, CellWidth * DaysPerWeek, CellHeight * GridRows};
constexpr int EventX = 654, EventWidth = 274;
constexpr Box PrevEvents{EventX, 448, 76, 44};
constexpr Box NextEvents{EventX + EventWidth - 76, 448, 76, 44};
constexpr const char *WeekdayEnglish[] = {"MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY",
                                          "FRIDAY", "SATURDAY", "SUNDAY"};
constexpr const char *WeekdayChinese[] = {u8"星期一", u8"星期二", u8"星期三", u8"星期四",
                                          u8"星期五", u8"星期六", u8"星期日"};

YearMonth monthOf(Date date) { return {date.year, date.month}; }

bool sameDate(Date a, Date b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

YearMonth shownMonth(const State &state, Date today) {
    if (state.month.year)
        return state.month;
    return today.year ? monthOf(today) : FallbackMonth;
}

bool browsable(YearMonth month) {
    MonthGrid grid;
    return buildMonthGrid(month, grid);
}

bool adjacentMonth(YearMonth month, int delta, YearMonth &result) {
    return shiftMonth(month, delta, result) && browsable(result);
}

void text(Canvas &c, Box box, const char *label, int size, Align align = Align::Left,
          uint8_t ink = 0, bool bold = false, const Typeface &face = ProductFont, int tracking = 0) {
    TextStyle style;
    style.size = size;
    style.lineHeight = size + 4;
    style.align = align;
    style.ink = ink;
    style.bold = bold;
    style.tabular = true;
    style.face = &face;
    style.spacing = tracking;
    style.ellipsize = true;
    c.text(box, label, style);
}

void button(Canvas &c, Box box, const char *label, bool enabled) {
    text(c, {box.x, box.y + 12, box.w, 23}, label, 16, Align::Center, enabled ? 0 : 9);
    c.fill({box.x + 12, box.y + 33, box.w - 24, 1}, enabled ? 8 : 12);
}

void arrow(Canvas &c, Box box, int direction, bool enabled) {
    const int x = box.x + box.w / 2, y = box.y + box.h / 2;
    const uint8_t ink = enabled ? 2 : 10;
    for (int i = 0; i < 2; ++i) {
        c.line(x - 5 * direction + i, y - 8, x + 4 * direction + i, y, ink);
        c.line(x + 4 * direction + i, y, x - 5 * direction + i, y + 8, ink);
    }
}

void circle(Canvas &c, int x, int y, int radius, bool filled, uint8_t ink) {
    const int outer = radius * radius, inner = (radius - 2) * (radius - 2);
    for (int dy = -radius; dy <= radius; ++dy)
        for (int dx = -radius; dx <= radius; ++dx) {
            const int distance = dx * dx + dy * dy;
            if (distance <= outer && (filled || distance > inner))
                c.pixel(x + dx, y + dy, ink);
        }
}

void eventPanel(Canvas &c, CalendarEvents::View view, Date selected) {
    using CalendarEvents::Status;
    char line[64];
    text(c, {EventX, 103, EventWidth, 21}, "SELECTED DATE", 15, Align::Left, 6,
         false, OpenSansUiFont, 2);
    if (selected.year) {
        const int day = int(weekday(selected));
        std::snprintf(line, sizeof line, "%02d", selected.day);
        text(c, {EventX, 128, EventWidth, 86}, line, 91, Align::Left, 0, false, CalendarNumbers91);
        text(c, {EventX, 217, EventWidth, 25}, WeekdayEnglish[day], 20,
             Align::Left, 0, true, OpenSansUiFont, 1);
        std::snprintf(line, sizeof line, u8"%04d 年 %d 月 %d 日 · %s", selected.year,
                      selected.month, selected.day, WeekdayChinese[day]);
        text(c, {EventX, 245, EventWidth, 24}, line, 17, Align::Left, 5);
    } else {
        text(c, {EventX, 148, EventWidth, 28}, u8"请选择日期", 20);
        return;
    }
    const char *status = u8"正在读取日程";
    switch (view.status) {
    case Status::Unconfigured: status = u8"电脑日历未配置"; break;
    case Status::Error: status = u8"日程读取失败"; break;
    case Status::Empty: status = u8"当日暂无日程"; break;
    case Status::Ready: status = u8"日程已同步"; break;
    case Status::Cached: status = u8"缓存日程"; break;
    case Status::Loading: break;
    }
    const auto *list = view.list;
    c.fill({EventX, 280, EventWidth, 1}, 10);
    text(c, {EventX, 294, 180, 22}, u8"当日日程 / AGENDA", 15, Align::Left, 6, false, OpenSansUiFont);
    if (!list || !list->total) {
        text(c, {EventX, 328, EventWidth, 28},
             list && view.status == Status::Cached ? u8"缓存中当日无日程" : status,
             18, Align::Left, 5);
        if (list && list->key.offset)
            button(c, PrevEvents, u8"上一组", true);
        return;
    }
    std::snprintf(line, sizeof line, u8"共 %u 项日程", unsigned(list->total));
    text(c, {EventX + 140, 294, 134, 22}, line, 15, Align::Right, 3);
    for (unsigned i = 0; i < list->count; ++i) {
        const auto &event = list->rows[i];
        const int y = 322 + int(i) * 42;
        c.fill({EventX, y, EventWidth, 1}, 11);
        if (event.allDay)
            text(c, {EventX, y + 2, EventWidth, 17}, event.spans ? u8"全天 · 跨日" : u8"全天", 13);
        else {
            char a[16], b[16];
            const auto minuteText = [](int minute, char (&out)[16], const char *missing) {
                if (minute < 0)
                    std::snprintf(out, sizeof out, "%s", missing);
                else
                    std::snprintf(out, sizeof out, "%02d:%02d", minute / 60, minute % 60);
            };
            minuteText(event.start, a, u8"前日");
            minuteText(event.end, b, u8"后续");
            std::snprintf(line, sizeof line, "%s – %s%s", a, b, event.spans ? u8" · 跨日" : "");
            text(c, {EventX, y + 2, EventWidth, 17}, line, 13);
        }
        TextStyle style;
        style.size = 14;
        style.lineHeight = 14;
        style.wrap = true;
        style.ellipsize = true;
        style.face = &OpenSansUiFont;
        c.text({EventX, y + 16, EventWidth, 28}, event.title, style);
    }
    const auto offset = unsigned(list->key.offset);
    const auto shown = offset + list->count;
    if (list->count && (offset || shown < list->total)) {
        std::snprintf(line, sizeof line, "%u–%u / %u", offset + 1, shown, unsigned(list->total));
        text(c, {EventX + 76, 455, EventWidth - 152, 20}, line, 15, Align::Center);
    } else if (!list->count)
        text(c, {EventX, 324, EventWidth, 27}, u8"此组已无日程", 18);
    if (view.status != Status::Ready)
        text(c, {EventX + 76, 475, EventWidth - 152, 16}, status, 12, Align::Center, 6);
    if (offset)
        button(c, PrevEvents, u8"上一组", true);
    if (shown < list->total)
        button(c, NextEvents, u8"下一组", true);
}
} // namespace

void reconcile(State &state, const RtcReading &rtc) {
    if (state.month.year)
        return;
    const auto today = Services::localDate(rtc);
    if (!today.year)
        return;
    state.month = monthOf(today);
    state.selected = today;
}

CalendarEvents::Request request(const State &state, const RtcReading &rtc) {
    const auto today = Services::localDate(rtc);
    const auto selected = state.month.year ? state.selected : today;
    MonthGrid grid;
    CalendarEvents::Request query;
    if (buildMonthGrid(shownMonth(state, today), grid) && toDayNumber(grid.cells[0].date, query.first) &&
        toDayNumber(selected, query.day) && query.day >= query.first && query.day < query.first + GridSize)
        query.offset = state.offset;
    return query;
}

void draw(Canvas &c, const State &state, const RtcReading &rtc, CalendarEvents::View view) {
    const auto today = Services::localDate(rtc);
    const auto month = shownMonth(state, today);
    const auto selected = state.month.year ? state.selected : today;
    YearMonth target;
    constexpr const char *months[] = {"JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE",
        "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"};
    constexpr const char *monthsChinese[] = {u8"一月", u8"二月", u8"三月", u8"四月",
        u8"五月", u8"六月", u8"七月", u8"八月", u8"九月", u8"十月", u8"十一月", u8"十二月"};
    char title[40];
    std::snprintf(title, sizeof title, "%02d", month.month);
    text(c, {32, 122, 100, 74}, title, 76, Align::Left, 0, false, CalendarNumbers76);
    text(c, {132, 128, 257, 31}, months[month.month - 1], 23, Align::Left, 0, true, OpenSansUiFont, 2);
    std::snprintf(title, sizeof title, "%04d / %s", month.year, monthsChinese[month.month - 1]);
    text(c, {132, 158, 257, 25}, title, 19, Align::Left, 5);
    arrow(c, Previous, -1, adjacentMonth(month, -1, target));
    arrow(c, Next, 1, adjacentMonth(month, 1, target));
    button(c, Today, u8"回到今天", today.year != 0);

    constexpr const char *weekdays[] = {"MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"};
    c.fill({Grid.x, 197, Grid.w, 1}, 10);
    for (int column = 0; column < DaysPerWeek; ++column)
        text(c, {Grid.x + column * CellWidth, 201, CellWidth, 16},
             weekdays[column], 13, Align::Center, 6, false, OpenSansUiFont, 1);

    MonthGrid grid;
    if (buildMonthGrid(month, grid)) {
        for (int i = 0; i < GridSize; ++i) {
            const auto &cell = grid.cells[i];
            const int x = Grid.x + i % DaysPerWeek * CellWidth;
            const int y = Grid.y + i / DaysPerWeek * CellHeight;
            const bool isToday = sameDate(cell.date, today);
            const bool isSelected = sameDate(cell.date, selected);
            const uint8_t ink = isSelected ? 15 : cell.relation == MonthRelation::Current ? 2 : 10;
            const int center = x + CellWidth / 2;
            if (isSelected)
                circle(c, center, y + 17, 16, true, 0);
            else if (isToday)
                circle(c, center, y + 17, 16, false, 2);
            char day[3];
            std::snprintf(day, sizeof day, "%d", cell.date.day);
            text(c, {x, y + 3, CellWidth, 29}, day, 25, Align::Center, ink, false, OpenSansUiFont);
            if (view.marks && view.marks->marks[i])
                circle(c, center, y + 36, 2, true, 0);
        }
    } else {
        text(c, {Grid.x, Grid.y + 28, Grid.w, 36}, u8"超出月份网格范围", 22);
    }

    if (!today.year)
        text(c, {Margin, 462, Grid.w, 24}, u8"时钟不可用", 16, Align::Left, 5);
    eventPanel(c, view, selected);
}

bool moveEvents(State &state, int delta, const CalendarEvents::Result *list) {
    if (!list || list->key.offset != state.offset)
        return false;
    const int next = state.offset + delta * CalendarEvents::Rows;
    if (next < 0 || (delta > 0 && next >= int(list->total)))
        return false;
    state.offset = next;
    return true;
}

bool tap(State &state, int x, int y, const RtcReading &rtc, const CalendarEvents::Result *list) {
    const auto today = Services::localDate(rtc);
    reconcile(state, rtc);
    const auto month = shownMonth(state, today);
    if (Today.contains(x, y)) {
        if (!today.year || (month.year == today.year && month.month == today.month &&
                            sameDate(state.selected, today) && !state.offset))
            return false;
        state.month = monthOf(today);
        state.selected = today;
        state.offset = 0;
        return true;
    }
    const int delta = Previous.contains(x, y) ? -1 : Next.contains(x, y) ? 1 : 0;
    if (delta) {
        YearMonth target;
        if (!adjacentMonth(month, delta, target))
            return false;
        state.month = target;
        state.selected = {target.year, target.month, std::min(
            state.selected.day ? state.selected.day : 1, daysInMonth(target))};
        state.offset = 0;
        return true;
    }
    if (PrevEvents.contains(x, y) || NextEvents.contains(x, y))
        return moveEvents(state, PrevEvents.contains(x, y) ? -1 : 1, list);

    // Interpret grid taps against the visible frame while the next frame is pending.
    const auto visible = state.presented.year ? state.presented : month;
    MonthGrid grid;
    if (!Grid.contains(x, y) || !buildMonthGrid(visible, grid))
        return false;
    const auto &cell = grid.cells[(y - Grid.y) / CellHeight * DaysPerWeek + (x - Grid.x) / CellWidth];
    auto target = visible;
    if (cell.relation != MonthRelation::Current && browsable(monthOf(cell.date)))
        target = monthOf(cell.date);
    if (sameDate(state.selected, cell.date) && target.year == month.year && target.month == month.month &&
        !state.offset)
        return false;
    state.month = target;
    state.selected = cell.date;
    state.offset = 0;
    return true;
}

void remember(State &state, const RtcReading &rtc) {
    state.presented = shownMonth(state, Services::localDate(rtc));
}
} // namespace CalendarPage
