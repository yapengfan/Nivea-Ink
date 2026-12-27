#pragma once
#include "canvas.h"
#include "navigation.h"
#include "resources.h"
#include "services.h"
#include "focus.h"
#include "battery.h"

// Borrowed immutable snapshots. Producers retain storage until the next update.
// -1 means unavailable; zero is a real, reportable value.
struct DayUsage {
    const char *date = nullptr;
    int64_t tokens = -1;
};
struct Usage {
    double fiveHour = -1, weekly = -1;
    int64_t yesterday = -1, today = -1, sevenDays = -1, lifetime = -1;
    DayUsage daily[7]{};
};
struct ResetReading {
    int localMinute = -1; // Minute of day in UTC+8. -1 means unavailable.
    int64_t remainingMinutes = -1; // Zero is due; positive values round up.
    bool cached = false;
    bool weeklyOnly = false; // A missing five-hour window, not a zero balance.
    int32_t localDay = 0;    // UTC+8 day number for a valid weekly reset.
};
struct Message {
    Text task, status, summary, detail;
    Text id, occurredAt;
};
struct Music {
    Text title, artist;
    const char *playback = nullptr;
    Text source;
};
constexpr int MaxAgendaEntries = 64;
struct AgendaItem {
    Text title;
    int16_t minute; // Beijing display minute, or -1 for an all-day event.
};
constexpr unsigned MaxRepositories = 8;
struct Repository {
    Text id, description, language, activityAt, commit, release;
    int64_t stars = -1, forks = -1;
    Repository() = default;
    Repository(Text id, Text desc, Text lang, Text activity, Text commit, Text release,
               int64_t stars, int64_t forks)
        : id(id), description(desc), language(lang), activityAt(activity), commit(commit),
          release(release), stars(stars), forks(forks) {}
};
struct GitHubData {
    Text account;
    const char *state = "unconfigured";
    const Repository *rows = nullptr;
    int count = 0;
    int64_t owned = -1, stars = -1, forks = -1;
    bool partial = false;
};
struct ForecastDay {
    const char *date = nullptr;
    const char *code = nullptr;
    Text description;
    const char *range = nullptr, *rain = nullptr;
};
constexpr int MaxNewsItems = 20;
struct NewsItem {
    Text title, source, category, summary, url, language;
    const char *publishedAt;
};
struct NewsData {
    const NewsItem *rows = nullptr;
    int count = 0;
    const char *status = nullptr, *updatedAt = nullptr;
    bool cached = false;
};
enum class RefreshSource : uint16_t {
    Boot = 1u << 0, Button = 1u << 1, Navigation = 1u << 2, Touch = 1u << 3,
    Rtc = 1u << 4, FocusTick = 1u << 5, FocusCommand = 1u << 6,
    SyncBatch = 1u << 7, Link = 1u << 8, CalendarRange = 1u << 9,
    QuotaReset = 1u << 10, Maintenance = 1u << 11, Other = 1u << 12, Battery = 1u << 13
};

struct ProductData {
    Battery::Reading battery;
    Focus::View focus;
    NewsData news;
    ResetReading nextReset;
    GitHubData github;
    const char *githubCache = "RAM only";
    const char *cacheMount = "Not checked";
    unsigned nvsFreeEntries = 0;
    Usage usage;
    int64_t localTodayTokens = -1;
    const Message *messages = nullptr;
    int messageCount = 0;
    Text currentTask;
    const char *quotaQuality = nullptr;
    bool phoneData = false;
    Music music;
    const char *quotaStamp = nullptr;
    // Source state belongs beside the affected content. Detailed diagnostics
    // remain available to host checks without driving the page footer.
    struct Notices {
        const char *usage = nullptr, *feed = nullptr, *music = nullptr, *github = nullptr;
    } notices;
    const char *footer[int(Page::Count)]{};
    const char *wifi = "Not configured", *bridge = "Not connected";
    const char *bleStatus = "Not initialized";
    const char *powerMode = "--", *buildStamp = "--";
    unsigned cpuMHz = 0, flashBytes = 0, psramBytes = 0;
    const char *agenda = nullptr, *weather = nullptr;
    Text nextAgenda;
    int64_t nextAgendaAt = 0;
    const char *nextAgendaTime = nullptr;
    const char *agendaNotice = nullptr;
    Text weatherPlace;
    const char *weatherCondition = nullptr;
    const char *weatherMetrics[2]{};
    const char *weatherStamp = nullptr;
    ForecastDay forecast[5]{};
    int forecastCount = 0;
    const AgendaItem *events = nullptr;
    int eventCount = 0;
    const CalendarEvents::Cache *calendarEvents = nullptr;
    bool calendarEventsConfigured = false;
    uint32_t calendarNow = 0;
    const ArtResources *art = nullptr;
    size_t portraitIndex = 0;
    RtcReading rtc;
    bool busReady = false, touchReady = false, localRefresh = false;
    unsigned internalFree = 0, spiramFree = 0, refreshes = 0;
    unsigned internalMin = 0, spiramMin = 0, internalBlock = 0, spiramBlock = 0;
    unsigned fsFree = 0, queued = 0, queuePeak = 0, restored = 0, displayFaults = 0;
    bool fsMounted = false, nvsCache = false;
    bool memorySampled = false;
    const char *log[6]{};
    unsigned logCount = 0;
    uint32_t revision[int(Page::Count)]{};
    uint16_t refreshSources[int(Page::Count)]{};
    void changed(Page p, RefreshSource source = RefreshSource::Other) {
        ++revision[int(p)];
        refreshSources[int(p)] |= uint16_t(source);
    }
    void record(const char *message);
};
constexpr Box ResetBox{662, 413, 266, 73};
constexpr Box ClockBox{32, 157, 268, 69};
constexpr Box BatteryHeaderBox{720, 16, 128, 24};
void drawResetUpdate(Canvas &, const ProductData &);
void drawClockUpdate(Canvas &, const ProductData &);
void drawBatteryUpdate(Canvas &, const Navigation &, const ProductData &);
void drawOverviewPortrait(Canvas &, const ProductData &);
void drawBatteryHeader(Canvas &, Battery::Reading);
void drawPage(Canvas &canvas, const Navigation &nav, const ProductData &data);
void reconcileDetails(Navigation &, const ProductData &);
void rememberPresentedRows(Navigation &, const ProductData &);
bool interact(Navigation &nav, Gesture event, const ProductData &data);
Focus::Command focusAction(Gesture event, const Focus::View &view);
