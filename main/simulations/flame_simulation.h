#pragma once
#include "simulation.h"
#include <cstdlib>
#include <cmath>

// GRB wire order: first arg → green, second → red.
//
// Flame: a single concentrated, wandering light source designed to throw
// moving shadows. Unlike Fire (which lights every base cell and only varies
// brightness), Flame keeps most of the volume FULLY OFF and only lights a
// tight column around a drifting (x,y) anchor. The column tip also shears
// sideways so the flame leans and wobbles. High contrast → real darkness
// on the side of the room opposite the flame → shifting shadows as it moves.

class FlameSimulation : public Simulation {
    // Anchor of the flame base in the (x,y) plane (float for smooth drift).
    float fx = GRID_X * 0.5f;
    float fy = GRID_Y * 0.5f;
    float vx = 0.10f;
    float vy = 0.08f;

    // Tip offset — flame leans away from the base, drifts independently so
    // the column wobbles rather than translating rigidly.
    float tx = 0.0f, ty = 0.0f;
    float tvx = 0.05f, tvy = -0.04f;

    static float frand(float lo, float hi) {
        return lo + (hi - lo) * (rand() / (float)RAND_MAX);
    }

    // Heat → color, identical palette to FireSimulation.
    static Color heat_to_color(uint8_t h) {
        if (h < 10)  { return {0, 0, 0}; }
        if (h < 85)  { return {0,                       (uint8_t)(h * 3),       0}; }
        if (h < 170) { return {(uint8_t)((h - 85) * 3), 255,                    0}; }
                       return {255,                      255, (uint8_t)((h - 170) * 3)};
    }

public:
    void reset() override {
        fx = GRID_X * 0.5f;
        fy = GRID_Y * 0.5f;
        vx = 0.10f; vy = 0.08f;
        tx = 0.0f;  ty = 0.0f;
        tvx = 0.05f; tvy = -0.04f;
    }

    void tick(VolumetricDisplay& display) override {
        // Drift base anchor, bounce off edges, jitter velocity.
        fx += vx; fy += vy;
        if (fx < 0.5f)            { fx = 0.5f;            vx = -vx; }
        if (fx > GRID_X - 1.5f)   { fx = GRID_X - 1.5f;   vx = -vx; }
        if (fy < 0.5f)            { fy = 0.5f;            vy = -vy; }
        if (fy > GRID_Y - 1.5f)   { fy = GRID_Y - 1.5f;   vy = -vy; }
        vx += frand(-0.04f, 0.04f);
        vy += frand(-0.04f, 0.04f);
        if (vx >  0.25f) { vx =  0.25f; }
        if (vx < -0.25f) { vx = -0.25f; }
        if (vy >  0.25f) { vy =  0.25f; }
        if (vy < -0.25f) { vy = -0.25f; }

        // Wobble tip offset — wraps around in a small radius (~1.5 cells).
        tx += tvx;
        ty += tvy;
        if (tx >  1.5f) { tvx = -fabsf(tvx); }
        if (tx < -1.5f) { tvx =  fabsf(tvx); }
        if (ty >  1.5f) { tvy = -fabsf(tvy); }
        if (ty < -1.5f) { tvy =  fabsf(tvy); }
        tvx += frand(-0.06f, 0.06f);
        tvy += frand(-0.06f, 0.06f);
        if (tvx >  0.20f) { tvx =  0.20f; }
        if (tvx < -0.20f) { tvx = -0.20f; }
        if (tvy >  0.20f) { tvy =  0.20f; }
        if (tvy < -0.20f) { tvy = -0.20f; }

        // Pyramid shape: wider base, taper upward, stop around mid-height.
        // radius2 shrinks with z (Gaussian variance), peak fades to 0 by the
        // cutoff layer. Cells above the cutoff are never lit → top half of
        // the display stays dark. Tip shear leans the cone as it rises.
        const float radius2_base = 1.8f;   // base layer half-width^2
        const float radius2_top  = 0.5f;   // narrowest lit layer
        const float peak_base    = 235.0f;
        const int   top_lit_z    = GRID_Z / 2;  // last layer that lights up (GRID_Z=5 → z=2)

        for (int z = 0; z < GRID_Z; z++) {
            if (z > top_lit_z) {
                for (int x = 0; x < GRID_X; x++)
                    for (int y = 0; y < GRID_Y; y++)
                        display.set(x, y, z, {0, 0, 0});
                continue;
            }
            float t = (float)z / (float)top_lit_z;            // 0 at base, 1 at tip
            float radius2 = radius2_base + (radius2_top - radius2_base) * t;
            float peak    = peak_base * (1.0f - 0.75f * t);   // 235 → ~59
            float shear   = t;
            float cx = fx + tx * shear;
            float cy = fy + ty * shear;
            for (int x = 0; x < GRID_X; x++) {
                for (int y = 0; y < GRID_Y; y++) {
                    float dx = x - cx, dy = y - cy;
                    float d2 = dx * dx + dy * dy;
                    float g  = expf(-d2 / (2.0f * radius2));
                    float flick = 0.85f + frand(0.0f, 0.30f);
                    int v = (int)(peak * g * flick);
                    if (v < 12) v = 0;
                    if (v > 255) v = 255;
                    display.set(x, y, z, heat_to_color((uint8_t)v));
                }
            }
        }
    }

    bool is_done() const override { return false; }
    uint32_t frame_delay_ms() const override { return 90; }
};
