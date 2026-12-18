// Included by epd_driver.c and the deterministic host RTOS fault double.
bool epd_recover_pipeline(void) {
    if (frame_pipeline_ok)
        return true;
    if (!output_queue || xQueueReset(output_queue) != pdPASS)
        return false;
    // A returned draw has joined both workers. Discard any rows they left
    // queued and reset the row-skip state before a full panel redraw.
    clear_cancel();
    skipping = 0;
    frame_pipeline_ok = true;
    return true;
}

// A completion means the worker has made its last access to the panel and parameters.
static bool finish_worker(TaskHandle_t task, SemaphoreHandle_t done) {
    if (!task)
        return true;
    bool completed = xSemaphoreTake(done, pdMS_TO_TICKS(3000)) == pdTRUE;
    if (!completed) {
        cancel_frame();
        if (xSemaphoreTake(done, pdMS_TO_TICKS(1000)) != pdTRUE)
            pipeline_stuck(); // Non-returning: a live worker may still own the peripheral.
    }

    return completed;
}

// Single synchronous presenter owns both slots. A notification publishes a
// phase; each completion releases its slot before the presenter reuses it.
typedef struct {
    TaskHandle_t task;
    OutputParams job;
    void (*run)(OutputParams *);
} PhaseWorker;
static PhaseWorker workers[2];

static void phase_worker(void *arg) {
    PhaseWorker *worker = (PhaseWorker *)arg;
    for (;;) {
        if (!ulTaskNotifyTake(pdTRUE, portMAX_DELAY))
            continue;
        worker->run(&worker->job);
        xSemaphoreGive(worker->job.done_smphr);
    }
}

static bool ensure_workers(void) {
    for (int i = 0; i < 2; ++i) {
        PhaseWorker *w = &workers[i];
        if (w->task)
            continue;
        w->run = i ? feed_display : provide_out;
        w->job.done_smphr = xSemaphoreCreateBinary();
        if (!w->job.done_smphr)
            return false;
        if (xTaskCreatePinnedToCore(phase_worker, i ? "render" : "provide_out",
                                    8192, w, 10, &w->task, i) != pdPASS) {
            vSemaphoreDelete(w->job.done_smphr);
            w->job.done_smphr = NULL;
            w->task = NULL;
            return false;
        }
    }
    return true;
}

void IRAM_ATTR epd_draw_image(Rect_t area, uint8_t *data, DrawMode_t mode) {
    if (!frame_pipeline_ok)
        return;
    if (!ensure_workers()) {
        frame_pipeline_ok = false;
        return;
    }
    clear_cancel();
    UBaseType_t previous_priority = uxTaskPriorityGet(NULL);
    vTaskDelay(10);
    for (uint8_t k = 0; frame_pipeline_ok && k < 15; ++k) {
        if (previous_priority <= 10)
            vTaskPrioritySet(NULL, 11);
        for (int i = 0; i < 2; ++i) {
            OutputParams *job = &workers[i].job;
            job->area = area;
            job->data_ptr = data;
            job->frame = k;
            job->mode = mode;
            xTaskNotifyGive(workers[i].task);
        }
        bool produced = finish_worker(workers[0].task, workers[0].job.done_smphr);
        bool rendered = finish_worker(workers[1].task, workers[1].job.done_smphr);
        if (previous_priority <= 10)
            vTaskPrioritySet(NULL, previous_priority);
        frame_pipeline_ok = produced && rendered && !frame_cancelled();
        vTaskDelay(5);
    }
}
