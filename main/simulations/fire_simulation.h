#pragma once
#include "simulation.h"
#include <cstdlib>

// GRB wire order: first arg → green channel, second → red channel.
// All colors below are written as {g_val, r_val, b_val}.
//
// Fire structure:
//   z=0        seeded 150–200  → solid orange/yellow base
//   z=1        always propagates, gentle cooling → solid orange
//   z=2        ~35% of cells survive → sparse orange flames
//   z=3        ~15% survive           → scattered red sparks
//   z=4        ~5%  survive           → rare tips

class FireSimulation : public Simulation {
    uint8_t heat[GRID_X][GRID_Y][GRID_Z]{};

    // h=0   → black
    // h=10  → dark red start
    // h=85  → full red
    // h=170 → yellow (red+green)
    // h=255 → white
    static Color heat_to_color(uint8_t h) {
        if (h < 10)  { return {0, 0, 0}; }
        if (h < 85)  { return {0,                        (uint8_t)(h * 3),        0}; } // → red
        if (h < 170) { return {(uint8_t)((h - 85) * 3),  255,                     0}; } // → orange/yellow
                       return {255,                       255, (uint8_t)((h - 170) * 3)}; // → white
    }

    static int neighborhood_avg(const uint8_t heat[][GRID_Y][GRID_Z], int x, int y, int z) {
        int sum = 0, count = 0;
        for (int dx = -1; dx <= 1; dx++) {
            for (int dy = -1; dy <= 1; dy++) {
                int nx = x + dx, ny = y + dy;
                if (nx >= 0 && nx < GRID_X && ny >= 0 && ny < GRID_Y) {
                    sum += heat[nx][ny][z];
                    count++;
                }
            }
        }
        return sum / count;
    }

public:
    void reset() override {
        for (int x = 0; x < GRID_X; x++)
            for (int y = 0; y < GRID_Y; y++)
                for (int z = 0; z < GRID_Z; z++)
                    heat[x][y][z] = 0;
    }

    void tick(VolumetricDisplay& display) override {
        // Seed base: 90–140 keeps palette in red/orange, no yellow
        for (int x = 0; x < GRID_X; x++)
            for (int y = 0; y < GRID_Y; y++)
                heat[x][y][0] = 90 + rand() % 50;

        for (int z = 1; z < GRID_Z; z++) {
            // Survival probability per level (out of 100):
            // z=1 always survives, z=2=35%, z=3=15%, z=4=5%
            const int survive[GRID_Z] = {100, 100, 35, 15, 5};

            for (int x = 0; x < GRID_X; x++) {
                for (int y = 0; y < GRID_Y; y++) {
                    if ((rand() % 100) >= survive[z]) {
                        heat[x][y][z] = 0;
                        continue;
                    }
                    int avg     = neighborhood_avg(heat, x, y, z - 1);
                    int cooling = 20 + rand() % 30;  // 20–50
                    int val     = avg - cooling;
                    heat[x][y][z] = (uint8_t)(val > 0 ? val : 0);
                }
            }
        }

        for (int x = 0; x < GRID_X; x++)
            for (int y = 0; y < GRID_Y; y++)
                for (int z = 0; z < GRID_Z; z++)
                    display.set(x, y, z, heat_to_color(heat[x][y][z]));
    }

    bool is_done() const override { return false; }
    uint32_t frame_delay_ms() const override { return 150; }
};
