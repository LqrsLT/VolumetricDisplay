#pragma once
#include "simulation.h"
#include "web_server.h"  // g_color_columns

class ColumnSimulation : public Simulation {
    int current_col = 0;
    int order_x[GRID_X * GRID_Y]{};
    int order_y[GRID_X * GRID_Y]{};

    void build_spiral() {
        int col = 0;
        int x_min = 0, x_max = GRID_X - 1;
        int y_min = 0, y_max = GRID_Y - 1;

        while (x_min <= x_max && y_min <= y_max) {
            for (int x = x_min; x <= x_max; x++)
                { order_x[col] = x; order_y[col] = y_min; col++; }
            y_min++;

            for (int y = y_min; y <= y_max; y++)
                { order_x[col] = x_max; order_y[col] = y; col++; }
            x_max--;

            if (y_min <= y_max) {
                for (int x = x_max; x >= x_min; x--)
                    { order_x[col] = x; order_y[col] = y_max; col++; }
                y_max--;
            }

            if (x_min <= x_max) {
                for (int y = y_max; y >= y_min; y--)
                    { order_x[col] = x_min; order_y[col] = y; col++; }
                x_min++;
            }
        }
    }

public:
    ColumnSimulation() { build_spiral(); }

    void reset() override { current_col = 0; }

    void tick(VolumetricDisplay& display) override {
        int x = order_x[current_col];
        int y = order_y[current_col];
        // Color{a,b,c} maps to GRB on the wire — swap R/G when packing.
        uint32_t rgb = g_color_columns.load();
        uint8_t R = (rgb >> 16) & 0xFF;
        uint8_t G = (rgb >>  8) & 0xFF;
        uint8_t B =  rgb        & 0xFF;
        Color c{G, R, B};
        for (int z = 0; z < GRID_Z; z++)
            display.set(x, y, z, c);
        current_col++;
    }

    bool is_done() const override { return current_col >= GRID_X * GRID_Y; }
    uint32_t frame_delay_ms() const override { return 1000; }
};
