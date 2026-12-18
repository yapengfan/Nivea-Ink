#pragma once
#include <cstddef>
namespace BleServer {
using Delivery = bool (*)(const char *, size_t);
void begin(Delivery);
void poll();
void stopForSleep();
bool connected();
bool ready();
uint32_t lastActivityMs();
void setLowPower(bool lowPower);
void setRequest(int first, int day, int offset);
bool deliver(const char *, size_t);
}
