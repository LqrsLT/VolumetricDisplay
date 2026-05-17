#pragma once
#include "simulation.h"
#include <cstdlib>
#include <cmath>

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

    // Wandering flame cores in the (x,y) base plane. Cells close to a core
    // get a brighter base seed; cells far from every core stay dim. Cores
    // drift each tick so the bright/dark pattern shifts → moving shadows.
    static constexpr int NUM_CORES = 3;
    struct Core { float x, y, vx, vy; };
    Core cores[NUM_CORES]{
        {GRID_X * 0.25f, GRID_Y * 0.30f, 0.15f, 0.10f},
        {GRID_X * 0.75f, GRID_Y * 0.50f, -0.12f, 0.18f},
        {GRID_X * 0.50f, GRID_Y * 0.80f, 0.10f, -0.14f},
    };

    static float frand(float lo, float hi) {
        return lo + (hi - lo) * (rand() / (float)RAND_MAX);
    }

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
        // Drift cores, bounce off edges, occasional velocity jitter so the
        // pattern never settles into a predictable loop.
        for (auto& c : cores) {
            c.x += c.vx;
            c.y += c.vy;
            if (c.x < 0)          { c.x = 0;          c.vx = -c.vx; }
            if (c.x > GRID_X - 1) { c.x = GRID_X - 1; c.vx = -c.vx; }
            if (c.y < 0)          { c.y = 0;          c.vy = -c.vy; }
            if (c.y > GRID_Y - 1) { c.y = GRID_Y - 1; c.vy = -c.vy; }
            c.vx += frand(-0.05f, 0.05f);
            c.vy += frand(-0.05f, 0.05f);
            // Clamp speed so cores don't run away.
            if (c.vx >  0.30f) c.vx =  0.30f;
            if (c.vx < -0.30f) c.vx = -0.30f;
            if (c.vy >  0.30f) c.vy =  0.30f;
            if (c.vy < -0.30f) c.vy = -0.30f;
        }

        // Seed base: low ambient + bright bonus near nearest core.
        // Ambient ~40 keeps a faint glow everywhere; bonus up to ~140 makes
        // hotspots peak around 180 → bright orange near a core, dim red far
        // from any core. Result: dark/bright patches that move = shadows.
        for (int x = 0; x < GRID_X; x++) {
            for (int y = 0; y < GRID_Y; y++) {
                float best = 1e9f;
                for (const auto& c : cores) {
                    float dx = c.x - x, dy = c.y - y;
                    float d2 = dx * dx + dy * dy;
                    if (d2 < best) best = d2;
                }
                // Falloff radius ~3 cells.
                float bonus = 140.0f * expf(-best / 9.0f);
                int v = 40 + (int)bonus + (rand() % 15);
                if (v > 200) v = 200;
                heat[x][y][0] = (uint8_t)v;
            }
        }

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
