#pragma once
#include "receiver.h"
#include "calendar_snapshot.h"
#include "pages.h"
#include "usage_today.h"
namespace Sync {
// All borrowed pointers are rebound on the application thread immediately after acceptance.
struct Projection {
    Message messages[32]{};
    Repository repos[MaxRepositories]{};
    char githubFooter[96]{};
    AgendaItem events[MaxAgendaEntries]{};
    CalendarSnapshot calendarSnapshot;
    NewsItem newsRows[MaxNewsItems]{};
    char newsUpdated[16]{};
    char nextAgendaTime[16]{};
    char quotaTime[16]{};
    char weatherMetrics[2][96]{}, weatherStamp[64]{};
    char forecastRange[5][32]{}, forecastRain[5][24]{};
    char overview[128]{}, feed[96]{}, music[96]{}, today[96]{}, weather[64]{};
    void update(ProductData &, const Receiver &, int64_t now, bool notifyReset = true);
    void updateUpcoming(ProductData &, const Receiver &, int64_t now);
    void updateReset(ProductData &, const Receiver &, int64_t now, bool notify = true);
    bool updateUsageToday(ProductData &, const Receiver &, const UsageObservation &, int64_t now);
};
} // namespace Sync
