#pragma once
#include "clock_format.h"
#include <rapidjson/document.h>

namespace Sync {
constexpr int UsageTodayMaxBody = 512;
struct UsageObservation {
    int64_t tokens = -1;
    int64_t observedAt = UnknownTime;
    int64_t dayStart = UnknownTime;

    UsageObservation() = default;
    UsageObservation(int64_t tokens, int64_t observedAt, int64_t dayStart)
        : tokens(tokens), observedAt(observedAt), dayStart(dayStart) {}

    bool validAt(int64_t now) const {
        return tokens >= 0 && now >= observedAt && now >= dayStart &&
               now < dayStart + Day && now - observedAt < 30 * 60000LL;
    }
};

template<class Json>
inline UsageObservation usageObservationValue(const Json &json) {
    if (!json.IsObject() || json.MemberCount() != 5 ||
        !json.HasMember("tokens") || !json["tokens"].IsUint64() ||
        json["tokens"].GetUint64() > 9007199254740991ULL ||
        !json.HasMember("source") || !json["source"].IsString() || json["source"] != "local" ||
        !json.HasMember("timezone") || !json["timezone"].IsString() || json["timezone"] != "UTC" ||
        !json.HasMember("date") || !json["date"].IsString() || json["date"].GetStringLength() != 10 ||
        !json.HasMember("observedAt") || !json["observedAt"].IsString())
        return {};
    const auto &timestamp = json["observedAt"];
    if (std::strlen(timestamp.GetString()) != timestamp.GetStringLength())
        return {};
    const auto day = civil(json["date"].GetString());
    const auto at = timestampMs(timestamp.GetString());
    if (day == UnknownTime || at == UnknownTime || at < day * Day || at >= (day + 1) * Day)
        return {};
    return {json["tokens"].GetInt64(), at, day * Day};
}
inline UsageObservation parseUsageObservation(const char *body, size_t length) {
    if (!body || !length || length > UsageTodayMaxBody || std::memchr(body, 0, length))
        return {};
    // Keep the common five-field response within a small task-stack arena.
    alignas(void *) char arena[1024];
    rapidjson::MemoryPoolAllocator<> pool(arena, sizeof arena);
    rapidjson::Document json(&pool);
    json.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(body, length);
    return json.HasParseError() ? UsageObservation{} : usageObservationValue(json);
}
} // namespace Sync
