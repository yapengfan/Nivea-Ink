#pragma once
#include "deadline.h"
#include <stdint.h>
#include "calendar_page.h"
enum class Section { Work, Life, System };
enum class Page {
    Overview,
    Feed,
    Music,
    GitHub,
    Today,
    Calendar,
    Focus,
    News,
    Device,
    Connections,
    Hardware,
    Display,
    Maintenance,
    Count
};
struct Route {
    Section section;
    const char *name;
};
extern const Route Routes[static_cast<int>(Page::Count)];

struct Navigation {
    Page page = Page::Overview;
    CalendarPage::State calendar;
    int scroll = 0;
    int detail = -1;
    // Protocol IDs have at most 96 Unicode codepoints, four bytes each.
    static constexpr unsigned FeedIdBytes = 384;
    struct PresentedRow {
        char data[FeedIdBytes]{};
        unsigned size = 0;
    };
    char detailId[FeedIdBytes]{};
    unsigned detailIdSize = 0;
    bool presentedList = false;
    PresentedRow presentedRows[4]{};
    Section section() const { return Routes[int(page)].section; }
    void open(Page dest) {
        page = dest;
        scroll = 0;
        detail = -1;
        detailIdSize = 0;
        presentedList = false;
    }
    void advanceSection();
    bool adjacent(int delta);
    bool moveScroll(int delta, int limit);
};

enum class GestureKind { None, Tap, Left, Right, Up, Down };
struct Gesture {
    GestureKind kind;
    int x, y;
};
class GestureReader {
  public:
    Gesture sample(unsigned count, int x, int y, uint32_t now);
    void cancel() {
        if (active)
            blocked = true;
    }

  private:
    bool active = false, blocked = false;
    int startX = 0, startY = 0, lastX = 0, lastY = 0, maxTravel = 0;
    uint32_t startTime = 0;
};
class RefreshGate {
  public:
    uint32_t nextWaitMs(uint32_t now) const { return drawn ? Deadline::after(now, last, 330) : 0; }
    bool allows(uint32_t now) const { return !nextWaitMs(now); }
    void presented(uint32_t now) {
        drawn = true;
        last = now;
    }

  private:
    bool drawn = false;
    uint32_t last = 0;
};
