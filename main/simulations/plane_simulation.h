#pragma once
#include "simulation.h"
#include "web_server.h"  // g_color_plane

class PlaneSimulation : public Simulation {
    int current_z = 0;
public:
    void reset() override { current_z = 0; }

    void tick(VolumetricDisplay& display) override {
        // Color{a,b,c} maps to GRB on the wire — swap R/G when packing.
        uint32_t rgb = g_color_plane.load();
        uint8_t R = (rgb >> 16) & 0xFF;
        uint8_t G = (rgb >>  8) & 0xFF;
        uint8_t B =  rgb        & 0xFF;
        Color c{G, R, B};
        for (int x = 0; x < GRID_X; x++)
            for (int y = 0; y < GRID_Y; y++)
                display.set(x, y, current_z, c);
        current_z++;
    }

    bool is_done() const override { return current_z >= GRID_Z; }
    uint32_t frame_delay_ms() const override { return 1000; }
};
