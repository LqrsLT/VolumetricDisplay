#pragma once
#include <atomic>
#include <cstdint>

// Current animation mode, shared between the HTTP handler and the main loop.
// 0=Aurora  1=Rain  2=Fire  3=Lava  4=Plane  5=Columns
extern std::atomic<int>     g_current_mode;
extern std::atomic<bool>    g_lights_on;
extern std::atomic<uint8_t> g_brightness;   // global brightness 0..255, applied in render()

void state_load(void);       // Load persisted mode/on-off/brightness from NVS (call before main loop)
void state_save(void);       // Persist mode/on-off/brightness to NVS
void web_server_start(void);
