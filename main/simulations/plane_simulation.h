#pragma once
#include "simulation.h"

class PlaneSimulation : public Simulation {
    int current_z = 0;
public:
    void reset() override { current_z = 0; }

    void tick(VolumetricDisplay& display) override {
        for (int x = 0; x < GRID_X; x++)
            for (int y = 0; y < GRID_Y; y++)
                display.set(x, y, current_z, {0, 0, 255});
        current_z++;
    }

    bool is_done() const override { return current_z >= GRID_Z; }
    uint32_t frame_delay_ms() const override { return 1000; }
};
