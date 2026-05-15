#pragma once
#include "simulation.h"
#include "web_server.h"  // g_color_rain
#include <cstdlib>

class RainSimulation : public Simulation {
    // Head can go down to -TRAIL before the drop is fully off screen.
    // NO_DROP marks an inactive column.
    static constexpr int TRAIL  = 2;
    static constexpr int NO_DROP = -(TRAIL + 1);

    int drop_z[GRID_X][GRID_Y]{};

public:
    void reset() override {
        for (int x = 0; x < GRID_X; x++)
            for (int y = 0; y < GRID_Y; y++)
                drop_z[x][y] = NO_DROP;
    }

    void tick(VolumetricDisplay& display) override {
        for (int x = 0; x < GRID_X; x++) {
            for (int y = 0; y < GRID_Y; y++) {
                int& z = drop_z[x][y];

                // Advance existing drop
                if (z != NO_DROP) {
                    z--;
                    if (z < -TRAIL)
                        z = NO_DROP;
                }

                // Spawn new drop sparsely
                if (z == NO_DROP && (rand() % 50) == 0)
                    z = GRID_Z - 1;

                // Render: bright head, fading trail above it (trail keeps the
                // ~39% / ~12% ratios of the original 255/100/30 blue.)
                if (z != NO_DROP) {
                    // Strip is wired so Color{a,b,c} maps to GRB on the wire:
                    // Color.r drives the green LED, Color.g the red, Color.b
                    // the blue. Swap our parsed #RRGGBB into that layout.
                    uint32_t rgb = g_color_rain.load();
                    uint8_t R = (rgb >> 16) & 0xFF;
                    uint8_t G = (rgb >>  8) & 0xFF;
                    uint8_t B =  rgb        & 0xFF;
                    Color head   {G, R, B};
                    Color trail1 {(uint8_t)(G * 100 / 255), (uint8_t)(R * 100 / 255), (uint8_t)(B * 100 / 255)};
                    Color trail2 {(uint8_t)(G *  30 / 255), (uint8_t)(R *  30 / 255), (uint8_t)(B *  30 / 255)};
                    if (z >= 0 && z < GRID_Z)
                        display.set(x, y, z, head);
                    if (z + 1 >= 0 && z + 1 < GRID_Z)
                        display.set(x, y, z + 1, trail1);
                    if (z + 2 >= 0 && z + 2 < GRID_Z)
                        display.set(x, y, z + 2, trail2);
                }
            }
        }
    }

    bool is_done() const override { return false; }
    uint32_t frame_delay_ms() const override { return 250; }
};
