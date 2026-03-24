// Gravitational N-Body Particle Simulation
// A real-time demonstration of orbital mechanics, chaos theory, and emergent behavior.
//
// Particles orbit gravitational attractors with Verlet integration.
// Click anywhere to spawn an attractor. Trails reveal the underlying phase space.
// Nearby initial conditions diverge exponentially — visual proof of chaos.
//
// Built with Playbit's C API: immediate-mode UI, pixel-buffer graphics, event system.

#include <playbit/playbit.h>

#define sqrtf __builtin_sqrtf
#define fmodf __builtin_fmodf

// ─── Configuration ───────────────────────────────────────────────────────────

#define MAX_PARTICLES  500
#define MAX_ATTRACTORS 8
#define CANVAS_W       512
#define CANVAS_H       512
#define TRAIL_ALPHA    0xF0
#define PI             3.14159265f

// ─── Data structures ─────────────────────────────────────────────────────────

typedef struct {
    f32 x, y;     // position
    f32 vx, vy;   // velocity
    f32 hue;      // color based on initial angle
    bool alive;
} Particle;

typedef struct {
    f32 x, y;
    f32 mass;
} Attractor;

// ─── Global state ────────────────────────────────────────────────────────────

static struct {
    Particle  particles[MAX_PARTICLES];
    int       numParticles;

    Attractor attractors[MAX_ATTRACTORS];
    int       numAttractors;

    u32       trail[CANVAS_W * CANVAS_H]; // pixel trail buffer
    bool      showTrails;
    bool      showVectors;
    bool      paused;

    f32       gravity;     // 0..1 slider → maps to 0.5..50
    f32       damping;     // 0..1 slider → maps to 0.995..1.0
    f32       trailFade;   // 0..1 slider → maps to fade speed
    f32       particleSize; // 0..1 slider

    PBColor   particleColor;
    bool      colorPickerOpen;

    // camera (same pattern as paint.c)
    struct {
        f32       scale;
        PBVector2 offset;
    } camera;

    u64       frameCount;
    PBTime    lastFrameTime;
    f32       fps;
} g = {
    .showTrails    = true,
    .showVectors   = false,
    .paused        = false,
    .gravity       = 0.4f,   // mid-range default
    .damping       = 0.7f,   // slight damping
    .trailFade     = 0.3f,
    .particleSize  = 0.3f,
    .numAttractors = 0,
    .numParticles  = 0,
};

// ─── Color utilities ─────────────────────────────────────────────────────────

// HSV to packed RGBA (for velocity/angle-based coloring)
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

// ─── Particle spawning ──────────────────────────────────────────────────────

static void spawn_ring(f32 cx, f32 cy, f32 radius, int count) {
    for (int i = 0; i < count && g.numParticles < MAX_PARTICLES; i++) {
        f32 angle = ((f32)i / (f32)count) * 2.0f * PI;
        f32 r = radius + (f32)((int)(PBRand() % 20) - 10);

        Particle* p = &g.particles[g.numParticles++];
        p->x  = cx + PBCosF32(angle) * r;
        p->y  = cy + PBSinF32(angle) * r;

        // tangential velocity for orbiting
        f32 speed = 1.5f + (f32)(PBRand() % 100) * 0.005f;
        p->vx = -PBSinF32(angle) * speed;
        p->vy =  PBCosF32(angle) * speed;

        p->hue   = angle * (180.0f / PI); // color from position angle
        p->alive = true;
    }
}

static void add_attractor(f32 x, f32 y) {
    if (g.numAttractors >= MAX_ATTRACTORS) return;
    Attractor* a = &g.attractors[g.numAttractors++];
    a->x    = x;
    a->y    = y;
    a->mass = 800.0f + (f32)(PBRand() % 400);
}

// ─── Physics step ────────────────────────────────────────────────────────────

static void physics_step() {
    f32 gravityStrength = 0.5f + g.gravity * 49.5f;  // map 0..1 → 0.5..50
    f32 dampingFactor   = 0.995f + g.damping * 0.005f; // map 0..1 → 0.995..1.0
    f32 dt = 0.016f; // ~60fps timestep

    for (int i = 0; i < g.numParticles; i++) {
        Particle* p = &g.particles[i];
        if (!p->alive) continue;

        f32 ax = 0, ay = 0;

        // gravitational attraction to each attractor
        for (int j = 0; j < g.numAttractors; j++) {
            Attractor* att = &g.attractors[j];
            f32 dx = att->x - p->x;
            f32 dy = att->y - p->y;
            f32 distSq = dx * dx + dy * dy;

            // softening to prevent singularity (gravitational softening, standard in N-body)
            f32 softening = 100.0f;
            f32 dist = sqrtf(distSq + softening);
            f32 force = gravityStrength * att->mass / (dist * dist * dist);

            ax += dx * force;
            ay += dy * force;
        }

        // Verlet-style integration
        p->vx += ax * dt;
        p->vy += ay * dt;

        // damping
        p->vx *= dampingFactor;
        p->vy *= dampingFactor;

        p->x += p->vx;
        p->y += p->vy;

        // update hue based on velocity (speed → color shift)
        f32 speed = sqrtf(p->vx * p->vx + p->vy * p->vy);
        p->hue = fmodf(p->hue + speed * 0.5f, 360.0f);

        // wrap around canvas edges
        if (p->x < 0)        p->x += CANVAS_W;
        if (p->x >= CANVAS_W) p->x -= CANVAS_W;
        if (p->y < 0)        p->y += CANVAS_H;
        if (p->y >= CANVAS_H) p->y -= CANVAS_H;
    }
}

// ─── Trail rendering ─────────────────────────────────────────────────────────

static void update_trails() {
    // fade existing trails
    u8 fadeAmount = (u8)(1 + g.trailFade * 8.0f);
    for (int i = 0; i < CANVAS_W * CANVAS_H; i++) {
        u32 pixel = g.trail[i];
        u8 a = pixel & 0xFF;
        if (a > fadeAmount) {
            g.trail[i] = (pixel & 0xFFFFFF00) | (a - fadeAmount);
        } else if (a > 0) {
            g.trail[i] = 0;
        }
    }

    // stamp particles into trail buffer
    for (int i = 0; i < g.numParticles; i++) {
        Particle* p = &g.particles[i];
        if (!p->alive) continue;

        int px = (int)p->x;
        int py = (int)p->y;
        if (px >= 0 && px < CANVAS_W && py >= 0 && py < CANVAS_H) {
            f32 speed = sqrtf(p->vx * p->vx + p->vy * p->vy);
            f32 brightness = PBClampF32(0.5f + speed * 0.1f, 0.5f, 1.0f);
            g.trail[py * CANVAS_W + px] = hsv_to_rgba(p->hue, 0.9f, brightness, TRAIL_ALPHA);
        }
    }
}

// ─── Setup ───────────────────────────────────────────────────────────────────

static void setup_default_scene() {
    g.numParticles  = 0;
    g.numAttractors = 0;

    // clear trail buffer
    for (int i = 0; i < CANVAS_W * CANVAS_H; i++) g.trail[i] = 0;

    // two attractors — creates a binary star system
    add_attractor(CANVAS_W * 0.35f, CANVAS_H * 0.5f);
    add_attractor(CANVAS_W * 0.65f, CANVAS_H * 0.5f);

    // spawn particles in concentric rings around center
    spawn_ring(CANVAS_W * 0.5f, CANVAS_H * 0.5f, 60.0f,  120);
    spawn_ring(CANVAS_W * 0.5f, CANVAS_H * 0.5f, 120.0f, 150);
    spawn_ring(CANVAS_W * 0.5f, CANVAS_H * 0.5f, 180.0f, 130);

    g.particleColor = UI_rgba(0.4f, 0.8f, 1.0f, 1.0f);
}

// ─── Event handling ──────────────────────────────────────────────────────────

void event(const PBEvent* ev) {
    PBWindow window = PBWindowMain();

    if (ev->type == PBEventType_POINTER_DOWN) {
        PBPointerEvent* pe = (PBPointerEvent*)ev;
        PBVector2 point = PBV2(pe->x, pe->y);

        // only handle clicks outside UI
        bool onUI = !UIBoxIsNil(UIGetHoverBox());
        if (!onUI) {
            // convert screen coords to canvas coords
            PBVector2 winSize = PBWindowGetSize(window);
            f32 cx = (point.x / winSize.x) * CANVAS_W;
            f32 cy = ((point.y - 80.0f) / (winSize.y - 80.0f)) * CANVAS_H; // account for UI bar
            cx = PBClampF32(cx, 0, CANVAS_W - 1);
            cy = PBClampF32(cy, 0, CANVAS_H - 1);

            add_attractor(cx, cy);
            // spawn a ring of particles around the new attractor
            spawn_ring(cx, cy, 40.0f, 50);
        }
    }

    if (ev->type == PBEventType_KEY_DOWN) {
        PBKeyboardEvent* ke = (PBKeyboardEvent*)ev;
        if (ke->keyCode == PBKeyboardKey_Space) {
            g.paused = !g.paused;
        }
        if (ke->keyCode == PBKeyboardKey_R) {
            setup_default_scene();
        }
        if (ke->keyCode == PBKeyboardKey_T) {
            g.showTrails = !g.showTrails;
        }
    }
}

// ─── Render ──────────────────────────────────────────────────────────────────

void render() {
    PBWindow  window  = PBWindowMain();
    PBVector2 winSize = PBWindowGetSize(window);

    // compute FPS
    PBTime now = PBTimeNow();
    if (g.lastFrameTime > 0) {
        f32 dt = (f32)(now - g.lastFrameTime) / 1000000.0f; // ns → ms
        if (dt > 0) g.fps = 1000.0f / dt;
    }
    g.lastFrameTime = now;
    g.frameCount++;

    // ─── physics ───
    if (!g.paused) {
        physics_step();
        if (g.showTrails) update_trails();
    }

    // ─── toolbar ───
    UIBox* toolbar = UIRowBegin();
    toolbar->style.padding = UI_v4(6, 8, 6, 8);
    toolbar->style.childSpace = 8;
    toolbar->style.width = UI_fill(1);
    toolbar->style.backgroundColor = UI_rgba(0.08f, 0.08f, 0.12f, 1.0f);
    {
        UIFont labelFont = UIFontMake(PB_STR("sans"), 11, 500);

        UIButtonP(.text = PB_STR("Reset [R]"));
        if (UIBoxIsClick(UITopBox())) setup_default_scene();

        UIButtonP(.text = g.paused ? PB_STR("Play [Space]") : PB_STR("Pause [Space]"));
        if (UIBoxIsClick(UITopBox())) g.paused = !g.paused;

        // gravity slider
        UIText(labelFont, PB_STR("Gravity:"));
        UIBox* gs = UISlider(&g.gravity);
        gs->style.width = UI_px(80);

        // damping slider
        UIText(labelFont, PB_STR("Damping:"));
        UIBox* ds = UISlider(&g.damping);
        ds->style.width = UI_px(80);

        // trail controls
        UICheckbox(&g.showTrails);
        UIText(labelFont, PB_STR("Trails"));

        UIText(labelFont, PB_STR("Fade:"));
        UIBox* ts = UISlider(&g.trailFade);
        ts->style.width = UI_px(60);

        UIColorPickerSwatch(&g.particleColor, &g.colorPickerOpen);
    }
    UIRowEnd();

    // ─── status bar ───
    UIBox* status = UIRowBegin();
    status->style.padding = UI_v4(2, 6, 2, 6);
    status->style.childSpace = 16;
    status->style.backgroundColor = UI_rgba(0.05f, 0.05f, 0.08f, 1.0f);
    {
        UIFont infoFont = UIFontMake(PB_STR("mono"), 10, 400);
        UIText(infoFont, UIfmt("Particles: %d", g.numParticles));
        UIText(infoFont, UIfmt("Attractors: %d", g.numAttractors));
        UIText(infoFont, UIfmt("FPS: %.0f", g.fps));
        UIText(infoFont, UIfmt("Frame: %llu", g.frameCount));
        UIText(infoFont, PB_STR("Click to add attractor"));
    }
    UIRowEnd();

    // ─── canvas: draw trail buffer ───
    f32 scaleX = winSize.x / (f32)CANVAS_W;
    f32 scaleY = (winSize.y - 80.0f) / (f32)CANVAS_H; // subtract toolbar height
    f32 scale = PBMinF32(scaleX, scaleY);

    if (g.showTrails) {
        // render trail pixels
        for (int y = 0; y < CANVAS_H; y++) {
            for (int x = 0; x < CANVAS_W; x++) {
                u32 pixel = g.trail[y * CANVAS_W + x];
                u8 alpha = pixel & 0xFF;
                if (alpha < 10) continue; // skip near-invisible pixels

                f32 sx = (f32)x * scale;
                f32 sy = (f32)y * scale;
                PBRectangle r = PBRectangleMake(sx, sy, sx + scale + 0.5f, sy + scale + 0.5f);
                PBColor c = PBColorFromRGBAHex(pixel);
                PBDrawRect(r, c);
            }
        }
    }

    // ─── draw attractors (as pulsing squares) ───
    for (int i = 0; i < g.numAttractors; i++) {
        Attractor* att = &g.attractors[i];
        f32 pulse = 4.0f + PBSinF32((f32)g.frameCount * 0.05f + (f32)i) * 2.0f;
        f32 sx = att->x * scale;
        f32 sy = att->y * scale;
        PBRectangle r = PBRectangleMake(sx - pulse, sy - pulse, sx + pulse, sy + pulse);

        // bright white core
        PBDrawRect(r, PBColorFromRGBAHex(0xFFFFFFFF));

        // outer glow
        f32 glowSize = pulse * 2.5f;
        PBRectangle gr = PBRectangleMake(sx - glowSize, sy - glowSize, sx + glowSize, sy + glowSize);
        PBDrawRect(gr, PBColorFromRGBAHex(0x4488FFAA));
    }

    // ─── draw particles ───
    f32 pSize = 1.0f + g.particleSize * 3.0f; // map 0..1 → 1..4 pixel size
    for (int i = 0; i < g.numParticles; i++) {
        Particle* p = &g.particles[i];
        if (!p->alive) continue;

        f32 sx = p->x * scale;
        f32 sy = p->y * scale;
        PBRectangle r = PBRectangleMake(sx - pSize, sy - pSize, sx + pSize, sy + pSize);

        // color from HSV based on particle's evolving hue
        u32 rgba = hsv_to_rgba(p->hue, 0.85f, 1.0f, 0xFF);
        PBDrawRect(r, PBColorFromRGBAHex(rgba));
    }
}

// ─── Entry point ─────────────────────────────────────────────────────────────

void main() {
    PBWindow window = PBWindowMain();
    PBWindowSetTitle(window, PB_STR("N-Body Gravity Simulator"));

    PBRandSeed(42);
    setup_default_scene();

    PBApp.onEvent  = event;
    PBApp.onRender = render;
    PBAppMain();
}
