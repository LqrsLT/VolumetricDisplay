#include "display.h"
#include "simulations/plane_simulation.h"
#include "simulations/column_simulation.h"
#include "simulations/rain_simulation.h"
#include "simulations/fire_simulation.h"
#include "simulations/lava_simulation.h"
#include "simulations/aurora_simulation.h"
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

  ESP_LOGI(TAG, "Volumetric display ready (%d LEDs, %dx%dx%d grid)", LED_COUNT,
           GRID_X, GRID_Y, GRID_Z);

  PlaneSimulation plane;
  ColumnSimulation columns;
  RainSimulation rain;
  FireSimulation fire;
  LavaSimulation lava;
  AuroraSimulation aurora;

  while (true) {
    // plane.run(display, strip);
    // columns.run(display, strip);
    // rain.run(display, strip);
    // fire.run(display, strip);
    // lava.run(display, strip);
    aurora.run(display, strip);
  }
}
