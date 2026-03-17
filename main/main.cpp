#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"

static const char *TAG = "leds";

#define LED_GPIO  GPIO_NUM_1
#define LED_COUNT 400

extern "C" void app_main(void)
{
    led_strip_config_t cfg = {
        .strip_gpio_num         = LED_GPIO,
        .max_leds               = LED_COUNT,
        .led_model              = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
        .flags                  = {.invert_out = false},
    };
    led_strip_rmt_config_t rmt = {
        .clk_src           = RMT_CLK_SRC_DEFAULT,
        .resolution_hz     = 10 * 1000 * 1000,
        .mem_block_symbols = 64,
        .flags             = {.with_dma = false},
    };
    led_strip_handle_t strip;
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&cfg, &rmt, &strip));

    // Start with all LEDs off
    led_strip_clear(strip);
    led_strip_refresh(strip);

    for (int i = 0; i < LED_COUNT; i++) {
        ESP_LOGI(TAG, "LED %d / %d", i + 1, LED_COUNT);
        led_strip_set_pixel(strip, i, 0, 0, 255);  // blue, full brightness
        led_strip_refresh(strip);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    // Done — turn everything off and idle
    led_strip_clear(strip);
    led_strip_refresh(strip);
    ESP_LOGI(TAG, "done");

    while (true) {
        vTaskDelay(portMAX_DELAY);
    }
}
