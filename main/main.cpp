#include "Arduino.h"
#include "FastLED.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

constexpr int NUM_LEDS = 64;
constexpr int DATA_PIN = 1; // GPIO — change as needed

CRGB leds[NUM_LEDS];

extern "C" void app_main(void)
{
    initArduino();

    FastLED.addLeds<WS2812B, DATA_PIN, GRB>(leds, NUM_LEDS);
    FastLED.setBrightness(50);

    while (true) {
        for (int i = 0; i < NUM_LEDS; i++) {
            leds[i] = CHSV((millis() / 10 + i * 4) % 256, 255, 255);
        }
        FastLED.show();
        vTaskDelay(pdMS_TO_TICKS(16));
    }
}
