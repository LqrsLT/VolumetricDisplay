#include "display.h"
#include "simulations/aurora_simulation.h"
#include "simulations/column_simulation.h"
#include "simulations/fire_simulation.h"
#include "simulations/flame_simulation.h"
#include "simulations/lava_simulation.h"
#include "simulations/plane_simulation.h"
#include "simulations/rain_simulation.h"
#include "simulations/simulation.h"
#include "web_server.h"
#include "wifi_manager.h"
#include "matter_handler.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"

static const char *TAG = "volumetric";

#define LED_GPIO GPIO_NUM_1

static VolumetricDisplay display;

extern "C" void app_main(void) {
    led_strip_config_t cfg = {
        .strip_gpio_num = LED_GPIO,
        .max_leds = LED_COUNT,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
        .flags = {.invert_out = false},
    };
    led_strip_rmt_config_t rmt = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
        .mem_block_symbols = 64,
        .flags = {.with_dma = false},
    };
    led_strip_handle_t strip;
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&cfg, &rmt, &strip));

    display.init();
    display.clear();
    display.render(strip);

    ESP_LOGI(TAG, "Volumetric display ready (%d LEDs, %dx%dx%d grid)", LED_COUNT, GRID_X, GRID_Y, GRID_Z);

    // Simulations — order must match mode indices in web_server.h:
    // 0=Aurora  1=Rain  2=Fire  3=Lava  4=Plane  5=Columns  6=Flame
    AuroraSimulation aurora;
    RainSimulation rain;
    FireSimulation fire;
    LavaSimulation lava;
    PlaneSimulation plane;
    ColumnSimulation columns;
    FlameSimulation flame;
    Simulation *modes[] = {&aurora, &rain, &fire, &lava, &plane, &columns, &flame};

    wifi_init();         // also calls nvs_flash_init
    state_load();        // restore mode & on/off from flash
    if (wifi_wait_connected(10000)) {
        // Matter must init first — it owns the mDNS stack for its DNS-SD
        // advertiser. web_server_start() then just adds its _http service.
        matter_start();
        web_server_start();
    } else {
        ESP_LOGW(TAG, "WiFi timeout — running without web server or Matter");
    }

    while (true) {
        if (!g_lights_on.load()) {
            display.clear();
            display.render(strip);
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        int mode = g_current_mode.load();
        Simulation *sim = modes[mode];
        sim->reset();
        while (!sim->is_done()) {
            if (g_current_mode.load() != mode) break;
            if (!g_lights_on.load()) break;
            display.clear();
            sim->tick(display);
            display.render(strip, g_brightness.load());
            vTaskDelay(pdMS_TO_TICKS(sim->frame_delay_ms()));
        }
    }
}
