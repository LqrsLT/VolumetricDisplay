#pragma once

#include <cstdint>
#include "led_strip.h"

// Grid dimensions
constexpr int GRID_X = 8;
constexpr int GRID_Y = 10;
constexpr int GRID_Z = 5;
constexpr int LED_COUNT = GRID_X * GRID_Y * GRID_Z;  // 400

struct Color {
    uint8_t r, g, b;
};

// A 3D voxel grid that maps cleanly to the physical LED strip.
//
// Coordinate system:
//   x: 0..7  (width, left to right)
//   y: 0..9  (depth, front to back)
//   z: 0..4  (height, bottom to top)
//
// The strip is routed as a clockwise spiral in the x-y plane
// (right → forward → left → back → inward) with z alternating
// up/down per column.  xyz_to_led() handles all of that internally,
// so simulations only ever work in (x, y, z) coordinates.
class VolumetricDisplay {
public:
    Color voxels[GRID_X][GRID_Y][GRID_Z]{};

    // Must be called once before render().
    // Builds the spiral-order lookup table.
    void init();

    void clear();
    void set(int x, int y, int z, Color c);

    // Push the current voxel state to the LED strip.
    // brightness scales every voxel (0 = off, 255 = full).
    void render(led_strip_handle_t strip, uint8_t brightness = 255) const;

private:
    int col_of[GRID_X][GRID_Y]{};          // col_of[x][y] = column index in spiral order
    int xyz_to_led(int x, int y, int z) const;
};
