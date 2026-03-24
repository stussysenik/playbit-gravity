// Test suite for gravity simulation physics and utility functions
// Runs assertions and prints PASS/FAIL results via println().
//
// Build: pb build -o tests.wasm tests.c
// Run:   pb run tests.c

#include <playbit/playbit.h>

#define sqrtf __builtin_sqrtf
#define fmodf __builtin_fmodf
#define fabsf __builtin_fabsf

// ─── Test framework ─────────────────────────────────────────────────────────

static int tests_passed = 0;
static int tests_failed = 0;

#define ASSERT(cond, msg)                                         \
    do {                                                          \
        if (cond) {                                               \
            println("  PASS: %s", msg);                           \
            tests_passed++;                                       \
        } else {                                                  \
            println("  FAIL: %s", msg);                           \
            tests_failed++;                                       \
        }                                                         \
    } while (0)

#define ASSERT_NEAR(a, b, eps, msg)                               \
    do {                                                          \
        f32 _a = (a), _b = (b);                                  \
        if (fabsf(_a - _b) <= (eps)) {                            \
            println("  PASS: %s", msg);                           \
            tests_passed++;                                       \
        } else {                                                  \
            println("  FAIL: %s (got %.4f, expected %.4f)",       \
                    msg, (f64)_a, (f64)_b);                       \
            tests_failed++;                                       \
        }                                                         \
    } while (0)

// ─── Configuration (copied from gravity.c) ──────────────────────────────────

#define MAX_PARTICLES  500
#define MAX_ATTRACTORS 8
#define CANVAS_W       512
#define CANVAS_H       512
#define TRAIL_ALPHA    0xF0
#define PI             3.14159265f

// ─── Data structures (copied from gravity.c) ────────────────────────────────

typedef struct {
    f32 x, y;
    f32 vx, vy;
    f32 hue;
    bool alive;
} Particle;

typedef struct {
    f32 x, y;
    f32 mass;
} Attractor;

// ─── Functions under test (copied from gravity.c) ───────────────────────────

static u32 hsv_to_rgba(f32 h, f32 s, f32 v, u8 a) {
    h = fmodf(h, 360.0f);
    if (h < 0) h += 360.0f;
    f32 c = v * s;
    f32 x = c * (1.0f - PBAbsF32(fmodf(h / 60.0f, 2.0f) - 1.0f));
    f32 m = v - c;

    f32 r1 = 0, g1 = 0, b1 = 0;
    if      (h < 60)  { r1 = c; g1 = x; }
    else if (h < 120) { r1 = x; g1 = c; }
    else if (h < 180) { g1 = c; b1 = x; }
    else if (h < 240) { g1 = x; b1 = c; }
    else if (h < 300) { r1 = x; b1 = c; }
    else              { r1 = c; b1 = x; }

    u8 r = (u8)((r1 + m) * 255.0f);
    u8 g = (u8)((g1 + m) * 255.0f);
    u8 b = (u8)((b1 + m) * 255.0f);
    return ((u32)r << 24) | ((u32)g << 16) | ((u32)b << 8) | a;
}

// Minimal global state for spawn_ring test
static Particle  test_particles[MAX_PARTICLES];
static int       test_numParticles = 0;

static void spawn_ring(f32 cx, f32 cy, f32 radius, int count) {
    for (int i = 0; i < count && test_numParticles < MAX_PARTICLES; i++) {
        f32 angle = ((f32)i / (f32)count) * 2.0f * PI;
        f32 r = radius + (f32)((int)(PBRand() % 20) - 10);

        Particle* p = &test_particles[test_numParticles++];
        p->x  = cx + PBCosF32(angle) * r;
        p->y  = cy + PBSinF32(angle) * r;

        f32 speed = 1.5f + (f32)(PBRand() % 100) * 0.005f;
        p->vx = -PBSinF32(angle) * speed;
        p->vy =  PBCosF32(angle) * speed;

        p->hue   = angle * (180.0f / PI);
        p->alive = true;
    }
}

// ─── Test: hsv_to_rgba ──────────────────────────────────────────────────────

static void test_hsv_to_rgba(void) {
    println("--- hsv_to_rgba tests ---");

    // Pure red: HSV(0, 1, 1) -> RGB(255, 0, 0)
    {
        u32 rgba = hsv_to_rgba(0.0f, 1.0f, 1.0f, 0xFF);
        u8 r = (rgba >> 24) & 0xFF;
        u8 g = (rgba >> 16) & 0xFF;
        u8 b = (rgba >> 8)  & 0xFF;
        u8 a = rgba & 0xFF;
        ASSERT(r == 255 && g == 0 && b == 0 && a == 0xFF,
               "Red: HSV(0,1,1) -> RGB(255,0,0)");
    }

    // Pure green: HSV(120, 1, 1) -> RGB(0, 255, 0)
    {
        u32 rgba = hsv_to_rgba(120.0f, 1.0f, 1.0f, 0xFF);
        u8 r = (rgba >> 24) & 0xFF;
        u8 g = (rgba >> 16) & 0xFF;
        u8 b = (rgba >> 8)  & 0xFF;
        u8 a = rgba & 0xFF;
        ASSERT(r == 0 && g == 255 && b == 0 && a == 0xFF,
               "Green: HSV(120,1,1) -> RGB(0,255,0)");
    }

    // Pure blue: HSV(240, 1, 1) -> RGB(0, 0, 255)
    {
        u32 rgba = hsv_to_rgba(240.0f, 1.0f, 1.0f, 0xFF);
        u8 r = (rgba >> 24) & 0xFF;
        u8 g = (rgba >> 16) & 0xFF;
        u8 b = (rgba >> 8)  & 0xFF;
        u8 a = rgba & 0xFF;
        ASSERT(r == 0 && g == 0 && b == 255 && a == 0xFF,
               "Blue: HSV(240,1,1) -> RGB(0,0,255)");
    }

    // White: HSV(any, 0, 1) -> RGB(255, 255, 255)
    {
        u32 rgba = hsv_to_rgba(0.0f, 0.0f, 1.0f, 0xFF);
        u8 r = (rgba >> 24) & 0xFF;
        u8 g = (rgba >> 16) & 0xFF;
        u8 b = (rgba >> 8)  & 0xFF;
        u8 a = rgba & 0xFF;
        ASSERT(r == 255 && g == 255 && b == 255 && a == 0xFF,
               "White: HSV(0,0,1) -> RGB(255,255,255)");
    }

    // Black: HSV(any, any, 0) -> RGB(0, 0, 0)
    {
        u32 rgba = hsv_to_rgba(0.0f, 1.0f, 0.0f, 0xFF);
        u8 r = (rgba >> 24) & 0xFF;
        u8 g = (rgba >> 16) & 0xFF;
        u8 b = (rgba >> 8)  & 0xFF;
        u8 a = rgba & 0xFF;
        ASSERT(r == 0 && g == 0 && b == 0 && a == 0xFF,
               "Black: HSV(0,1,0) -> RGB(0,0,0)");
    }

    // Alpha channel passthrough
    {
        u32 rgba = hsv_to_rgba(0.0f, 1.0f, 1.0f, 0x80);
        u8 a = rgba & 0xFF;
        ASSERT(a == 0x80, "Alpha passthrough: 0x80");
    }

    // Yellow: HSV(60, 1, 1) -> RGB(255, 255, 0)
    {
        u32 rgba = hsv_to_rgba(60.0f, 1.0f, 1.0f, 0xFF);
        u8 r = (rgba >> 24) & 0xFF;
        u8 g = (rgba >> 16) & 0xFF;
        u8 b = (rgba >> 8)  & 0xFF;
        ASSERT(r == 255 && g == 255 && b == 0,
               "Yellow: HSV(60,1,1) -> RGB(255,255,0)");
    }

    // Cyan: HSV(180, 1, 1) -> RGB(0, 255, 255)
    {
        u32 rgba = hsv_to_rgba(180.0f, 1.0f, 1.0f, 0xFF);
        u8 r = (rgba >> 24) & 0xFF;
        u8 g = (rgba >> 16) & 0xFF;
        u8 b = (rgba >> 8)  & 0xFF;
        ASSERT(r == 0 && g == 255 && b == 255,
               "Cyan: HSV(180,1,1) -> RGB(0,255,255)");
    }

    // Negative hue wraps: HSV(-60, 1, 1) -> same as HSV(300, 1, 1) = Magenta
    {
        u32 rgba = hsv_to_rgba(-60.0f, 1.0f, 1.0f, 0xFF);
        u8 r = (rgba >> 24) & 0xFF;
        u8 g = (rgba >> 16) & 0xFF;
        u8 b = (rgba >> 8)  & 0xFF;
        ASSERT(r == 255 && g == 0 && b == 255,
               "Magenta via negative hue: HSV(-60,1,1)");
    }

    // Hue > 360 wraps: HSV(480, 1, 1) -> same as HSV(120, 1, 1) = Green
    {
        u32 rgba = hsv_to_rgba(480.0f, 1.0f, 1.0f, 0xFF);
        u8 r = (rgba >> 24) & 0xFF;
        u8 g = (rgba >> 16) & 0xFF;
        u8 b = (rgba >> 8)  & 0xFF;
        ASSERT(r == 0 && g == 255 && b == 0,
               "Hue wrap: HSV(480,1,1) -> Green");
    }
}

// ─── Test: Gravity force direction ──────────────────────────────────────────

static void test_gravity_direction(void) {
    println("--- Gravity force direction tests ---");

    // Test: particle at (0,0), attractor at (100,0) -> force should point right (+x)
    {
        f32 px = 0.0f, py = 0.0f;
        f32 ax_pos = 100.0f, ay_pos = 0.0f;
        f32 mass = 800.0f;
        f32 gravityStrength = 20.0f;

        f32 dx = ax_pos - px;
        f32 dy = ay_pos - py;
        f32 distSq = dx * dx + dy * dy;
        f32 softening = 100.0f;
        f32 dist = sqrtf(distSq + softening);
        f32 force = gravityStrength * mass / (dist * dist * dist);

        f32 fx = dx * force;
        f32 fy = dy * force;

        ASSERT(fx > 0.0f, "Force points right (+x) toward attractor at (100,0)");
        ASSERT_NEAR(fy, 0.0f, 0.001f, "Force y-component is ~0 for horizontal alignment");
    }

    // Test: particle at (0,0), attractor at (0,100) -> force should point down (+y)
    {
        f32 px = 0.0f, py = 0.0f;
        f32 ax_pos = 0.0f, ay_pos = 100.0f;
        f32 mass = 800.0f;
        f32 gravityStrength = 20.0f;

        f32 dx = ax_pos - px;
        f32 dy = ay_pos - py;
        f32 distSq = dx * dx + dy * dy;
        f32 softening = 100.0f;
        f32 dist = sqrtf(distSq + softening);
        f32 force = gravityStrength * mass / (dist * dist * dist);

        f32 fx = dx * force;
        f32 fy = dy * force;

        ASSERT_NEAR(fx, 0.0f, 0.001f, "Force x-component is ~0 for vertical alignment");
        ASSERT(fy > 0.0f, "Force points down (+y) toward attractor at (0,100)");
    }

    // Test: inverse-square-ish falloff (closer = stronger force)
    {
        f32 mass = 800.0f;
        f32 gravityStrength = 20.0f;
        f32 softening = 100.0f;

        // Near particle (dist=50)
        f32 dx_near = 50.0f;
        f32 dist_near = sqrtf(dx_near * dx_near + softening);
        f32 force_near = gravityStrength * mass / (dist_near * dist_near * dist_near);
        f32 fx_near = dx_near * force_near;

        // Far particle (dist=200)
        f32 dx_far = 200.0f;
        f32 dist_far = sqrtf(dx_far * dx_far + softening);
        f32 force_far = gravityStrength * mass / (dist_far * dist_far * dist_far);
        f32 fx_far = dx_far * force_far;

        ASSERT(fx_near > fx_far, "Closer particle feels stronger force than farther one");
    }

    // Test: force is attractive (toward attractor), not repulsive
    {
        f32 px = 200.0f, py = 200.0f;
        f32 ax_pos = 100.0f, ay_pos = 100.0f;
        f32 mass = 800.0f;
        f32 gravityStrength = 20.0f;

        f32 dx = ax_pos - px; // -100
        f32 dy = ay_pos - py; // -100
        f32 distSq = dx * dx + dy * dy;
        f32 softening = 100.0f;
        f32 dist = sqrtf(distSq + softening);
        f32 force = gravityStrength * mass / (dist * dist * dist);

        f32 fx = dx * force;
        f32 fy = dy * force;

        ASSERT(fx < 0.0f, "Force x is negative (pulls left toward attractor)");
        ASSERT(fy < 0.0f, "Force y is negative (pulls up toward attractor)");
    }
}

// ─── Test: Particle ring spawning ───────────────────────────────────────────

static void test_spawn_ring(void) {
    println("--- Spawn ring tests ---");

    PBRandSeed(42);
    test_numParticles = 0;

    f32 cx = 256.0f;
    f32 cy = 256.0f;
    f32 radius = 100.0f;
    int count = 20;

    spawn_ring(cx, cy, radius, count);

    ASSERT(test_numParticles == count, "Spawned correct number of particles");

    // Verify all particles are alive
    {
        bool all_alive = true;
        for (int i = 0; i < test_numParticles; i++) {
            if (!test_particles[i].alive) { all_alive = false; break; }
        }
        ASSERT(all_alive, "All spawned particles are alive");
    }

    // Verify particles are approximately at the right radius (within randomness range)
    // The random offset is +/- 10, so radius should be in [radius-10, radius+10]
    {
        bool radius_ok = true;
        for (int i = 0; i < test_numParticles; i++) {
            f32 dx = test_particles[i].x - cx;
            f32 dy = test_particles[i].y - cy;
            f32 dist = sqrtf(dx * dx + dy * dy);
            // radius +/- 10 randomness, then cos/sin scaling
            if (dist < (radius - 11.0f) || dist > (radius + 11.0f)) {
                radius_ok = false;
                break;
            }
        }
        ASSERT(radius_ok, "All particles within expected radius band (r +/- 11)");
    }

    // Verify particles have non-zero velocity (tangential)
    {
        bool has_velocity = true;
        for (int i = 0; i < test_numParticles; i++) {
            f32 speed = sqrtf(test_particles[i].vx * test_particles[i].vx +
                              test_particles[i].vy * test_particles[i].vy);
            if (speed < 0.5f) { has_velocity = false; break; }
        }
        ASSERT(has_velocity, "All particles have non-zero tangential velocity");
    }

    // Verify hue is set based on angle (first particle at angle 0 should have hue ~0)
    ASSERT_NEAR(test_particles[0].hue, 0.0f, 0.01f,
                "First particle hue is ~0 (angle 0)");

    // Verify does not exceed MAX_PARTICLES
    {
        test_numParticles = MAX_PARTICLES - 5;
        spawn_ring(cx, cy, radius, 20);
        ASSERT(test_numParticles == MAX_PARTICLES,
               "Spawn ring respects MAX_PARTICLES cap");
        test_numParticles = 0; // reset
    }
}

// ─── Test: Trail fading ─────────────────────────────────────────────────────

static void test_trail_fading(void) {
    println("--- Trail fading tests ---");

    // Simulate trail fade logic from update_trails()
    f32 trailFade = 0.3f;
    u8 fadeAmount = (u8)(1 + trailFade * 8.0f);

    // Test: pixel with high alpha fades by fadeAmount
    {
        u32 pixel = 0xFF00FF80; // RGBA with alpha=0x80 (128)
        u8 a = pixel & 0xFF;
        u32 result;
        if (a > fadeAmount) {
            result = (pixel & 0xFFFFFF00) | (a - fadeAmount);
        } else if (a > 0) {
            result = 0;
        } else {
            result = pixel;
        }
        u8 new_a = result & 0xFF;
        ASSERT(new_a == (0x80 - fadeAmount), "Alpha decreases by fadeAmount each step");
        ASSERT(new_a < 0x80, "New alpha is less than original");
    }

    // Test: pixel with very low alpha gets zeroed out
    {
        u8 low_alpha = 2;
        u32 pixel = 0xFF00FF00 | low_alpha;
        u8 a = pixel & 0xFF;
        u32 result;
        if (a > fadeAmount) {
            result = (pixel & 0xFFFFFF00) | (a - fadeAmount);
        } else if (a > 0) {
            result = 0;
        } else {
            result = pixel;
        }
        ASSERT(result == 0, "Low alpha pixel is zeroed out entirely");
    }

    // Test: pixel with zero alpha stays at zero
    {
        u32 pixel = 0;
        u8 a = pixel & 0xFF;
        u32 result;
        if (a > fadeAmount) {
            result = (pixel & 0xFFFFFF00) | (a - fadeAmount);
        } else if (a > 0) {
            result = 0;
        } else {
            result = pixel;
        }
        ASSERT(result == 0, "Zero alpha pixel stays zero");
    }

    // Test: repeated fading eventually reaches zero
    {
        u32 pixel = 0xFF0000FF; // alpha=255
        int steps = 0;
        while ((pixel & 0xFF) > 0 && steps < 1000) {
            u8 a = pixel & 0xFF;
            if (a > fadeAmount) {
                pixel = (pixel & 0xFFFFFF00) | (a - fadeAmount);
            } else {
                pixel = 0;
            }
            steps++;
        }
        ASSERT(pixel == 0, "Repeated fading eventually zeroes pixel");
        ASSERT(steps > 0 && steps < 1000, "Fading takes reasonable number of steps");
    }

    // Test: color channels preserved during fade
    {
        u32 pixel = 0xAABBCCFF; // R=0xAA, G=0xBB, B=0xCC, A=0xFF
        u8 a = pixel & 0xFF;
        u32 result = (pixel & 0xFFFFFF00) | (a - fadeAmount);
        u8 r = (result >> 24) & 0xFF;
        u8 g = (result >> 16) & 0xFF;
        u8 b = (result >> 8) & 0xFF;
        ASSERT(r == 0xAA && g == 0xBB && b == 0xCC,
               "Color channels (RGB) preserved during fade");
    }
}

// ─── Test: Bounds wrapping ──────────────────────────────────────────────────

static void test_bounds_wrapping(void) {
    println("--- Bounds wrapping tests ---");

    // Simulate the wrapping logic from physics_step()
    // if (p->x < 0)        p->x += CANVAS_W;
    // if (p->x >= CANVAS_W) p->x -= CANVAS_W;
    // if (p->y < 0)        p->y += CANVAS_H;
    // if (p->y >= CANVAS_H) p->y -= CANVAS_H;

    // Test: particle going off the right edge
    {
        f32 x = 520.0f;
        if (x < 0)        x += CANVAS_W;
        if (x >= CANVAS_W) x -= CANVAS_W;
        ASSERT(x >= 0.0f && x < (f32)CANVAS_W,
               "Right edge wrap: x=520 wraps into [0, CANVAS_W)");
        ASSERT_NEAR(x, 520.0f - CANVAS_W, 0.01f,
                    "Right edge wrap: x=520 -> x=8");
    }

    // Test: particle going off the left edge
    {
        f32 x = -10.0f;
        if (x < 0)        x += CANVAS_W;
        if (x >= CANVAS_W) x -= CANVAS_W;
        ASSERT(x >= 0.0f && x < (f32)CANVAS_W,
               "Left edge wrap: x=-10 wraps into [0, CANVAS_W)");
        ASSERT_NEAR(x, CANVAS_W - 10.0f, 0.01f,
                    "Left edge wrap: x=-10 -> x=502");
    }

    // Test: particle going off the bottom edge
    {
        f32 y = 600.0f;
        if (y < 0)        y += CANVAS_H;
        if (y >= CANVAS_H) y -= CANVAS_H;
        ASSERT(y >= 0.0f && y < (f32)CANVAS_H,
               "Bottom edge wrap: y=600 wraps into [0, CANVAS_H)");
        ASSERT_NEAR(y, 600.0f - CANVAS_H, 0.01f,
                    "Bottom edge wrap: y=600 -> y=88");
    }

    // Test: particle going off the top edge
    {
        f32 y = -5.0f;
        if (y < 0)        y += CANVAS_H;
        if (y >= CANVAS_H) y -= CANVAS_H;
        ASSERT(y >= 0.0f && y < (f32)CANVAS_H,
               "Top edge wrap: y=-5 wraps into [0, CANVAS_H)");
        ASSERT_NEAR(y, CANVAS_H - 5.0f, 0.01f,
                    "Top edge wrap: y=-5 -> y=507");
    }

    // Test: particle exactly at boundary
    {
        f32 x = (f32)CANVAS_W;
        if (x < 0)        x += CANVAS_W;
        if (x >= CANVAS_W) x -= CANVAS_W;
        ASSERT_NEAR(x, 0.0f, 0.01f,
                    "Exact boundary: x=CANVAS_W wraps to 0");
    }

    // Test: particle well inside bounds stays unchanged
    {
        f32 x = 256.0f;
        f32 y = 256.0f;
        f32 orig_x = x, orig_y = y;
        if (x < 0)        x += CANVAS_W;
        if (x >= CANVAS_W) x -= CANVAS_W;
        if (y < 0)        y += CANVAS_H;
        if (y >= CANVAS_H) y -= CANVAS_H;
        ASSERT_NEAR(x, orig_x, 0.01f, "Interior particle x unchanged");
        ASSERT_NEAR(y, orig_y, 0.01f, "Interior particle y unchanged");
    }
}

// ─── Render callback (required by Playbit app framework) ────────────────────

void render(void) {
    // Display test results in the window
    UIFont font = UIFontMake(PB_STR("mono"), 14, 400);

    UIBox* col = UIColumnBegin();
    col->style.padding = UI_v4(16, 16, 16, 16);
    col->style.childSpace = 4;
    {
        UIText(font, PB_STR("Gravity Simulation Test Suite"));
        UIText(font, PB_STR("─────────────────────────────"));
        UIText(font, UIfmt("Tests passed: %d", tests_passed));
        UIText(font, UIfmt("Tests failed: %d", tests_failed));
        UIText(font, UIfmt("Total:        %d", tests_passed + tests_failed));
        UIText(font, PB_STR(""));
        if (tests_failed == 0) {
            UIText(font, PB_STR("ALL TESTS PASSED"));
        } else {
            UIText(font, PB_STR("SOME TESTS FAILED - check console"));
        }
    }
    UIColumnEnd();
}

// ─── Entry point ────────────────────────────────────────────────────────────

void main(void) {
    PBWindowSetTitle(PBWindowMain(), PB_STR("Gravity Tests"));

    println("========================================");
    println("  Gravity Simulation Test Suite");
    println("========================================");

    test_hsv_to_rgba();
    test_gravity_direction();
    test_spawn_ring();
    test_trail_fading();
    test_bounds_wrapping();

    println("========================================");
    println("  %d/%d tests passed", tests_passed, tests_passed + tests_failed);
    if (tests_failed == 0) {
        println("  ALL TESTS PASSED");
    } else {
        println("  %d TESTS FAILED", tests_failed);
    }
    println("========================================");

    PBApp.onRender = render;
    PBAppMain();
}
