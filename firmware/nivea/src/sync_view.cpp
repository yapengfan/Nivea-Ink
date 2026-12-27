#include <algorithm>
#include "sync_view.h"
#include <cstdio>
#include <cstring>
namespace Sync {
namespace {
const char *str(const V &v, const char *fallback = nullptr) {
    return v.IsString() ? v.GetString() : fallback;
}
Text displayText(const V &v, Text fallback = {}) {
    return v.IsString() ? Text(v.GetString(), v.GetStringLength()) : fallback;
}
int64_t num(const V &v) { return v.IsNumber() ? int64_t(v.GetDouble()) : -1; }
void metric(char *out, size_t n, const V &data, const char *key) {
    if (data.HasMember(key) && data[key].IsNumber())
        snprintf(out, n, "%.0f", data[key].GetDouble());
    else
        snprintf(out, n, "—");
}
const V *data(const Receiver &r, Slot s) {
    return r.entries[s].packet ? &(*r.entries[s].packet)["data"] : nullptr;
}
void status(char *out, size_t size, const Receiver &r, Slot s, int64_t now) {
    if (!r.entries[s].packet) {
        snprintf(out, size, "No data");
        return;
    }
    auto &p = *r.entries[s].packet;
    char local[16];
    beijingTime(p["updatedAt"].GetString(), local);
    snprintf(out, size, "%s / updated %s UTC+8", label(r.quality(s, now)), local);
}
} // namespace
bool Projection::updateUsageToday(ProductData &ui, const Receiver &r,
                                  const UsageObservation &observation, int64_t now) {
    int64_t tokens = -1;
    if (observation.validAt(now) && r.currentDay(Usage, now)) {
        const auto &d = *data(r, Usage);
        if (d["today"].IsNull() && (d["timezone"] == "UTC" || d["timezone"] == "Etc/UTC"))
            tokens = observation.tokens;
    }
    if (tokens == ui.localTodayTokens)
        return false;
    ui.localTodayTokens = tokens;
    return true;
}
bool Projection::updateReset(ProductData &ui, const Receiver &r, int64_t now, bool notify) {
    ResetReading reading;
    const auto &entry = r.entries[Quota];
    const auto quality = r.quality(Quota, now);
    const auto *quota = data(r, Quota);
    if (quota) {
        const auto &five = (*quota)["fiveHour"];
        // V1 keeps both window objects. A null reset alone does not remove a window.
        reading.weeklyOnly = five["remainingPercent"].IsNull() && five["resetAt"].IsNull() &&
                             (*quota)["weekly"]["remainingPercent"].IsNumber();
    }
    if (quota && now != UnknownTime && entry.at <= now + 120000 &&
        (quality == Quality::Live || quality == Quality::Cached)) {
        const auto &reset = (*quota)[reading.weeklyOnly ? "weekly" : "fiveHour"]["resetAt"];
        if (reset.IsString()) {
            const int64_t target = timestampMs(reset.GetString());
            if (target != UnknownTime) {
                const auto local = target + 8 * 3600000LL;
                const auto timeOfDay = (local % Day + Day) % Day;
                reading.localMinute = int(timeOfDay / 60000);
                if (reading.weeklyOnly)
                    reading.localDay = int32_t((local - timeOfDay) / Day);
                reading.remainingMinutes = target > now ? (target - now + 59999) / 60000 : 0;
                reading.cached = quality == Quality::Cached;
            }
        }
    }
    const auto &old = ui.nextReset;
    if (old.localMinute != reading.localMinute || old.remainingMinutes != reading.remainingMinutes ||
        old.cached != reading.cached || old.weeklyOnly != reading.weeklyOnly ||
        old.localDay != reading.localDay) {
        ui.nextReset = reading;
        if (notify)
            ui.changed(Page::Overview, RefreshSource::QuotaReset);
        return true;
    }
    return false;
}
void Projection::updateUpcoming(ProductData &ui, const Receiver &r, int64_t now) {
    ui.nextAgenda = {};
    ui.nextAgendaAt = UnknownTime;
    ui.nextAgendaTime = nullptr;
    const auto &entry = r.entries[Calendar];
    const auto quality = r.quality(Calendar, now);
    if (calendarSnapshot.reason == CalendarReason::Unconfigured || !entry.packet ||
        !r.currentDay(Calendar, now) ||
        (quality != Quality::Live && quality != Quality::Cached))
        return;

    if (calendarSnapshot.at == entry.at && calendarSnapshot.nextStart > now) {
        ui.nextAgendaAt = calendarSnapshot.nextStart;
        ui.nextAgenda = Text(calendarSnapshot.title, calendarSnapshot.titleSize);
    }
    for (const auto &row : (*entry.packet)["data"]["events"].GetArray()) {
        if (row["allDay"].GetBool())
            continue;
        const auto start = timestampMs(row["startAt"].GetString());
        if (start > now && (!ui.nextAgenda || start < ui.nextAgendaAt)) {
            ui.nextAgendaAt = start;
            ui.nextAgenda = displayText(row["title"]);
        }
    }
    if (ui.nextAgenda) {
        beijingTimeMs(ui.nextAgendaAt, nextAgendaTime);
        ui.nextAgendaTime = nextAgendaTime;
    }
}
bool Projection::update(ProductData &ui, const Receiver &r, int64_t now, bool notifyReset) {
    const bool resetChanged = updateReset(ui, r, now, notifyReset);
    beijingTime(r.entries[Quota].packet ? (*r.entries[Quota].packet)["updatedAt"].GetString() : nullptr, quotaTime);
    ui.quotaStamp = r.entries[Quota].packet ? quotaTime : nullptr;
    ui.quotaQuality = r.entries[Quota].packet ? label(r.quality(Quota, now)) : "no_data";
    ui.phoneData = r.entries[PhoneMusic].packet != nullptr;
    auto &u = ui.usage;
    u = ::Usage{};
    if (auto d = data(r, Quota)) {
        auto &a = (*d)["fiveHour"]["remainingPercent"], &b = (*d)["weekly"]["remainingPercent"];
        u.fiveHour = a.IsNumber() ? a.GetDouble() : -1;
        u.weekly = b.IsNumber() ? b.GetDouble() : -1;
    }
    if (auto d = data(r, Usage)) {
        u.lifetime = num((*d)["accountTotal"]);
        if (r.currentDay(Usage, now)) {
            u.today = num((*d)["today"]);
            u.yesterday = num((*d)["yesterday"]);
            u.sevenDays = num((*d)["last7Days"]);
            for (unsigned i = 0; i < 7; ++i) {
                auto &row = (*d)["dailyLast7Days"][i];
                u.daily[i].date = str(row["date"]);
                u.daily[i].tokens = num(row["tokens"]);
            }
        }
    }
    ui.messages = nullptr;
    ui.messageCount = 0;
    ui.currentTask = {};
    if (auto d = data(r, Feed)) {
        ui.currentTask = displayText((*d)["currentTask"]);
        for (auto &row : (*d)["messages"].GetArray()) {
            messages[ui.messageCount++] = {
                displayText(row["taskTitle"], ui.currentTask ? ui.currentTask : Text("Codex task")),
                displayText(row["kind"]), displayText(row["summary"]), displayText(row["summary"]),
                displayText(row["id"]), displayText(row["occurredAt"])};
        }
        ui.messages = messages;
    }
    auto selected = r.music(now);
    const auto notice = [&](Slot s) -> const char * {
        if (s == Count) return nullptr;
        const auto state = r.quality(s, now);
        return state == Quality::Stale ? u8"已过期" : state == Quality::Cached ? u8"缓存" : nullptr;
    };
    ui.notices.usage = notice(Usage);
    ui.notices.feed = notice(Feed);
    ui.notices.music = notice(selected);
    ui.notices.github = notice(GitHub);
    ui.music = Music{};
    if (selected != Count) {
        auto &p = *r.entries[selected].packet;
        auto &d = p["data"];
        auto &t = d["track"];
        ui.music.title = t.IsNull() ? Text(u8"暂无播放") : displayText(t["title"]);
        ui.music.artist = t.IsNull() ? Text{} : displayText(t["artist"]);
        ui.music.playback = str(d["playbackState"]);
        ui.music.source = displayText(p["provider"]);
        status(music, sizeof music, r, selected, now);
    } else
        snprintf(music, sizeof music, "No media source");
    const auto agendaQuality = r.quality(Calendar, now);
    ui.agenda = r.selected(Calendar) ? u8"等待日程数据" : nullptr;
    ui.agendaNotice = nullptr;
    if (r.selected(Calendar)) {
        if (calendarSnapshot.reason == CalendarReason::Unconfigured)
            ui.agenda = u8"日历来源未配置";
        else if (calendarSnapshot.reason == CalendarReason::ReadError) {
            ui.agenda = u8"日历读取失败";
            ui.agendaNotice = u8"读取失败";
        }
    }
    if (agendaQuality == Quality::Live && r.entries[Calendar].packet &&
        (*r.entries[Calendar].packet)["source"] == "phone")
        ui.agendaNotice = u8"手机";
    if (!ui.agendaNotice && agendaQuality == Quality::Cached)
        ui.agendaNotice = u8"缓存";
    if (agendaQuality == Quality::Stale)
        ui.agendaNotice = u8"已过期";
    ui.weather = r.selected(Weather) ? "Awaiting weather data" : nullptr;
    ui.weatherPlace = {};
    ui.weatherCondition = nullptr;
    ui.weatherMetrics[0] = ui.weatherMetrics[1] = ui.weatherStamp = nullptr;
    ui.forecastCount = 0;
    if (auto d = data(r, Weather)) {
        const auto &packet = *r.entries[Weather].packet;
        ui.weatherPlace = displayText(packet["location"]["name"]);
        ui.weatherCondition = str((*d)["conditionCode"]);
        snprintf(weather, sizeof weather, u8"%.1f ℃", (*d)["temperatureC"].GetDouble());
        ui.weather = weather;
        const char *keys[] = {"apparentTemperatureC", "relativeHumidity", "windSpeedKph",
                              "precipitationProbability", "todayHighC", "todayLowC"};
        char values[6][12];
        for (int i = 0; i < 6; ++i) metric(values[i], sizeof values[i], *d, keys[i]);
        snprintf(weatherMetrics[0], sizeof weatherMetrics[0], u8"体感 %s ℃   湿度 %s%%   风速 %s km/h",
                 values[0], values[1], values[2]);
        snprintf(weatherMetrics[1], sizeof weatherMetrics[1], u8"降水 %s%%   最高 %s ℃   最低 %s ℃",
                 values[3], values[4], values[5]);
        ui.weatherMetrics[0] = weatherMetrics[0];
        ui.weatherMetrics[1] = weatherMetrics[1];
        char observed[16];
        beijingTimeMs(r.entries[Weather].at, observed);
        const char *warn = notice(Weather);
        std::snprintf(weatherStamp, sizeof weatherStamp, "%s %s", warn ? warn : u8"更新", observed);
        ui.weatherStamp = weatherStamp;
        if (packet.HasMember("forecast")) {
            for (const auto &day : packet["forecast"]["days"].GetArray()) {
                auto i = ui.forecastCount++;
                char high[12], low[12], rain[12];
                metric(high, sizeof high, day, "highC");
                metric(low, sizeof low, day, "lowC");
                metric(rain, sizeof rain, day, "precipitationProbability");
                snprintf(forecastRange[i], sizeof forecastRange[i], "%s / %s ℃", high, low);
                snprintf(forecastRain[i], sizeof forecastRain[i], u8"降水 %s%%", rain);
                auto &out = ui.forecast[i];
                out.date = day["date"].GetString() + 5;
                out.code = str(day["conditionCode"]);
                out.description = displayText(day["conditionText"]);
                out.range = forecastRange[i];
                out.rain = forecastRain[i];
            }
        }
    }
    ui.events = nullptr;
    ui.eventCount = 0;
    const auto *calendarData = data(r, Calendar);
    if (calendarData && calendarSnapshot.reason != CalendarReason::Unconfigured) {
        const auto &rows = (*calendarData)["events"];
        if (!r.currentDay(Calendar, now)) {
            ui.agenda = now == UnknownTime ? u8"等待有效设备日期" : u8"等待今日日程";
        } else if (rows.Empty()) {
            if (agendaQuality == Quality::Live && calendarSnapshot.reason != CalendarReason::ReadError)
                ui.agenda = u8"暂无日程";
            else if (agendaQuality == Quality::Cached)
                ui.agenda = calendarSnapshot.reason == CalendarReason::ReadError
                    ? u8"日历读取失败 · 缓存为空" : u8"暂无日程 · 缓存";
            else
                ui.agenda = u8"日程已过期";
        } else {
            constexpr int64_t DayMs = 86400000;
            constexpr int64_t offsetMs = 28800000; // Display clock only. Packet day validation stays source-local.
            for (const auto &row : rows.GetArray()) {
                int16_t minute = -1;
                if (!row["allDay"].GetBool()) {
                    auto stamp = timestampMs(row["startAt"].GetString()) + offsetMs;
                    if (stamp / DayMs == (now + offsetMs) / DayMs)
                        minute = int16_t((stamp % DayMs) / 60000);
                    else
                        minute = -2; // A timed event starts on a different day.
                }
                events[ui.eventCount++] = {displayText(row["title"]), minute};
            }
            ui.events = events;
        }
    }
    updateUpcoming(ui, r, now);
    ui.github = {};
    ui.footer[int(Page::GitHub)] = nullptr;
    if (auto d = data(r, GitHub)) {
        auto &github = ui.github;
        github.account = displayText((*d)["account"]);
        github.state = str((*d)["state"]);
        github.owned = num((*d)["owned"]);
        github.stars = num((*d)["stars"]);
        github.forks = num((*d)["forks"]);
        github.partial = (*d)["partial"].GetBool();
        github.rows = repos;
        for (const auto &row : (*d)["repositories"].GetArray()) {
            repos[github.count++] = {displayText(row["id"]), displayText(row["description"]),
                displayText(row["language"]), displayText(row["activityAt"]),
                displayText(row["commit"]), displayText(row["release"]), num(row["stars"]),
                num(row["forks"])};
        }
        const auto &entry = r.entries[GitHub];
        // Show the material snapshot time. Identical upstream observations only
        // renew the receiver's freshness watermark.
        char lastChange[16];
        beijingTimeMs(entry.contentAt, lastChange);
        snprintf(githubFooter, sizeof githubFooter, "GitHub REST / %s / Snapshot %s UTC+8",
                 github.count || !strcmp(github.state, "ready") ? label(r.quality(GitHub, now)) : "no_data", lastChange);
        ui.footer[int(Page::GitHub)] = githubFooter;
    }
    ui.news = NewsData{};
    const auto &newsEntry = r.entries[News];
    if (newsEntry.packet) {
        for (const auto &row : (*newsEntry.packet)["items"].GetArray()) {
            auto field = [&](const char *key) { return row.HasMember(key) ? displayText(row[key]) : Text(); };
            newsRows[ui.news.count++] = {field("title"), field("source"), field("category"),
                                        field("summary"), field("url"), field("language"),
                                        row.HasMember("publishedAt") ? str(row["publishedAt"]) : nullptr};
        }
        ui.news.rows = newsRows;
        ui.news.cached = r.quality(News, now) == Quality::Cached;
        if (newsEntry.at != UnknownTime) {
            beijingTimeMs(newsEntry.at, newsUpdated);
            ui.news.updatedAt = newsUpdated;
        }
    }
    const char *const newsStates[] = {u8"尚未获取新闻", u8"新闻源未配置", u8"等待新闻同步", u8"新闻已同步",
                                     u8"暂无新闻", u8"部分来源失败", u8"新闻源获取失败", u8"新闻配置异常"};
    const char *const newsFaults[] = {nullptr, u8"网络连接失败", u8"Bridge 不可用",
                                     u8"Bridge 尚未提供新闻", u8"新闻数据异常"};
    const auto *fault = newsFaults[int(r.newsFault)];
    ui.news.status = fault ? fault :
        (r.newsState == NewsState::Ready && ui.news.count ? nullptr : newsStates[int(r.newsState)]);
    const auto q = [&](Slot s) { return r.entries[s].packet ? label(r.quality(s, now)) : "no_data"; };
    snprintf(overview, sizeof overview, "Quota %s  Usage %s  Feed %s  Music %s", q(Quota), q(Usage),
             q(Feed), selected == Count ? "no_data" : q(selected));
    status(feed, sizeof feed, r, Feed, now);
    if (r.entries[Calendar].packet) {
        char observed[16];
        beijingTimeMs(r.entries[Calendar].at, observed);
        snprintf(today, sizeof today, "Calendar %s / %s UTC+8    Weather %s",
                 q(Calendar), observed, q(Weather));
    } else
        snprintf(today, sizeof today, "Calendar %s    Weather %s", q(Calendar), q(Weather));
    ui.footer[int(Page::Overview)] = overview;
    ui.footer[int(Page::Feed)] = feed;
    ui.footer[int(Page::Music)] = music;
    ui.footer[int(Page::Today)] = today;
    return resetChanged;
}
} // namespace Sync
