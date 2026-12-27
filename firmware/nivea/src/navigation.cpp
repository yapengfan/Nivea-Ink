#include "navigation.h"
#include <algorithm>
#include <cstdlib>
const Route Routes[] = {
    {Section::Work, "Overview"},   {Section::Work, "Codex feed"}, {Section::Work, "Music"},
    {Section::Work, "GitHub"},     {Section::Life, "Today"},      {Section::Life, "Calendar"},
    {Section::Life, "Focus"},      {Section::Life, "News"},       {Section::System, "Device"},
    {Section::System, "Connections"},
    {Section::System, "Hardware"}, {Section::System, "Display"},  {Section::System, "Maintenance"}};
void Navigation::advanceSection() {
    switch (section()) {
    case Section::Work:
        open(Page::Today);
        break;
    case Section::Life:
        open(Page::Device);
        break;
    case Section::System:
        open(Page::Overview);
        break;
    }
}
bool Navigation::adjacent(int delta) {
    if (delta != -1 && delta != 1)
        return false;
    const auto group = section();
    const auto inGroup = [group](int index) {
        return index >= 0 && index < int(Page::Count) && Routes[index].section == group;
    };
    int target = int(page) + delta;
    if (!inGroup(target)) {
        // At an edge, follow this section's contiguous routes to the opposite edge.
        target = int(page);
        while (inGroup(target - delta))
            target -= delta;
        if (target == int(page))
            return false;
    }
    open(Page(target));
    return true;
}
bool Navigation::moveScroll(int delta, int limit) {
    int next = std::max(0, std::min(limit, scroll + delta));
    if (next == scroll)
        return false;
    scroll = next;
    return true;
}
Gesture GestureReader::sample(unsigned count, int x, int y, uint32_t now) {
    Gesture none{GestureKind::None, 0, 0};
    if (count) {
        if (!active) {
            active = true;
            blocked = false;
            startX = x;
            startY = y;
            startTime = now;
            maxTravel = 0;
        }
        // The diagnostic transform may return the inclusive far edge.
        if (count != 1 || x < 0 || x > 960 || y < 0 || y > 540)
            blocked = true;
        lastX = std::min(959, x);
        lastY = std::min(539, y);
        maxTravel = std::max(maxTravel, std::max(std::abs(x - startX), std::abs(y - startY)));
        return none;
    }
    if (!active)
        return none;
    active = false;
    if (blocked || now - startTime > 1200)
        return none;
    const int dx = lastX - startX, dy = lastY - startY;
    GestureKind kind = GestureKind::None;
    if (maxTravel <= 12 && now - startTime <= 450)
        kind = GestureKind::Tap;
    else if (std::abs(dx) >= 56 && 2 * std::abs(dx) >= 3 * std::abs(dy))
        kind = dx < 0 ? GestureKind::Left : GestureKind::Right;
    else if (std::abs(dy) >= 48 && 2 * std::abs(dy) >= 3 * std::abs(dx))
        kind = dy < 0 ? GestureKind::Up : GestureKind::Down;
    return {kind, lastX, lastY};
}
