#pragma once
#include "simulation.h"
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

                // Render: bright head, fading trail above it
                if (z != NO_DROP) {
                    if (z >= 0 && z < GRID_Z)
                        display.set(x, y, z,     {0, 0, 255});  // head
                    if (z + 1 >= 0 && z + 1 < GRID_Z)
                        display.set(x, y, z + 1, {0, 0, 100});  // trail-1
                    if (z + 2 >= 0 && z + 2 < GRID_Z)
                        display.set(x, y, z + 2, {0, 0, 30});   // trail-2
                }
            }
        }
    }

    bool is_done() const override { return false; }
    uint32_t frame_delay_ms() const override { return 250; }
};
