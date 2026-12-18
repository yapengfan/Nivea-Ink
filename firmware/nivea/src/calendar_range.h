#pragma once
#include "calendar_events.h"
#include "clock_format.h"
#include "receiver.h"
#include <algorithm>
#include <new>

namespace CalendarEvents {
inline bool readRangeValue(const Sync::V &d, Request key, Result &out) {
    if (!d.IsObject() || d.MemberCount() != 11)
        return false;
    const auto match = [&](const char *k, int value) {
        return d.HasMember(k) && d[k].IsInt() && d[k].GetInt() == value;
    };
    const char *required[] = {"timezone", "state", "scope", "updatedAt", "counts", "total", "events"};
    for (const char *field : required)
        if (!d.HasMember(field))
            return false;
    if (!match("version", 1) || !match("first", key.first) || !match("day", key.day) ||
        !match("offset", key.offset) || key.day < key.first ||
        int64_t(key.day) - key.first >= Gregorian::GridSize || key.offset < 0 ||
        key.offset % Rows || key.offset >= MaxEvents || d["timezone"] != "Asia/Shanghai")
        return false;
    const auto &scope = d["scope"];
    if (!scope.IsString() || scope.GetStringLength() != 32 ||
        std::strspn(scope.GetString(), "0123456789abcdef") != 32)
        return false;
    const auto &state = d["state"];
    const Status status = state == "ready" ? Status::Ready : state == "empty" ? Status::Empty :
                          state == "cached" ? Status::Cached : state == "unconfigured" ?
                          Status::Unconfigured : state == "error" ? Status::Error : Status::Loading;
    if (status == Status::Loading)
        return false;
    const bool hasData = status == Status::Ready || status == Status::Empty || status == Status::Cached;
    const auto &at = d["updatedAt"], &counts = d["counts"], &total = d["total"], &events = d["events"];
    if (!total.IsUint() || total.GetUint() > MaxEvents || !counts.IsArray() ||
        counts.Size() != (hasData ? Gregorian::GridSize : 0) || !events.IsArray() ||
        (!hasData && (total.GetUint() || !at.IsNull())) ||
        (status == Status::Ready && !total.GetUint()) || (status == Status::Empty && total.GetUint()))
        return false;
    const unsigned count = total.GetUint(), offset = unsigned(key.offset);
    if (events.Size() != (count > offset ? std::min(unsigned(Rows), count - offset) : 0))
        return false;
    if (hasData) {
        if (!at.IsString() || std::strlen(at.GetString()) != at.GetStringLength() ||
            (out.updatedAt = Sync::timestampMs(at.GetString())) == Sync::UnknownTime)
            return false;
        for (unsigned i = 0; i < counts.Size(); ++i) {
            if (!counts[i].IsUint() || counts[i].GetUint() > MaxEvents)
                return false;
            out.marks[i] = counts[i].GetUint() != 0;
        }
        if (counts[unsigned(key.day - key.first)].GetUint() != count)
            return false;
    }
    for (unsigned i = 0; i < events.Size(); ++i) {
        const auto &row = events[i];
        if (!row.IsObject() || row.MemberCount() != 5 || !row.HasMember("title") ||
            !row.HasMember("allDay") || !row.HasMember("spans") || !row.HasMember("start") ||
            !row.HasMember("end"))
            return false;
        const auto &title = row["title"];
        if (!title.IsString() || !title.GetStringLength() || title.GetStringLength() > TitleBytes ||
            std::strlen(title.GetString()) != title.GetStringLength() ||
            !row["allDay"].IsBool() || !row["spans"].IsBool())
            return false;
        Event &event = out.rows[i];
        event.allDay = row["allDay"].GetBool();
        event.spans = row["spans"].GetBool();
        if (event.allDay && (!row["start"].IsNull() || !row["end"].IsNull()))
            return false;
        if (!event.allDay && !event.spans && (row["start"].IsNull() || row["end"].IsNull()))
            return false;
        const auto minute = [](const Sync::V &v, int max, int16_t &dest) {
            if (!v.IsNull() && (!v.IsInt() || v.GetInt() < 0 || v.GetInt() > max))
                return false;
            dest = v.IsNull() ? -1 : int16_t(v.GetInt());
            return true;
        };
        if (!minute(row["start"], 1439, event.start) || !minute(row["end"], 1440, event.end))
            return false;
        std::memcpy(event.title, title.GetString(), title.GetStringLength() + 1);
    }
    out.key = key;
    out.status = status;
    out.total = count;
    out.count = uint8_t(events.Size());
    std::memcpy(out.scope, scope.GetString(), sizeof out.scope);
    return true;
}
inline bool readRange(const char *body, size_t size, Request key, Result &out) try {
    if (!body || !size || size > MaxBody || std::memchr(body, 0, size))
        return false;
    Sync::Pool pool(MaxBody);
    Sync::Doc d(&pool);
    d.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(body, size);
    return !d.HasParseError() && readRangeValue(d, key, out);
} catch (const std::bad_alloc &) {
    return false;
}
} // namespace CalendarEvents
