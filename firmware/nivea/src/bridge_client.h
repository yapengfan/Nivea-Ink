#pragma once
#include "pages.h"
namespace BridgeClient {
void loadDisplayFaults(ProductData &);
void recordDisplayFault(ProductData &);
void sampleDiagnostics(ProductData &);
void begin(ProductData &);
void poll(ProductData &, uint32_t now);
void pollCalendar(ProductData &, const Navigation &, uint32_t now);
void flushPageChanges(ProductData &, uint32_t now);
uint32_t nextWaitMs(uint32_t now, Page visible);
bool resetOnlyPending();
bool pendingPageChanges(Page);
uint32_t visibleBatchWaitMs(uint32_t now, Page page);
void pagePresented(Page);
} // namespace BridgeClient
