#pragma once
#include <atomic>
#include <cstdint>

// Animation modes — single source of truth for both the web UI and Matter
// endpoint setup. Index here == mode id stored in g_current_mode and exposed
// over /api/mode.
//
// `color` is non-null for recolourable animations; the web UI exposes a
// picker for those and animations read the value at every frame. The other
// animations use baked-in palettes and ignore it.
struct ModeInfo {
    const char *name;
    std::atomic<uint32_t> *color;
};

constexpr int NUM_MODES = 7;
extern ModeInfo MODES[NUM_MODES];
