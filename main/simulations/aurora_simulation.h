#pragma once
#include "simulation.h"
#include <cmath>

// Color layout (GRB wire order): {g_val, r_val, b_val}
//
// Two sinusoidally undulating curtains span the full X width.
// Each curtain has an X-dependent Y position and height (ripple),
// producing the characteristic wavy aurora shape.  Bands are
// additively blended via a float accumulation buffer.
//
// Color palette (bottom → top):
//   green → cyan → blue → purple  (slow hue shift over time)

class AuroraSimulation : public Simulation {
    struct Band {
        float y_phase;              // drives Y-center oscillation
        float h_phase;              // drives height oscillation
        float c_phase;              // drives slow color cycle
        float y_speed, h_speed, c_speed;
    };

    Band  bands[2];
    float tick_count = 0.0f;

    // Returns Color{g_val, r_val, b_val}.
    // z_frac : 0 = bottom, 1 = top
    // shift  : slow hue offset [0, 1)
    // intensity : brightness [0, 1]
    static Color aurora_color(float z_frac, float shift, float intensity) {
        float h = fmodf(z_frac * 1.8f + shift * 3.0f, 3.0f);

        float gv, rv, bv;
        if (h < 1.0f) {           // green → cyan
            gv = 1.0f;
            rv = 0.0f;
            bv = h * 0.85f;
        } else if (h < 2.0f) {    // cyan → blue
            float t = h - 1.0f;
            gv = 1.0f - t * 0.65f;
            rv = 0.0f;
            bv = 0.85f + t * 0.15f;
        } else {                   // blue → purple
            float t = h - 2.0f;
            gv = 0.35f * (1.0f - t);
            rv = t * 0.40f;
            bv = 1.0f;
        }

        float i = intensity > 1.0f ? 1.0f : intensity;
        return {
            (uint8_t)(gv * 220.0f * i),   // Color.r → green LED
            (uint8_t)(rv * 220.0f * i),   // Color.g → red LED
            (uint8_t)(bv * 220.0f * i)    // Color.b → blue LED
        };
    }

public:
    void reset() override {
        tick_count = 0.0f;
        bands[0] = {0.0f, 0.0f, 0.0f, 0.023f, 0.017f, 0.006f};
        bands[1] = {2.1f, 1.5f, 1.3f, 0.019f, 0.013f, 0.005f};
    }

    void tick(VolumetricDisplay& display) override {
        display.clear();

        // Accumulate both bands additively before writing
        float cg[GRID_X][GRID_Y][GRID_Z]{};   // green channel
        float cr[GRID_X][GRID_Y][GRID_Z]{};   // red channel
        float cb[GRID_X][GRID_Y][GRID_Z]{};   // blue channel

        for (int bi = 0; bi < 2; bi++) {
            Band& band = bands[bi];

            for (int x = 0; x < GRID_X; x++) {
                // Y-center ripples along X and oscillates over time
                float y_ctr  = 4.5f + 3.8f * sinf(band.y_phase + x * 0.45f);
                // Height ripples along X and oscillates over time
                float h_local = 2.5f + 1.8f * sinf(band.h_phase + x * 0.65f);
                if (h_local < 0.5f) h_local = 0.5f;
                if (h_local > 4.5f) h_local = 4.5f;

                for (int y = 0; y < GRID_Y; y++) {
                    float dy    = (float)y - y_ctr;
                    float y_int = expf(-dy * dy * 0.5f);  // Gaussian width ~1.4 voxels
                    if (y_int < 0.02f) continue;

                    for (int z = 0; z < GRID_Z; z++) {
                        float z_norm = (float)z / h_local;
                        float h_int  = (z_norm <= 1.0f) ? (1.0f - z_norm * 0.75f) : 0.0f;

                        // Shimmer: fast sinusoid varying in space and time
                        float shimmer = 0.70f + 0.30f * sinf(
                            tick_count * 0.22f + x * 1.1f + z * 1.7f + (float)y * 0.5f);

                        float intensity = y_int * h_int * shimmer;
                        if (intensity < 0.01f) continue;

                        float z_frac = (float)z / (float)(GRID_Z - 1);
                        Color c = aurora_color(z_frac, band.c_phase, intensity);

                        cg[x][y][z] += c.r;   // c.r holds the green channel value
                        cr[x][y][z] += c.g;   // c.g holds the red channel value
                        cb[x][y][z] += c.b;   // c.b holds the blue channel value
                    }
                }
            }

            band.y_phase += band.y_speed;
            band.h_phase += band.h_speed;
            band.c_phase += band.c_speed;
        }

        // Clamp and write to display
        for (int x = 0; x < GRID_X; x++)
            for (int y = 0; y < GRID_Y; y++)
                for (int z = 0; z < GRID_Z; z++) {
                    uint8_t g = cg[x][y][z] > 255.0f ? 255 : (uint8_t)cg[x][y][z];
                    uint8_t r = cr[x][y][z] > 255.0f ? 255 : (uint8_t)cr[x][y][z];
                    uint8_t b = cb[x][y][z] > 255.0f ? 255 : (uint8_t)cb[x][y][z];
                    if (g || r || b)
                        display.set(x, y, z, {g, r, b});
                }

        tick_count += 1.0f;
    }

    bool     is_done()        const override { return false; }
    uint32_t frame_delay_ms() const override { return 100; }
};
