// Deterministic scheduler double for the same control flow included by epd_driver.c.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#define IRAM_ATTR
#define pdTRUE 1
#define pdPASS 1
#define pdMS_TO_TICKS(ms) (ms)
constexpr unsigned portMAX_DELAY = ~0u;
using SemaphoreHandle_t = int *;
using TaskHandle_t = int *;
struct Rect_t { int width; };
enum DrawMode_t { BLACK_ON_WHITE };
struct OutputParams { Rect_t area; uint8_t *data_ptr; int frame; DrawMode_t mode; SemaphoreHandle_t done_smphr; };
static int sems[2], tasks[2], semCalls, starts, deleted, released, waits;
static int semFail, taskFail, timeoutAt;
using UBaseType_t = unsigned;
static UBaseType_t priority;
static UBaseType_t uxTaskPriorityGet(void *) { return priority; }
static void vTaskPrioritySet(void *, UBaseType_t p) { priority = p; }
static bool cancelled, wedged, frame_pipeline_ok;
static int queuedRows, skipping;
static int *output_queue;
static int xQueueReset(int *queue) { *queue = 0; return pdPASS; }
static void cancel_frame() { cancelled = true; }
static bool frame_cancelled() { return cancelled; }
static void clear_cancel() { cancelled = false; }
static void pipeline_stuck() { throw std::runtime_error("reset"); }
static void provide_out(OutputParams *) {}
static void feed_display(OutputParams *) {}
static void vTaskDelay(int) {}
static int *xSemaphoreCreateBinary() {
    int i = semCalls++;
    return semFail == i+1 ? nullptr : &sems[i];
}
static int xTaskCreatePinnedToCore(void (*)(void*), const char*, int, void*, int, int **out, int core) {
    ++starts;
    if (core + 1 == taskFail) return 0;
    *out = &tasks[core];
    return pdPASS;
}
static int xSemaphoreTake(int *sem, unsigned ticks) {
    assert(priority > 10);
    assert(sem && ticks > 0 && ticks != portMAX_DELAY);
    return ++waits != timeoutAt && !(cancelled && wedged);
}
static int notifications;
static unsigned ulTaskNotifyTake(int, unsigned) { return 1; }
static void xSemaphoreGive(int *) {}
static void xTaskNotifyGive(int *task) {
    assert(task == &tasks[notifications % 2]);
    ++notifications;
}
static void vSemaphoreDelete(int *p) { assert(p); ++released; }
#include "../../src/epd_frame_pair.inc"
static void run(int sf, int tf, int timeout, bool stuck = false) {
    workers[0] = workers[1] = {};
    notifications=semCalls=starts=deleted=released=waits=0;
    semFail=sf; taskFail=tf; timeoutAt=timeout; wedged=stuck;
    priority=1;
    frame_pipeline_ok=true; clear_cancel();
    uint8_t dummy=0;
    try {
        epd_draw_image({960}, &dummy, BLACK_ON_WHITE);
        assert(!stuck);
    } catch (const std::runtime_error &) {
        assert(stuck && cancelled && !released);
        return;
    }
    bool normal = !sf && !tf && !timeout;
    assert(priority == 1 && frame_pipeline_ok == normal);
    assert(released == (tf ? 1 : 0));
    assert(starts <= 2);
    if (normal) {
        assert(notifications == 30 && waits == 30);
        epd_draw_image({960}, &dummy, BLACK_ON_WHITE);
        assert(starts == 2 && semCalls == 2 && notifications == 60 && waits == 60);
    }
    if (!normal) {
        queuedRows = 4;
        skipping = 2;
        output_queue = &queuedRows;
        assert(epd_recover_pipeline());
        assert(frame_pipeline_ok && !cancelled && !queuedRows && !skipping);
        semFail = taskFail = timeoutAt = 0;
        semCalls = workers[0].task ? (workers[1].task ? 2 : 1) : 0;
        epd_draw_image({960}, &dummy, BLACK_ON_WHITE);
        assert(frame_pipeline_ok && priority == 1);
    }
}
int main() {
    run(0,0,0); run(1,0,0); run(2,0,0);
    run(0,1,0); run(0,2,0); run(0,0,1); run(0,0,2); run(0,0,17);
    run(0,0,1,true);
    output_queue = nullptr;
    frame_pipeline_ok = false;
    assert(!epd_recover_pipeline());
    std::puts("PASS worker faults, queue recovery after quiescence, and fail-stop");
}
