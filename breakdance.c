// Breakdancing Voxel Demo
// A visually stunning isometric 3D breakdancer made of colored voxels,
// cycling through toprock, windmill, freeze, and headspin moves.
//
// Software "shader" effects: glow, color cycling, chromatic aberration, scanlines.
// Checkerboard dance floor with perspective reflections and beat-synced pulses.
//
// Built with Playbit's C API: immediate-mode UI, PBDrawRect for voxels, trig for animation.

#include <playbit/playbit.h>

#define sqrtf  __builtin_sqrtf
#define fmodf  __builtin_fmodf
#define fabsf  __builtin_fabsf
#define floorf __builtin_floorf

// ─── Configuration ───────────────────────────────────────────────────────────

#define PI          3.14159265f
#define TWO_PI      6.28318530f
#define VOXEL_SIZE  4         // base voxel pixel size
#define MAX_VOXELS  2048      // max voxels in the scene
#define FLOOR_TILES 12        // tiles per side of dance floor
#define BPM_DEFAULT 120       // default beats per minute

// ─── Dance move enumeration ─────────────────────────────────────────────────

typedef enum {
    MOVE_TOPROCK   = 0,  // standing footwork, weight shifting
    MOVE_WINDMILL  = 1,  // rotating body on ground
    MOVE_FREEZE    = 2,  // one-hand stand, held pose
    MOVE_HEADSPIN  = 3,  // spinning on head
    MOVE_COUNT     = 4,
} DanceMove;

static const char* move_names[] = {
    "TOPROCK",
    "WINDMILL",
    "FREEZE",
    "HEADSPIN",
};

// ─── Voxel data structure ────────────────────────────────────────────────────

typedef struct {
    f32 x, y, z;   // 3D position in model space
    u32 color;      // RGBA hex
    u8  bodyPart;   // 0=head, 1=torso, 2=left arm, 3=right arm, 4=left leg, 5=right leg
} Voxel;

// ─── Global state ────────────────────────────────────────────────────────────

static struct {
    Voxel     voxels[MAX_VOXELS];
    int       numVoxels;

    DanceMove currentMove;
    f32       moveTime;       // time within current move cycle
    bool      autoAdvance;    // auto-cycle through moves

    f32       animSpeed;      // 0..1 slider → maps to 0.25..3.0
    f32       camAngle;       // camera orbit angle around Y axis
    f32       camPitch;       // camera pitch

    PBColor   dancerTint;     // user-controlled tint color
    bool      colorPickerOpen;

    bool      showGlow;
    bool      showScanlines;
    bool      showChromatic;
    bool      showReflection;

    u64       frameCount;
    PBTime    startTime;
    PBTime    lastFrameTime;
    f32       fps;
    f32       beatPhase;      // 0..1 cycle on the beat

    int       bpm;
} g = {
    .currentMove     = MOVE_TOPROCK,
    .autoAdvance     = true,
    .animSpeed       = 0.5f,
    .camAngle        = 0.4f,
    .camPitch        = 0.0f,
    .showGlow        = true,
    .showScanlines   = true,
    .showChromatic   = true,
    .showReflection  = true,
    .bpm             = BPM_DEFAULT,
};

// ─── Color utilities ─────────────────────────────────────────────────────────

// HSV to packed RGBA hex
static u32 hsv_to_rgba(f32 h, f32 s, f32 v, u8 a) {
    h = fmodf(h, 360.0f);
    if (h < 0) h += 360.0f;
    f32 c = v * s;
    f32 x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
    f32 m = v - c;

    f32 r1 = 0, g1 = 0, b1 = 0;
    if      (h < 60)  { r1 = c; g1 = x; }
    else if (h < 120) { r1 = x; g1 = c; }
    else if (h < 180) { g1 = c; b1 = x; }
    else if (h < 240) { g1 = x; b1 = c; }
    else if (h < 300) { r1 = x; b1 = c; }
    else              { r1 = c; b1 = x; }

    u8 r = (u8)((r1 + m) * 255.0f);
    u8 gg = (u8)((g1 + m) * 255.0f);
    u8 b = (u8)((b1 + m) * 255.0f);
    return ((u32)r << 24) | ((u32)gg << 16) | ((u32)b << 8) | a;
}

// Blend a tint color onto an RGBA hex value
static u32 apply_tint(u32 rgba, PBColor tint, f32 strength) {
    u8 r = (u8)(rgba >> 24);
    u8 g_c = (u8)(rgba >> 16);
    u8 b = (u8)(rgba >> 8);
    u8 a = (u8)(rgba);

    r = (u8)(r * (1.0f - strength) + (tint.r * 255.0f) * strength);
    g_c = (u8)(g_c * (1.0f - strength) + (tint.g * 255.0f) * strength);
    b = (u8)(b * (1.0f - strength) + (tint.b * 255.0f) * strength);

    return ((u32)r << 24) | ((u32)g_c << 16) | ((u32)b << 8) | a;
}

// ─── Voxel model builder ────────────────────────────────────────────────────
// Builds a simple humanoid from voxel blocks.
// Body part colors: head=yellow, torso=red, L arm=cyan, R arm=magenta, L leg=green, R leg=blue

static void add_voxel(f32 x, f32 y, f32 z, u32 color, u8 bodyPart) {
    if (g.numVoxels >= MAX_VOXELS) return;
    Voxel* v = &g.voxels[g.numVoxels++];
    v->x = x;
    v->y = y;
    v->z = z;
    v->color = color;
    v->bodyPart = bodyPart;
}

// Fill a box of voxels
static void add_box(f32 x0, f32 y0, f32 z0, int sx, int sy, int sz, u32 color, u8 part) {
    for (int ix = 0; ix < sx; ix++)
        for (int iy = 0; iy < sy; iy++)
            for (int iz = 0; iz < sz; iz++)
                add_voxel(x0 + (f32)ix, y0 + (f32)iy, z0 + (f32)iz, color, part);
}

static void build_dancer() {
    g.numVoxels = 0;

    // All coordinates centered around (0,0,0) = base of torso
    // Y axis = up, X = right, Z = forward

    // Head (3x3x3) — yellow/gold
    add_box(-1.5f, 10.0f, -1.5f, 3, 3, 3, 0xFFD700FF, 0);

    // Torso (4x6x3) — red
    add_box(-2.0f, 4.0f, -1.5f, 4, 6, 3, 0xE63946FF, 1);

    // Left arm (2x6x2) — cyan
    add_box(-4.5f, 5.0f, -1.0f, 2, 5, 2, 0x00CED1FF, 2);

    // Right arm (2x6x2) — magenta
    add_box(2.5f, 5.0f, -1.0f, 2, 5, 2, 0xFF69B4FF, 3);

    // Left leg (2x6x2) — green
    add_box(-2.0f, -2.0f, -1.0f, 2, 6, 2, 0x2ECC71FF, 4);

    // Right leg (2x6x2) — blue
    add_box(0.0f, -2.0f, -1.0f, 2, 6, 2, 0x3498DBFF, 5);
}

// ─── 3D transformation helpers ──────────────────────────────────────────────

typedef struct { f32 x, y, z; } Vec3;

static Vec3 rotate_y(Vec3 p, f32 angle) {
    f32 c = PBCosF32(angle);
    f32 s = PBSinF32(angle);
    return (Vec3){ p.x * c + p.z * s, p.y, -p.x * s + p.z * c };
}

static Vec3 rotate_x(Vec3 p, f32 angle) {
    f32 c = PBCosF32(angle);
    f32 s = PBSinF32(angle);
    return (Vec3){ p.x, p.y * c - p.z * s, p.y * s + p.z * c };
}

static Vec3 rotate_z(Vec3 p, f32 angle) {
    f32 c = PBCosF32(angle);
    f32 s = PBSinF32(angle);
    return (Vec3){ p.x * c - p.y * s, p.x * s + p.y * c, p.z };
}

// ─── Pose animation ─────────────────────────────────────────────────────────
// Each body part gets an offset and rotation based on current move and time.

typedef struct {
    Vec3 offset;     // translation offset for the body part
    f32  rotX, rotY, rotZ; // rotation angles
} PartPose;

// Returns pose for a body part based on current move
static PartPose get_pose(u8 bodyPart, f32 t, DanceMove move) {
    PartPose pose = { {0, 0, 0}, 0, 0, 0 };

    f32 s = PBSinF32(t);
    f32 c = PBCosF32(t);
    f32 c2 = PBCosF32(t * 2.0f);

    switch (move) {
    case MOVE_TOPROCK:
        // Standing footwork: body sways, arms pump, legs step
        switch (bodyPart) {
        case 0: // head
            pose.offset = (Vec3){ s * 0.5f, c2 * 0.3f, 0 };
            pose.rotZ = s * 0.15f;
            break;
        case 1: // torso
            pose.offset = (Vec3){ s * 0.8f, PBAbsF32(s) * 0.5f, 0 };
            pose.rotZ = s * 0.1f;
            break;
        case 2: // left arm — pump up
            pose.offset = (Vec3){ -s * 0.5f, c * 2.0f, s * 1.0f };
            pose.rotX = c * 0.8f;
            pose.rotZ = -0.3f + s * 0.3f;
            break;
        case 3: // right arm — pump down
            pose.offset = (Vec3){ s * 0.5f, -c * 2.0f, -s * 1.0f };
            pose.rotX = -c * 0.8f;
            pose.rotZ = 0.3f - s * 0.3f;
            break;
        case 4: // left leg — step forward
            pose.offset = (Vec3){ 0, 0, s * 2.0f };
            pose.rotX = s * 0.4f;
            break;
        case 5: // right leg — step back
            pose.offset = (Vec3){ 0, 0, -s * 2.0f };
            pose.rotX = -s * 0.4f;
            break;
        }
        break;

    case MOVE_WINDMILL:
        // Body rolls on ground, legs sweep in a circle
        {
            f32 roll = t * 1.5f;
            switch (bodyPart) {
            case 0: // head stays low
                pose.offset = (Vec3){ PBCosF32(roll) * 2.0f, -6.0f + PBAbsF32(PBSinF32(roll)) * 2.0f, PBSinF32(roll) * 2.0f };
                pose.rotZ = roll;
                break;
            case 1: // torso rolls
                pose.offset = (Vec3){ PBCosF32(roll) * 1.5f, -5.0f + PBAbsF32(PBSinF32(roll)) * 3.0f, PBSinF32(roll) * 1.5f };
                pose.rotZ = roll * 0.8f;
                pose.rotX = PBSinF32(roll) * 0.5f;
                break;
            case 2: // left arm extended
                pose.offset = (Vec3){ PBCosF32(roll + PI) * 4.0f, -4.0f, PBSinF32(roll + PI) * 3.0f };
                pose.rotZ = roll + PI * 0.5f;
                break;
            case 3: // right arm extended
                pose.offset = (Vec3){ PBCosF32(roll) * 4.0f, -4.0f, PBSinF32(roll) * 3.0f };
                pose.rotZ = roll - PI * 0.5f;
                break;
            case 4: // left leg sweeps
                pose.offset = (Vec3){ PBCosF32(roll + PI * 0.5f) * 5.0f, -2.0f + PBSinF32(roll * 2.0f) * 3.0f, PBSinF32(roll + PI * 0.5f) * 4.0f };
                pose.rotZ = roll + PI;
                pose.rotX = PBSinF32(roll) * 0.6f;
                break;
            case 5: // right leg sweeps opposite
                pose.offset = (Vec3){ PBCosF32(roll - PI * 0.5f) * 5.0f, -2.0f - PBSinF32(roll * 2.0f) * 3.0f, PBSinF32(roll - PI * 0.5f) * 4.0f };
                pose.rotZ = roll;
                pose.rotX = -PBSinF32(roll) * 0.6f;
                break;
            }
        }
        break;

    case MOVE_FREEZE:
        // One-hand stand: body inverted, one arm down, legs in V
        {
            f32 wobble = PBSinF32(t * 3.0f) * 0.08f; // subtle wobble
            switch (bodyPart) {
            case 0: // head — at bottom
                pose.offset = (Vec3){ wobble * 2.0f, -12.0f, 0 };
                pose.rotZ = PI + wobble;
                break;
            case 1: // torso — inverted
                pose.offset = (Vec3){ wobble, -6.0f, 0 };
                pose.rotZ = PI + wobble * 0.5f;
                break;
            case 2: // left arm — supporting (down)
                pose.offset = (Vec3){ -2.0f, -10.0f, 0 };
                pose.rotZ = PI;
                break;
            case 3: // right arm — extended sideways
                pose.offset = (Vec3){ 5.0f + wobble, -4.0f, 0 };
                pose.rotZ = PI * 0.5f + wobble;
                break;
            case 4: // left leg — V shape up-left
                pose.offset = (Vec3){ -3.0f + wobble, 4.0f, -1.0f };
                pose.rotZ = PI + 0.4f + wobble;
                break;
            case 5: // right leg — V shape up-right
                pose.offset = (Vec3){ 3.0f + wobble, 4.0f, 1.0f };
                pose.rotZ = PI - 0.4f + wobble;
                break;
            }
        }
        break;

    case MOVE_HEADSPIN:
        // Spinning on head, body rotates around Y
        {
            f32 spin = t * 3.0f;
            f32 tilt = 0.2f;
            switch (bodyPart) {
            case 0: // head — pivot point
                pose.offset = (Vec3){ 0, -12.0f, 0 };
                pose.rotZ = PI;
                pose.rotY = spin;
                break;
            case 1: // torso spins
                pose.offset = (Vec3){ PBSinF32(spin) * 0.5f, -6.0f, PBCosF32(spin) * 0.5f };
                pose.rotZ = PI + tilt;
                pose.rotY = spin;
                break;
            case 2: // left arm extended for momentum
                pose.offset = (Vec3){ PBCosF32(spin) * 5.0f, -4.0f, PBSinF32(spin) * 5.0f };
                pose.rotY = spin;
                pose.rotZ = PI * 0.7f;
                break;
            case 3: // right arm extended opposite
                pose.offset = (Vec3){ -PBCosF32(spin) * 5.0f, -4.0f, -PBSinF32(spin) * 5.0f };
                pose.rotY = spin;
                pose.rotZ = PI * 0.7f;
                break;
            case 4: // left leg up and spinning
                pose.offset = (Vec3){ PBCosF32(spin + PI * 0.5f) * 3.0f, 2.0f, PBSinF32(spin + PI * 0.5f) * 3.0f };
                pose.rotZ = PI;
                pose.rotY = spin;
                break;
            case 5: // right leg
                pose.offset = (Vec3){ PBCosF32(spin - PI * 0.5f) * 3.0f, 2.0f, PBSinF32(spin - PI * 0.5f) * 3.0f };
                pose.rotZ = PI;
                pose.rotY = spin;
                break;
            }
        }
        break;

    default:
        break;
    }

    return pose;
}

// ─── Isometric projection ────────────────────────────────────────────────────
// Projects a 3D point to 2D screen space with isometric perspective.

typedef struct {
    f32 sx, sy;   // screen position
    f32 depth;    // for depth sorting and size scaling
} Projected;

static Projected project(Vec3 p, f32 centerX, f32 centerY, f32 scale) {
    // Isometric-ish projection: slight perspective
    f32 fov = 200.0f;
    f32 zOffset = 30.0f; // push everything back
    f32 invZ = fov / (fov + p.z + zOffset);

    Projected proj;
    proj.sx = centerX + p.x * scale * invZ;
    proj.sy = centerY - p.y * scale * invZ; // Y is up in model, down on screen
    proj.depth = p.z + zOffset;
    return proj;
}

// ─── Sorting voxels by depth (simple bubble sort, only ~200 voxels) ─────────

typedef struct {
    f32 screenX, screenY;
    f32 depth;
    f32 size;
    u32 color;
} RenderVoxel;

static RenderVoxel renderBuf[MAX_VOXELS];
static int renderCount;

static void sort_render_buffer() {
    // Simple insertion sort (fast enough for ~200 voxels)
    for (int i = 1; i < renderCount; i++) {
        RenderVoxel key = renderBuf[i];
        int j = i - 1;
        while (j >= 0 && renderBuf[j].depth < key.depth) {
            renderBuf[j + 1] = renderBuf[j];
            j--;
        }
        renderBuf[j + 1] = key;
    }
}

// ─── Build render buffer for dancer ──────────────────────────────────────────

static void build_render_buffer(f32 centerX, f32 centerY, f32 voxelScale,
                                 f32 time, DanceMove move, f32 camAng, f32 camPit,
                                 bool isReflection) {
    renderCount = 0;

    for (int i = 0; i < g.numVoxels; i++) {
        Voxel* v = &g.voxels[i];
        PartPose pose = get_pose(v->bodyPart, time, move);

        // Start with voxel's model position
        Vec3 p = { v->x, v->y, v->z };

        // Apply body part rotation (around part center approximation)
        p = rotate_x(p, pose.rotX);
        p = rotate_z(p, pose.rotZ);
        p = rotate_y(p, pose.rotY);

        // Apply offset
        p.x += pose.offset.x;
        p.y += pose.offset.y;
        p.z += pose.offset.z;

        // For reflection: flip Y and dim
        if (isReflection) {
            p.y = -p.y - 6.0f; // mirror below floor
        }

        // Camera rotation
        p = rotate_y(p, camAng);
        p = rotate_x(p, camPit);

        // Project to 2D
        Projected proj = project(p, centerX, centerY, voxelScale);

        // Depth-based size
        f32 fov = 200.0f;
        f32 sizeScale = fov / (fov + proj.depth);
        f32 size = (f32)VOXEL_SIZE * sizeScale;

        if (size < 0.5f) continue; // too small to see

        // Color with beat cycling
        u32 color = v->color;

        // Apply tint
        color = apply_tint(color, g.dancerTint, 0.2f);

        // Beat color cycling — shift hue slightly on the beat
        f32 beatPulse = PBMaxF32(0.0f, 1.0f - g.beatPhase * 4.0f);
        if (beatPulse > 0.01f) {
            u8 r = (u8)(color >> 24);
            u8 gc = (u8)(color >> 16);
            u8 b = (u8)(color >> 8);
            u8 a = (u8)(color);
            r = (u8)PBClampF32((f32)r + beatPulse * 60.0f, 0, 255);
            gc = (u8)PBClampF32((f32)gc + beatPulse * 40.0f, 0, 255);
            b = (u8)PBClampF32((f32)b + beatPulse * 80.0f, 0, 255);
            color = ((u32)r << 24) | ((u32)gc << 16) | ((u32)b << 8) | a;
        }

        // Depth shading: farther voxels are darker
        f32 depthFactor = PBClampF32(sizeScale, 0.3f, 1.0f);
        {
            u8 r = (u8)(color >> 24);
            u8 gc = (u8)(color >> 16);
            u8 b = (u8)(color >> 8);
            u8 a = (u8)(color);
            r = (u8)((f32)r * depthFactor);
            gc = (u8)((f32)gc * depthFactor);
            b = (u8)((f32)b * depthFactor);
            color = ((u32)r << 24) | ((u32)gc << 16) | ((u32)b << 8) | a;
        }

        // Reflection: dim alpha
        if (isReflection) {
            u8 a = (u8)(color);
            a = (u8)((f32)a * 0.3f);
            color = (color & 0xFFFFFF00) | a;
        }

        if (renderCount < MAX_VOXELS) {
            renderBuf[renderCount].screenX = proj.sx;
            renderBuf[renderCount].screenY = proj.sy;
            renderBuf[renderCount].depth = proj.depth;
            renderBuf[renderCount].size = size;
            renderBuf[renderCount].color = color;
            renderCount++;
        }
    }
}

// ─── Draw the dance floor ────────────────────────────────────────────────────

static void draw_floor(f32 centerX, f32 floorY, f32 scale, f32 camAng, f32 camPit) {
    f32 tileSize = 3.0f;
    f32 beatPulse = PBMaxF32(0.0f, 1.0f - g.beatPhase * 3.0f);

    for (int ix = -FLOOR_TILES / 2; ix < FLOOR_TILES / 2; ix++) {
        for (int iz = -FLOOR_TILES / 2; iz < FLOOR_TILES / 2; iz++) {
            // Tile corners in 3D
            f32 x0 = (f32)ix * tileSize;
            f32 z0 = (f32)iz * tileSize;
            f32 floorLevel = -3.0f; // floor is below dancer

            Vec3 center3d = { x0 + tileSize * 0.5f, floorLevel, z0 + tileSize * 0.5f };
            center3d = rotate_y(center3d, camAng);
            center3d = rotate_x(center3d, camPit);

            Projected proj = project(center3d, centerX, floorY, scale);
            f32 fov = 200.0f;
            f32 sizeScale = fov / (fov + proj.depth);
            f32 tileScreenSize = tileSize * scale * sizeScale;

            if (tileScreenSize < 1.0f) continue;

            // Checkerboard pattern
            bool dark = ((ix + iz) & 1) == 0;
            u32 baseColor;
            if (dark) {
                baseColor = 0x1A1A2EFF;
            } else {
                baseColor = 0x2D2D44FF;
            }

            // Beat flash on tiles near center
            f32 distFromCenter = sqrtf((f32)(ix * ix + iz * iz));
            if (distFromCenter < 3.0f && beatPulse > 0.01f) {
                u8 r = (u8)(baseColor >> 24);
                u8 gc = (u8)(baseColor >> 16);
                u8 b = (u8)(baseColor >> 8);
                f32 flash = beatPulse * (1.0f - distFromCenter / 3.0f);
                r = (u8)PBClampF32((f32)r + flash * 100.0f, 0, 255);
                gc = (u8)PBClampF32((f32)gc + flash * 50.0f, 0, 255);
                b = (u8)PBClampF32((f32)b + flash * 150.0f, 0, 255);
                baseColor = ((u32)r << 24) | ((u32)gc << 16) | ((u32)b << 8) | 0xFF;
            }

            PBRectangle rect = PBRectangleMake(
                proj.sx - tileScreenSize * 0.5f,
                proj.sy - tileScreenSize * 0.25f,  // squash for perspective
                proj.sx + tileScreenSize * 0.5f,
                proj.sy + tileScreenSize * 0.25f
            );

            PBDrawRect(rect, PBColorFromRGBAHex(baseColor));
        }
    }
}

// ─── Draw glow effect around dancer ──────────────────────────────────────────

static void draw_glow(f32 centerX, f32 centerY, f32 glowRadius) {
    if (!g.showGlow) return;

    f32 beatPulse = PBMaxF32(0.0f, 1.0f - g.beatPhase * 3.0f);
    f32 pulseExtra = beatPulse * 20.0f;

    // Multiple layered rectangles for glow approximation
    int layers = 8;
    for (int i = layers; i >= 0; i--) {
        f32 t = (f32)i / (f32)layers;
        f32 radius = (glowRadius + pulseExtra) * (1.0f + t * 2.0f);
        u8 alpha = (u8)(30.0f * (1.0f - t));

        // Color shifts with time
        f32 hue = fmodf(g.moveTime * 30.0f + (f32)i * 20.0f, 360.0f);
        u32 glowColor = hsv_to_rgba(hue, 0.6f, 0.8f, alpha);

        PBRectangle rect = PBRectangleMake(
            centerX - radius,
            centerY - radius,
            centerX + radius,
            centerY + radius
        );
        PBDrawRect(rect, PBColorFromRGBAHex(glowColor));
    }
}

// ─── Draw scanline overlay ───────────────────────────────────────────────────

static void draw_scanlines(f32 winW, f32 winH) {
    if (!g.showScanlines) return;

    f32 lineSpacing = 4.0f;
    for (f32 y = 0; y < winH; y += lineSpacing) {
        PBRectangle line = PBRectangleMake(0, y, winW, y + 1.0f);
        PBDrawRect(line, PBColorFromRGBAHex(0x00000030));
    }
}

// ─── Draw chromatic aberration (offset RGB channels) ─────────────────────────

static void draw_voxels_chromatic() {
    if (!g.showChromatic) {
        // Normal render — draw all voxels straight
        for (int i = 0; i < renderCount; i++) {
            RenderVoxel* rv = &renderBuf[i];
            PBRectangle rect = PBRectangleMake(
                rv->screenX - rv->size * 0.5f,
                rv->screenY - rv->size * 0.5f,
                rv->screenX + rv->size * 0.5f,
                rv->screenY + rv->size * 0.5f
            );
            PBDrawRect(rect, PBColorFromRGBAHex(rv->color));
        }
        return;
    }

    // Chromatic aberration: draw R, G, B channels with slight offsets
    f32 offset = 1.5f + PBSinF32(g.moveTime * 0.5f) * 0.5f;

    // Red channel (offset left)
    for (int i = 0; i < renderCount; i++) {
        RenderVoxel* rv = &renderBuf[i];
        u8 r = (u8)(rv->color >> 24);
        u8 a = (u8)(rv->color);
        if (r < 10) continue;
        u32 redOnly = ((u32)r << 24) | (0x00 << 16) | (0x00 << 8) | (a / 2);
        PBRectangle rect = PBRectangleMake(
            rv->screenX - rv->size * 0.5f - offset,
            rv->screenY - rv->size * 0.5f,
            rv->screenX + rv->size * 0.5f - offset,
            rv->screenY + rv->size * 0.5f
        );
        PBDrawRect(rect, PBColorFromRGBAHex(redOnly));
    }

    // Green channel (center, slightly up)
    for (int i = 0; i < renderCount; i++) {
        RenderVoxel* rv = &renderBuf[i];
        u8 gc = (u8)(rv->color >> 16);
        u8 a = (u8)(rv->color);
        if (gc < 10) continue;
        u32 greenOnly = ((u32)0x00 << 24) | ((u32)gc << 16) | (0x00 << 8) | (a / 2);
        PBRectangle rect = PBRectangleMake(
            rv->screenX - rv->size * 0.5f,
            rv->screenY - rv->size * 0.5f - offset * 0.5f,
            rv->screenX + rv->size * 0.5f,
            rv->screenY + rv->size * 0.5f - offset * 0.5f
        );
        PBDrawRect(rect, PBColorFromRGBAHex(greenOnly));
    }

    // Blue channel (offset right)
    for (int i = 0; i < renderCount; i++) {
        RenderVoxel* rv = &renderBuf[i];
        u8 b = (u8)(rv->color >> 8);
        u8 a = (u8)(rv->color);
        if (b < 10) continue;
        u32 blueOnly = ((u32)0x00 << 24) | (0x00 << 16) | ((u32)b << 8) | (a / 2);
        PBRectangle rect = PBRectangleMake(
            rv->screenX - rv->size * 0.5f + offset,
            rv->screenY - rv->size * 0.5f,
            rv->screenX + rv->size * 0.5f + offset,
            rv->screenY + rv->size * 0.5f
        );
        PBDrawRect(rect, PBColorFromRGBAHex(blueOnly));
    }

    // Full color pass on top (blended)
    for (int i = 0; i < renderCount; i++) {
        RenderVoxel* rv = &renderBuf[i];
        PBRectangle rect = PBRectangleMake(
            rv->screenX - rv->size * 0.5f,
            rv->screenY - rv->size * 0.5f,
            rv->screenX + rv->size * 0.5f,
            rv->screenY + rv->size * 0.5f
        );
        // Draw with slightly reduced alpha to let chromatic bleed through
        u32 col = (rv->color & 0xFFFFFF00) | (u8)((f32)(rv->color & 0xFF) * 0.7f);
        PBDrawRect(rect, PBColorFromRGBAHex(col));
    }
}

// ─── Event handling ──────────────────────────────────────────────────────────

void event(const PBEvent* ev) {
    if (ev->type == PBEventType_KEY_DOWN) {
        PBKeyboardEvent* ke = (PBKeyboardEvent*)ev;

        // Number keys 1-4 to switch moves
        if (ke->keyCode == PBKeyboardKey_1) { g.currentMove = MOVE_TOPROCK; g.moveTime = 0; }
        if (ke->keyCode == PBKeyboardKey_2) { g.currentMove = MOVE_WINDMILL; g.moveTime = 0; }
        if (ke->keyCode == PBKeyboardKey_3) { g.currentMove = MOVE_FREEZE; g.moveTime = 0; }
        if (ke->keyCode == PBKeyboardKey_4) { g.currentMove = MOVE_HEADSPIN; g.moveTime = 0; }

        // Space to toggle auto-advance
        if (ke->keyCode == PBKeyboardKey_Space) {
            g.autoAdvance = !g.autoAdvance;
        }
    }
}

// ─── Render ──────────────────────────────────────────────────────────────────

void render() {
    PBWindow  window  = PBWindowMain();
    PBVector2 winSize = PBWindowGetSize(window);

    // Compute timing
    PBTime now = PBTimeNow();
    if (g.startTime == 0) g.startTime = now;
    if (g.lastFrameTime > 0) {
        f32 dt = (f32)(now - g.lastFrameTime) / 1000000.0f;
        if (dt > 0) g.fps = 1000.0f / dt;
    }
    g.lastFrameTime = now;
    g.frameCount++;

    // Animation speed mapping: 0..1 → 0.25..3.0
    f32 speed = 0.25f + g.animSpeed * 2.75f;
    f32 elapsed = (f32)(now - g.startTime) / 1000000000.0f; // seconds
    g.moveTime = elapsed * speed;

    // Beat sync
    f32 beatInterval = 60.0f / (f32)g.bpm; // seconds per beat
    g.beatPhase = fmodf(elapsed, beatInterval) / beatInterval;

    // Auto-advance moves every ~4 beats
    if (g.autoAdvance) {
        f32 moveDuration = beatInterval * 8.0f; // 8 beats per move
        int moveIdx = (int)(elapsed / moveDuration);
        g.currentMove = (DanceMove)(moveIdx % MOVE_COUNT);
    }

    // Camera slowly orbits
    g.camAngle = PBSinF32(elapsed * 0.15f) * 0.6f;
    g.camPitch = 0.25f + PBSinF32(elapsed * 0.1f) * 0.1f;

    // ─── Background ───
    // Dark background that pulses with beat
    f32 beatPulse = PBMaxF32(0.0f, 1.0f - g.beatPhase * 3.0f);
    {
        f32 bgR = 0.04f + beatPulse * 0.03f;
        f32 bgG = 0.03f + beatPulse * 0.01f;
        f32 bgB = 0.08f + beatPulse * 0.06f;
        PBRectangle bgRect = PBRectangleMake(0, 0, winSize.x, winSize.y);
        PBColor bgColor = PBColorFromRGBA(bgR, bgG, bgB, 1.0f);
        PBDrawRect(bgRect, bgColor);
    }

    // ─── UI Toolbar ───
    UIBox* toolbar = UIRowBegin();
    toolbar->style.padding = UI_v4(6, 8, 6, 8);
    toolbar->style.childSpace = 8;
    toolbar->style.width = UI_fill(1);
    toolbar->style.backgroundColor = UI_rgba(0.06f, 0.06f, 0.10f, 1.0f);
    {
        UIFont labelFont = UIFontMake(PB_STR("sans"), 11, 500);
        UIFont titleFont = UIFontMake(PB_STR("sans"), 13, 700);

        // Current move name
        UIText(titleFont, UIfmt("[ %s ]", move_names[g.currentMove]));

        // Move buttons
        UIButtonP(.text = PB_STR("Toprock"));
        if (UIBoxIsClick(UITopBox())) { g.currentMove = MOVE_TOPROCK; g.autoAdvance = false; }

        UIButtonP(.text = PB_STR("Windmill"));
        if (UIBoxIsClick(UITopBox())) { g.currentMove = MOVE_WINDMILL; g.autoAdvance = false; }

        UIButtonP(.text = PB_STR("Freeze"));
        if (UIBoxIsClick(UITopBox())) { g.currentMove = MOVE_FREEZE; g.autoAdvance = false; }

        UIButtonP(.text = PB_STR("Headspin"));
        if (UIBoxIsClick(UITopBox())) { g.currentMove = MOVE_HEADSPIN; g.autoAdvance = false; }

        // Speed slider
        UIText(labelFont, PB_STR("Speed:"));
        UIBox* ss = UISlider(&g.animSpeed);
        ss->style.width = UI_px(70);

        // Tint color picker
        UIColorPickerSwatch(&g.dancerTint, &g.colorPickerOpen);
    }
    UIRowEnd();

    // ─── Effects toolbar ───
    UIBox* effectsBar = UIRowBegin();
    effectsBar->style.padding = UI_v4(4, 6, 4, 6);
    effectsBar->style.childSpace = 10;
    effectsBar->style.width = UI_fill(1);
    effectsBar->style.backgroundColor = UI_rgba(0.05f, 0.05f, 0.08f, 1.0f);
    {
        UIFont labelFont = UIFontMake(PB_STR("sans"), 10, 400);
        UIFont monoFont  = UIFontMake(PB_STR("mono"), 10, 400);

        UICheckbox(&g.showGlow);
        UIText(labelFont, PB_STR("Glow"));

        UICheckbox(&g.showScanlines);
        UIText(labelFont, PB_STR("Scanlines"));

        UICheckbox(&g.showChromatic);
        UIText(labelFont, PB_STR("Chromatic"));

        UICheckbox(&g.showReflection);
        UIText(labelFont, PB_STR("Reflection"));

        UICheckbox(&g.autoAdvance);
        UIText(labelFont, PB_STR("Auto-cycle"));

        // BPM display
        UIText(monoFont, UIfmt("BPM: %d", g.bpm));

        // FPS display
        UIText(monoFont, UIfmt("FPS: %.0f", g.fps));

        UIText(monoFont, UIfmt("Voxels: %d", g.numVoxels));
    }
    UIRowEnd();

    // ─── Scene rendering area ───
    f32 toolbarHeight = 70.0f; // approximate height of both toolbars
    f32 sceneX = winSize.x * 0.5f;
    f32 sceneY = toolbarHeight + (winSize.y - toolbarHeight) * 0.45f;
    f32 voxelScale = PBMinF32(winSize.x, winSize.y - toolbarHeight) * 0.035f;

    // Draw glow behind dancer
    draw_glow(sceneX, sceneY, 40.0f);

    // Draw dance floor
    draw_floor(sceneX, sceneY + 50.0f, voxelScale, g.camAngle, g.camPitch);

    // Draw reflection (dancer mirrored below floor)
    if (g.showReflection) {
        build_render_buffer(sceneX, sceneY + 100.0f, voxelScale,
                            g.moveTime, g.currentMove, g.camAngle, g.camPitch, true);
        sort_render_buffer();
        // Draw without chromatic for reflections (simpler)
        for (int i = 0; i < renderCount; i++) {
            RenderVoxel* rv = &renderBuf[i];
            PBRectangle rect = PBRectangleMake(
                rv->screenX - rv->size * 0.5f,
                rv->screenY - rv->size * 0.5f,
                rv->screenX + rv->size * 0.5f,
                rv->screenY + rv->size * 0.5f
            );
            PBDrawRect(rect, PBColorFromRGBAHex(rv->color));
        }
    }

    // Draw the dancer (main)
    build_render_buffer(sceneX, sceneY, voxelScale,
                        g.moveTime, g.currentMove, g.camAngle, g.camPitch, false);
    sort_render_buffer();
    draw_voxels_chromatic();

    // Draw scanline overlay
    draw_scanlines(winSize.x, winSize.y);

    // ─── Beat indicator (bottom strip) ───
    {
        f32 barH = 4.0f;
        f32 barW = winSize.x * (1.0f - g.beatPhase);
        u32 barColor = hsv_to_rgba(fmodf(elapsed * 60.0f, 360.0f), 0.8f, 0.9f, 0xCC);
        PBRectangle barRect = PBRectangleMake(0, winSize.y - barH, barW, winSize.y);
        PBDrawRect(barRect, PBColorFromRGBAHex(barColor));
    }
}

// ─── Entry point ─────────────────────────────────────────────────────────────

void main() {
    PBWindow window = PBWindowMain();
    PBWindowSetTitle(window, PB_STR("Breakdance Voxel Demo"));

    PBRandSeed(42);

    // Build the voxel dancer model
    build_dancer();

    // Default tint color (warm neon pink)
    g.dancerTint = PBColorFromRGBA(1.0f, 0.4f, 0.8f, 1.0f);

    PBApp.onEvent  = event;
    PBApp.onRender = render;
    PBAppMain();
}
