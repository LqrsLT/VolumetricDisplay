#pragma once
#include "display.h"
#include "led_strip.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

class Simulation {
public:
    virtual ~Simulation() = default;

    // Restart the animation from the beginning.
    virtual void reset() = 0;

    // Render one frame into `display` and advance internal state.
    virtual void tick(VolumetricDisplay& display) = 0;

    // Returns true when the animation has finished.
    virtual bool is_done() const = 0;

    // Override to change the per-frame delay (default 500 ms).
    virtual uint32_t frame_delay_ms() const { return 500; }

    // Runs the full animation: reset → loop(clear, tick, render, delay) until done.
    void run(VolumetricDisplay& display, led_strip_handle_t strip) {
        reset();
        while (!is_done()) {
            display.clear();
            tick(display);
            display.render(strip);
            vTaskDelay(pdMS_TO_TICKS(frame_delay_ms()));
        }
    }
};
