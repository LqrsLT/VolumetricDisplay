#pragma once
#include <atomic>
#include <cstdint>

// Runtime state shared between the HTTP handler, the simulation loop, and the
// Matter integration. See modes.h for the mode -> name/colour table.
extern std::atomic<int>      g_current_mode;
extern std::atomic<bool>     g_lights_on;
extern std::atomic<uint8_t>  g_brightness;          // 0..255, scales every voxel at render time

// Per-scene colours, packed as 0x00RRGGBB. Each recolourable simulation
// reads its own value at every frame.
extern std::atomic<uint32_t> g_color_rain;
extern std::atomic<uint32_t> g_color_plane;
extern std::atomic<uint32_t> g_color_columns;

void state_load(void);
void state_save(void);
void web_server_start(void);
