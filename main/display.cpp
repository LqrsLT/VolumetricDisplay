#include "display.h"

// Build the spiral-order column lookup table.
//
// The strip routes clockwise from the outside in:
//   right  (y_min row,  x: left  → right)
//   forward(x_max col,  y: front → back )
//   left   (y_max row,  x: right → left )
//   back   (x_min col,  y: back  → front)
//   ... then one step inward and repeat.
//
// This fills col_of[x][y] = 0..79 in the order the strip visits each column.
void VolumetricDisplay::init() {
    int col = 0;
    int x_min = 0, x_max = GRID_X - 1;
    int y_min = 0, y_max = GRID_Y - 1;

    while (x_min <= x_max && y_min <= y_max) {
        // Right: y_min row, x left to right
        for (int x = x_min; x <= x_max; x++)
            col_of[x][y_min] = col++;
        y_min++;

        // Forward: x_max col, y front to back
        for (int y = y_min; y <= y_max; y++)
            col_of[x_max][y] = col++;
        x_max--;

        // Left: y_max row, x right to left
        if (y_min <= y_max) {
            for (int x = x_max; x >= x_min; x--)
                col_of[x][y_max] = col++;
            y_max--;
        }

        // Back: x_min col, y back to front
        if (x_min <= x_max) {
            for (int y = y_max; y >= y_min; y--)
                col_of[x_min][y] = col++;
            x_min++;
        }
    }
}

// Even columns: strip goes UP   (z 0→4), so LED = col*Z + z
// Odd  columns: strip goes DOWN (z 4→0), so LED = col*Z + (Z-1-z)
// This makes (x, y, 0) always the bottom and (x, y, Z-1) always the top.
int VolumetricDisplay::xyz_to_led(int x, int y, int z) const {
    int col = col_of[x][y];
    int z_offset = (col % 2 == 0) ? z : (GRID_Z - 1 - z);
    return col * GRID_Z + z_offset;
}

void VolumetricDisplay::clear() {
    for (int x = 0; x < GRID_X; x++)
        for (int y = 0; y < GRID_Y; y++)
            for (int z = 0; z < GRID_Z; z++)
                voxels[x][y][z] = {0, 0, 0};
}

void VolumetricDisplay::set(int x, int y, int z, Color c) {
    voxels[x][y][z] = c;
}

void VolumetricDisplay::render(led_strip_handle_t strip, uint8_t brightness) const {
    for (int x = 0; x < GRID_X; x++)
        for (int y = 0; y < GRID_Y; y++)
            for (int z = 0; z < GRID_Z; z++) {
                int led = xyz_to_led(x, y, z);
                const Color& c = voxels[x][y][z];
                led_strip_set_pixel(strip,
                                    led,
                                    (uint16_t)c.r * brightness / 255,
                                    (uint16_t)c.g * brightness / 255,
                                    (uint16_t)c.b * brightness / 255);
            }
    led_strip_refresh(strip);
}
