#pragma once
#include "simulation.h"
#include <cmath>
#include <cstdlib>

class LavaSimulation : public Simulation {
    enum class BlobState { RISING, FALLING };
    struct Blob {
        float bx, by, bz;
        float vz;
        float phase_x, phase_y;
        BlobState state;
    };

    static constexpr int   NUM_BLOBS  = 4;
    static constexpr float RADIUS_SQ  = 1.8f * 1.8f;  // 3.24
    static constexpr float EPSILON    = 0.5f;
    static constexpr float THRESHOLD  = 1.2f;
    static constexpr float CX = 3.5f, AX = 2.5f;  // x: centre, amplitude → [1,6]
    static constexpr float CY = 4.5f, AY = 3.5f;  // y: centre, amplitude → [1,8]

    Blob  blobs[NUM_BLOBS];
    float tick_count = 0.0f;

    static uint8_t lerp8(uint8_t a, uint8_t b, float t) {
        return static_cast<uint8_t>(a + (b - a) * t + 0.5f);
    }

    // Color layout (GRB wire order): {g_val, r_val, b_val}
    // Three-stop colour map:  0.0 → deep red, 0.5 → bright red, 1.0 → red-orange
    static Color temp_to_color(float temp) {
        if (temp < 0.0f) temp = 0.0f;
        if (temp > 1.0f) temp = 1.0f;
        if (temp < 0.5f) {
            float t = temp * 2.0f;
            return { 0, lerp8(80, 220, t), 0 };   // deep → bright red
        } else {
            float t = (temp - 0.5f) * 2.0f;
            return { lerp8(0, 80, t), 220, 0 };    // red → red-orange tip
        }
    }

    // Temperature derived from height; falling blobs are slightly cooler.
    static float blob_temp(const Blob& b) {
        float t = b.bz / 4.0f;
        if (b.state == BlobState::FALLING) t *= 0.75f;
        return t;
    }

    static float random_rise_vz() { return 0.07f + (rand() % 50) / 1000.0f; }
    static float random_fall_vz() { return -(0.05f + (rand() % 30) / 1000.0f); }

public:
    void reset() override {
        tick_count = 0.0f;
        const float bx0[4] = {2.0f, 5.5f, 1.5f, 6.0f};
        const float by0[4] = {2.0f, 7.5f, 6.5f, 3.0f};
        const float bz0[4] = {0.5f, 2.0f, 3.5f, 1.5f};
        const float px0[4] = {0.0f, 1.0f, 2.5f, 4.2f};
        const float py0[4] = {0.5f, 2.1f, 3.7f, 5.3f};
        for (int i = 0; i < NUM_BLOBS; i++) {
            blobs[i] = { bx0[i], by0[i], bz0[i], 0.0f, px0[i], py0[i], BlobState::RISING };
            if (bz0[i] >= 2.0f && i % 2 == 0) {
                blobs[i].state = BlobState::FALLING;
                blobs[i].vz    = random_fall_vz();
            } else {
                blobs[i].vz = random_rise_vz();
            }
        }
    }

    void tick(VolumetricDisplay& display) override {
        tick_count += 1.0f;
        const float drift_speed = 0.03f;

        // Update blob physics
        for (int i = 0; i < NUM_BLOBS; i++) {
            Blob& b = blobs[i];
            b.bz += b.vz;
            if (b.state == BlobState::RISING && b.bz > 3.5f) {
                b.state = BlobState::FALLING;
                b.vz    = random_fall_vz();
            } else if (b.state == BlobState::FALLING && b.bz < 0.7f) {
                b.state = BlobState::RISING;
                b.vz    = random_rise_vz();
                if (b.bz < 0.0f) b.bz = 0.0f;
            }
            if (b.bz < 0.0f) b.bz = 0.0f;
            if (b.bz > 4.0f) b.bz = 4.0f;
            // Sinusoidal x,y drift — guaranteed to stay in [1,6] × [1,8]
            b.bx = CX + AX * sinf(b.phase_x + tick_count * drift_speed);
            b.by = CY + AY * sinf(b.phase_y + tick_count * drift_speed * 0.7f);
        }

        // Ambient bottom glow — simulates the heating plate
        for (int x = 0; x < GRID_X; x++)
            for (int y = 0; y < GRID_Y; y++) {
                display.set(x, y, 0, {0, 25, 0});   // dark red glow
                display.set(x, y, 1, {0, 12, 0});
            }

        // Metaball field render
        for (int vx = 0; vx < GRID_X; vx++)
            for (int vy = 0; vy < GRID_Y; vy++)
                for (int vz = 0; vz < GRID_Z; vz++) {
                    float field = 0.0f, dom_fld = 0.0f;
                    int   dom   = 0;
                    for (int i = 0; i < NUM_BLOBS; i++) {
                        float dx = vx - blobs[i].bx;
                        float dy = vy - blobs[i].by;
                        float dz = vz - blobs[i].bz;
                        float c  = RADIUS_SQ / (dx*dx + dy*dy + dz*dz + EPSILON);
                        field += c;
                        if (c > dom_fld) { dom_fld = c; dom = i; }
                    }
                    if (field > THRESHOLD) {
                        float intensity = field / 3.0f;
                        if (intensity > 1.0f) intensity = 1.0f;
                        Color base = temp_to_color(blob_temp(blobs[dom]));
                        display.set(vx, vy, vz, {
                            static_cast<uint8_t>(base.r * intensity),
                            static_cast<uint8_t>(base.g * intensity),
                            static_cast<uint8_t>(base.b * intensity)
                        });
                    }
                }
    }

    bool     is_done()        const override { return false; }
    uint32_t frame_delay_ms() const override { return 80; }
};
