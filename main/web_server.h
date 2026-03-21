#pragma once
#include <atomic>

// Current animation mode, shared between the HTTP handler and the main loop.
// 0=Aurora  1=Rain  2=Fire  3=Lava  4=Plane  5=Columns
extern std::atomic<int>  g_current_mode;
extern std::atomic<bool> g_lights_on;

void web_server_start(void);
