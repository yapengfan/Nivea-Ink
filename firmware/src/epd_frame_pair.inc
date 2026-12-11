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
    vTaskDelete(task);
    return completed;
}

void IRAM_ATTR epd_draw_image(Rect_t area, uint8_t *data, DrawMode_t mode) {
    if (!frame_pipeline_ok)
        return;
    SemaphoreHandle_t fetch_sem = xSemaphoreCreateBinary();
    SemaphoreHandle_t feed_sem = fetch_sem ? xSemaphoreCreateBinary() : NULL;
    if (!feed_sem)
        frame_pipeline_ok = false;
    clear_cancel();
    // The loop task and feeder share a core. A busy feeder must not starve
    // the supervisor when the kernel wakes it at a completion deadline.
    UBaseType_t previous_priority = uxTaskPriorityGet(NULL);
    vTaskDelay(10);
    for (uint8_t k = 0; frame_pipeline_ok && k < 15; ++k) {
        OutputParams p1 = {
            .area = area, .data_ptr = data, .frame = k, .mode = mode, .done_smphr = fetch_sem,
        };
        OutputParams p2 = p1;
        p2.done_smphr = feed_sem;
        TaskHandle_t producer = NULL, feeder = NULL;
        if (previous_priority <= 10)
            vTaskPrioritySet(NULL, 11);
        bool started = xTaskCreatePinnedToCore((void (*)(void *))provide_out, "provide_out",
                               8192, &p1, 10, &producer, 0) == pdPASS;
        if (started)
            started = xTaskCreatePinnedToCore((void (*)(void *))feed_display, "render",
                               8192, &p2, 10, &feeder, 1) == pdPASS;
        if (!started)
            cancel_frame();
        // Never short-circuit joins: neither worker may retain this stack frame.
        bool produced = finish_worker(producer, fetch_sem);
        bool rendered = finish_worker(feeder, feed_sem);
        if (previous_priority <= 10)
            vTaskPrioritySet(NULL, previous_priority);
        frame_pipeline_ok = started && produced && rendered && !frame_cancelled();
        vTaskDelay(5);
    }
    if (fetch_sem)
        vSemaphoreDelete(fetch_sem);
    if (feed_sem)
        vSemaphoreDelete(feed_sem);
}
