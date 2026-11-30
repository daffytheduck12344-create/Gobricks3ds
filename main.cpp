#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include "vshader_shbin.h"

#define CLEAR_COLOR_SKY 0x6EC4FFFF // Classic 2015 Roblox sky blue

struct Vertex {
    float x, y, z;
    float nx, ny, nz;
    u32 color; // ABGR or RGBA depending on GPU_UNSIGNED_BYTE order -> 0xAABBGGRR in little-endian
};

// Helper to convert 0xRRGGBBAA to little-endian 0xAABBGGRR for GPU_UNSIGNED_BYTE
static inline u32 rgba(u8 r, u8 g, u8 b, u8 a = 255) {
    return ((u32)a << 24) | ((u32)b << 16) | ((u32)g << 8) | (u32)r;
}

// Classic 2015 Roblox Noob colors (matching reference image)
static const u32 COL_NOOB_YELLOW = rgba(245, 205, 48);
static const u32 COL_NOOB_BLUE   = rgba(13, 105, 172);
static const u32 COL_NOOB_GREEN  = rgba(164, 189, 71);
static const u32 COL_FACE_BLACK  = rgba(20, 20, 20);

enum BlockType {
    BLOCK_NORMAL = 0,
    BLOCK_SPAWN  = 1,
    BLOCK_KILL   = 2,
    BLOCK_GOAL   = 3,
    BLOCK_CLOUD  = 4
};

struct Block {
    float x, y, z;       // center
    float sx, sy, sz;    // full size
    u32 color;
    BlockType type;
};

static DVLB_s* vshader_dvlb = nullptr;
static shaderProgram_s program;
static int uLoc_projection = -1;
static int uLoc_modelView  = -1;

// Unit cube vertex buffer (36 vertices)
static Vertex* cubeVBO = nullptr;

static void buildUnitCube() {
    cubeVBO = (Vertex*)linearAlloc(sizeof(Vertex) * 36);
    const float p = 0.5f, n = -0.5f;
    struct Face { float v[4][3]; float norm[3]; };
    const Face faces[6] = {
        {{{n,n,p},{p,n,p},{p,p,p},{n,p,p}}, { 0, 0, 1}}, // Front (+Z)
        {{{p,n,n},{n,n,n},{n,p,n},{p,p,n}}, { 0, 0,-1}}, // Back (-Z)
        {{{n,p,p},{p,p,p},{p,p,n},{n,p,n}}, { 0, 1, 0}}, // Top (+Y)
        {{{n,n,n},{p,n,n},{p,n,p},{n,n,p}}, { 0,-1, 0}}, // Bottom (-Y)
        {{{p,n,p},{p,n,n},{p,p,n},{p,p,p}}, { 1, 0, 0}}, // Right (+X)
        {{{n,n,n},{n,n,p},{n,p,p},{n,p,n}}, {-1, 0, 0}}, // Left (-X)
    };
    int idx = 0;
    for (int f = 0; f < 6; ++f) {
        const int tri[6] = {0, 1, 2, 0, 2, 3};
        for (int t = 0; t < 6; ++t) {
            int vi = tri[t];
            cubeVBO[idx++] = {
                faces[f].v[vi][0], faces[f].v[vi][1], faces[f].v[vi][2],
                faces[f].norm[0], faces[f].norm[1], faces[f].norm[2],
                0xFFFFFFFF
            };
        }
    }
}

// Draw a colored box using the unit cube VBO and vertex color constant via TexEnv or per-draw VBO tint
// Since PICA200 vertex attributes use v2 color, we set a single uniform-like color via C3D_TexEnv or
// update a small dynamic VBO / TexEnv0 constant. Using TexEnv0 constant color is fast & clean!
static void drawBox(const C3D_Mtx& view, float x, float y, float z,
                    float sx, float sy, float sz, u32 color, float rotY = 0.0f, float rotX = 0.0f) {
    C3D_Mtx model, mv;
    Mtx_Identity(&model);
    Mtx_Translate(&model, x, y, z, true);
    if (rotY != 0.0f) Mtx_RotateY(&model, rotY, true);
    if (rotX != 0.0f) Mtx_RotateX(&model, rotX, true);
    Mtx_Scale(&model, sx, sy, sz);
    Mtx_Multiply(&mv, &view, &model);

    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_modelView, &mv);

    // Multiply shaded white vertex color by the block's RGBA color in TexEnv 0
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvColor(env, color);
    C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_CONSTANT, 0);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
    C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);

    C3D_DrawArrays(GPU_TRIANGLES, 0, 36);
}

// Draw classic R6 Noob character matching the reference image
static void drawNoobCharacter(const C3D_Mtx& view, float px, float py, float pz,
                              float yaw, float walkPhase, float toolSwing) {
    // R6 proportions (1 stud = 0.5 units; total height ~ 2.5 units)
    // Legs: 0.5 x 1.0 x 0.5, Torso: 1.0 x 1.0 x 0.5, Arms: 0.5 x 1.0 x 0.5, Head: 0.6 x 0.6 x 0.6
    float legSwing = sinf(walkPhase) * 0.55f;
    float armSwing = -legSwing;

    auto drawPart = [&](float ox, float oy, float oz, float sx, float sy, float sz,
                        u32 col, float limbPitch) {
        C3D_Mtx model, mv;
        Mtx_Identity(&model);
        Mtx_Translate(&model, px, py, pz, true);
        Mtx_RotateY(&model, yaw, true);
        Mtx_Translate(&model, ox, oy, oz, true);
        if (limbPitch != 0.0f) {
            // Pivot near top of limb
            Mtx_Translate(&model, 0.0f, sy * 0.4f, 0.0f, true);
            Mtx_RotateX(&model, limbPitch, true);
            Mtx_Translate(&model, 0.0f, -sy * 0.4f, 0.0f, true);
        }
        Mtx_Scale(&model, sx, sy, sz);
        Mtx_Multiply(&mv, &view, &model);

        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_modelView, &mv);
        C3D_TexEnv* env = C3D_GetTexEnv(0);
        C3D_TexEnvInit(env);
        C3D_TexEnvColor(env, col);
        C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_CONSTANT, 0);
        C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
        C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
        C3D_DrawArrays(GPU_TRIANGLES, 0, 36);
    };

    // Olive-green legs
    drawPart(-0.26f, 0.50f, 0.0f, 0.48f, 1.0f, 0.50f, COL_NOOB_GREEN,  legSwing);
    drawPart( 0.26f, 0.50f, 0.0f, 0.48f, 1.0f, 0.50f, COL_NOOB_GREEN, -legSwing);

    // Blue torso
    drawPart(0.0f, 1.50f, 0.0f, 1.00f, 1.0f, 0.50f, COL_NOOB_BLUE, 0.0f);

    // Yellow arms
    drawPart(-0.76f, 1.50f, 0.0f, 0.48f, 1.0f, 0.50f, COL_NOOB_YELLOW, armSwing);
    drawPart( 0.76f, 1.50f, 0.0f, 0.48f, 1.0f, 0.50f, COL_NOOB_YELLOW, -armSwing - toolSwing);

    // Yellow head
    drawPart(0.0f, 2.32f, 0.0f, 0.62f, 0.62f, 0.62f, COL_NOOB_YELLOW, 0.0f);

    // Classic ":)" smile face on +Z front of head
    drawPart(-0.11f, 2.38f, 0.315f, 0.07f, 0.13f, 0.02f, COL_FACE_BLACK, 0.0f); // Left eye
    drawPart( 0.11f, 2.38f, 0.315f, 0.07f, 0.13f, 0.02f, COL_FACE_BLACK, 0.0f); // Right eye
    drawPart(-0.11f, 2.22f, 0.315f, 0.06f, 0.05f, 0.02f, COL_FACE_BLACK, 0.0f); // Smile left
    drawPart( 0.00f, 2.18f, 0.315f, 0.18f, 0.05f, 0.02f, COL_FACE_BLACK, 0.0f); // Smile bottom
    drawPart( 0.11f, 2.22f, 0.315f, 0.06f, 0.05f, 0.02f, COL_FACE_BLACK, 0.0f); // Smile right
}

static std::vector<Block> worldBlocks;

static void initWorld() {
    worldBlocks.clear();

    // Classic studded gray baseplate (checkerboard tiles for unmistakable Roblox stud-grid look)
    const int grid = 12;
    const float tileSize = 2.0f;
    for (int gx = -grid; gx < grid; ++gx) {
        for (int gz = -grid; gz < grid; ++gz) {
            bool even = ((gx + gz) & 1) == 0;
            u32 col = even ? rgba(163, 162, 165) : rgba(152, 151, 154);
            worldBlocks.push_back({
                (gx + 0.5f) * tileSize, -0.5f, (gz + 0.5f) * tileSize,
                tileSize, 1.0f, tileSize, col, BLOCK_NORMAL
            });
        }
    }

    // Classic SpawnLocation pad
    worldBlocks.push_back({0.0f, 0.1f, 0.0f, 3.0f, 0.2f, 3.0f, rgba(215, 215, 215), BLOCK_SPAWN});

    // Starter 2015 Obby course
    worldBlocks.push_back({0.0f, 0.8f, -4.5f, 2.5f, 0.6f, 2.5f, rgba(255, 89, 89), BLOCK_NORMAL});
    worldBlocks.push_back({0.0f, 1.5f, -8.5f, 2.5f, 0.6f, 2.5f, rgba(245, 205, 48), BLOCK_NORMAL});
    worldBlocks.push_back({2.5f, 2.2f, -12.0f, 2.5f, 0.6f, 2.5f, rgba(75, 151, 75), BLOCK_NORMAL});
    // Lava kill brick on baseplate near obby
    worldBlocks.push_back({0.0f, 0.15f, -6.5f, 6.0f, 0.3f, 2.0f, rgba(255, 40, 40), BLOCK_KILL});
    // Obby Goal Pad
    worldBlocks.push_back({2.5f, 2.9f, -16.0f, 3.5f, 0.6f, 3.5f, rgba(0, 200, 255), BLOCK_GOAL});

    // Classic blocky clouds in the sky
    worldBlocks.push_back({-8.0f, 12.0f, -14.0f, 6.0f, 1.5f, 4.0f, rgba(248, 248, 248), BLOCK_CLOUD});
    worldBlocks.push_back({10.0f, 14.0f, -18.0f, 7.0f, 1.5f, 5.0f, rgba(248, 248, 248), BLOCK_CLOUD});
}

int main() {
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();

    C3D_RenderTarget* topTarget = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTargetSetOutput(topTarget, GFX_TOP, GFX_LEFT,
        GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
        GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |
        GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));

    C3D_RenderTarget* botTarget = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

    // Load PICA200 shader
    vshader_dvlb = DVLB_ParseFile((u32*)vshader_shbin, vshader_shbin_size);
    shaderProgramInit(&program);
    shaderProgramSetVsh(&program, &vshader_dvlb->DVLE[0]);
    C3D_BindProgram(&program);

    uLoc_projection = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
    uLoc_modelView  = shaderInstanceGetUniformLocation(program.vertexShader, "modelView");

    C3D_AttrInfo* attrInfo = C3D_GetAttrInfo();
    AttrInfo_Init(attrInfo);
    AttrInfo_AddLoader(attrInfo, 0, GPU_FLOAT, 3);         // v0: pos
    AttrInfo_AddLoader(attrInfo, 1, GPU_FLOAT, 3);         // v1: normal
    AttrInfo_AddLoader(attrInfo, 2, GPU_UNSIGNED_BYTE, 4); // v2: color

    buildUnitCube();
    C3D_BufInfo* bufInfo = C3D_GetBufInfo();
    BufInfo_Init(bufInfo);
    BufInfo_Add(bufInfo, cubeVBO, sizeof(Vertex), 3, 0x210);

    C3D_Mtx projection;
    Mtx_PerspTilt(&projection, C3D_AngleFromDegrees(50.0f), C3D_AspectRatioTop, 0.2f, 120.0f, false);

    // 2D text buffer for 2015 UI
    C2D_TextBuf uiTextBuf = C2D_TextBufNew(1024);
    auto drawLabel = [&](const char* str, float x, float y, float scale, u32 color, u32 flags = C2D_WithColor) {
        C2D_Text txt;
        C2D_TextBufClear(uiTextBuf);
        C2D_TextParse(&txt, uiTextBuf, str);
        C2D_TextOptimize(&txt);
        C2D_DrawText(&txt, flags, x, y, 0.5f, scale, scale, color);
    };

    initWorld();

    // Player state
    float px = 0.0f, py = 0.3f, pz = 0.0f;
    float vy = 0.0f;
    float yaw = 0.0f;
    float walkPhase = 0.0f;
    bool onGround = false;
    int health = 100;
    int equippedSlot = 0; // 0: Sword, 1: Trowel, 2: Hammer, 3: Paint
    float toolSwing = 0.0f;
    int paintIdx = 0;
    const u32 palette[4] = {
        rgba(255, 89, 89), rgba(13, 105, 172), rgba(75, 151, 75), rgba(245, 205, 48)
    };
    bool sandboxMode = true;
    bool wonObby = false;

    float camYaw = 0.0f;
    float camDist = 7.5f;

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();
        u32 kHeld = hidKeysHeld();
        if (kDown & KEY_START) break;

        // Tool switching (L/R)
        if (kDown & KEY_L) equippedSlot = (equippedSlot + 3) % 4;
        if (kDown & KEY_R) equippedSlot = (equippedSlot + 1) % 4;

        // Bottom touchscreen interactions
        if (kDown & KEY_TOUCH) {
            touchPosition touch;
            hidTouchRead(&touch);
            // Hotbar slots at bottom: y in [175, 225], 4 slots across x=20..300
            if (touch.py >= 175 && touch.py <= 228) {
                for (int i = 0; i < 4; ++i) {
                    float sx = 24.0f + i * 70.0f;
                    if (touch.px >= sx && touch.px <= sx + 60.0f) {
                        equippedSlot = i;
                    }
                }
            }
            // Reset Character button: x=20..150, y=52..92
            if (touch.px >= 20 && touch.px <= 150 && touch.py >= 52 && touch.py <= 92) {
                px = 0.0f; py = 0.5f; pz = 0.0f; vy = 0.0f; health = 100; wonObby = false;
            }
            // Toggle Mode button: x=170..300, y=52..92
            if (touch.px >= 170 && touch.px <= 300 && touch.py >= 52 && touch.py <= 92) {
                sandboxMode = !sandboxMode;
            }
        }

        // Camera orbit & zoom (D-Pad)
        if (kHeld & KEY_DLEFT)  camYaw += 0.045f;
        if (kHeld & KEY_DRIGHT) camYaw -= 0.045f;
        if (kHeld & KEY_DUP)    camDist = fmaxf(4.0f, camDist - 0.12f);
        if (kHeld & KEY_DDOWN)  camDist = fminf(14.0f, camDist + 0.12f);

        // Circle Pad movement relative to camera
        circlePosition pos;
        hidCircleRead(&pos);
        float dx = (abs(pos.dx) > 15) ? (pos.dx / 156.0f) : 0.0f;
        float dy = (abs(pos.dy) > 15) ? (pos.dy / 156.0f) : 0.0f;
        float moveSpeed = 0.13f;

        float forwardX = -sinf(camYaw);
        float forwardZ = -cosf(camYaw);
        float rightX   =  cosf(camYaw);
        float rightZ   = -sinf(camYaw);

        float vx = (rightX * dx + forwardX * dy) * moveSpeed;
        float vz = (rightZ * dx + forwardZ * dy) * moveSpeed;
        float mag = sqrtf(vx * vx + vz * vz);
        if (mag > 0.005f) {
            yaw = atan2f(vx, vz);
            walkPhase += 0.25f;
        } else {
            walkPhase = 0.0f;
        }

        // Jump
        if ((kDown & KEY_A) && onGround) {
            vy = 0.24f;
            onGround = false;
        }
        vy -= 0.012f; // Gravity

        // Move & collide with blocks
        px += vx;
        pz += vz;
        py += vy;
        onGround = false;

        const float halfW = 0.45f;
        for (const auto& b : worldBlocks) {
            if (b.type == BLOCK_CLOUD) continue;
            float bx0 = b.x - b.sx * 0.5f, bx1 = b.x + b.sx * 0.5f;
            float by0 = b.y - b.sy * 0.5f, by1 = b.y + b.sy * 0.5f;
            float bz0 = b.z - b.sz * 0.5f, bz1 = b.z + b.sz * 0.5f;

            if (px + halfW > bx0 && px - halfW < bx1 &&
                pz + halfW > bz0 && pz - halfW < bz1) {
                if (py <= by1 && py >= by1 - 0.55f && vy <= 0.0f) {
                    py = by1;
                    vy = 0.0f;
                    onGround = true;
                    if (b.type == BLOCK_KILL) {
                        health = 0;
                    } else if (b.type == BLOCK_GOAL) {
                        wonObby = true;
                    }
                }
            }
        }

        // Fall off baseplate or die
        if (py < -12.0f || health <= 0) {
            px = 0.0f; py = 0.5f; pz = 0.0f; vy = 0.0f; health = 100; wonObby = false;
        }

        // Use equipped tool with X
        if (kDown & KEY_X) {
            toolSwing = 1.2f;
            float tx = roundf((px + sinf(yaw) * 2.2f) * 0.5f) * 2.0f;
            float tz = roundf((pz + cosf(yaw) * 2.2f) * 0.5f) * 2.0f;
            float ty = roundf(py) + 1.0f;

            if (equippedSlot == 1 && sandboxMode && worldBlocks.size() < 400) {
                // Trowel: place classic 2x2x2 Roblox part
                worldBlocks.push_back({tx, ty, tz, 2.0f, 2.0f, 2.0f, palette[paintIdx], BLOCK_NORMAL});
            } else if (equippedSlot == 2 && sandboxMode) {
                // Hammer: delete nearest non-baseplate block
                for (int i = (int)worldBlocks.size() - 1; i >= 0; --i) {
                    auto& b = worldBlocks[i];
                    if (b.y > 0.0f && b.type == BLOCK_NORMAL &&
                        fabsf(b.x - tx) < 1.5f && fabsf(b.z - tz) < 1.5f) {
                        worldBlocks.erase(worldBlocks.begin() + i);
                        break;
                    }
                }
            } else if (equippedSlot == 3) {
                paintIdx = (paintIdx + 1) % 4;
            }
        }
        if (toolSwing > 0.0f) toolSwing = fmaxf(0.0f, toolSwing - 0.12f);

        // Render frame
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

        // --- TOP SCREEN: 3D World ---
        C3D_RenderTargetClear(topTarget, C3D_CLEAR_ALL, CLEAR_COLOR_SKY, 0);
        C3D_FrameDrawOn(topTarget);

        C3D_BindProgram(&program);
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
        C3D_CullFace(GPU_CULL_BACK_CCW);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_projection, &projection);

        C3D_Mtx view;
        Mtx_Identity(&view);
        C3D_Vec3 eye    = FVec3_New(px + sinf(camYaw) * camDist, py + 3.2f, pz + cosf(camYaw) * camDist);
        C3D_Vec3 center = FVec3_New(px, py + 1.4f, pz);
        C3D_Vec3 up     = FVec3_New(0.0f, 1.0f, 0.0f);
        Mtx_LookAt(&view, eye, center, up, false);

        for (const auto& b : worldBlocks) {
            drawBox(view, b.x, b.y, b.z, b.sx, b.sy, b.sz, b.color);
        }
        drawNoobCharacter(view, px, py, pz, yaw, walkPhase, toolSwing);

        // --- TOP SCREEN: 2015 Roblox Topbar & Leaderboard Overlay ---
        C2D_Prepare();
        C2D_SceneBegin(topTarget);

        // 2015 translucent dark-gray Topbar (36px tall)
        C2D_DrawRectSolid(0, 0, 0.9f, 400, 28, C2D_Color32(31, 31, 31, 195));
        // Classic 3-line Hamburger Menu icon
        for (int i = 0; i < 3; ++i) {
            C2D_DrawRectSolid(10, 7 + i * 5, 0.95f, 16, 2, C2D_Color32(255, 255, 255, 255));
        }
        // Backpack icon indicator
        C2D_DrawRectSolid(34, 6, 0.95f, 14, 16, C2D_Color32(220, 220, 220, 230));
        // 2015 Green Health Bar (top-right)
        C2D_DrawRectSolid(292, 9, 0.92f, 96, 10, C2D_Color32(60, 60, 60, 220));
        C2D_DrawRectSolid(294, 11, 0.95f, (92 * health) / 100, 6, C2D_Color32(46, 204, 113, 255));

        // Mini 2015 Player List (top-right below topbar)
        C2D_DrawRectSolid(292, 32, 0.9f, 104, 34, C2D_Color32(31, 31, 31, 165));
        drawLabel("Players", 298, 34, 0.40f, C2D_Color32(200, 200, 200, 255));
        drawLabel("Noob (You)", 298, 49, 0.42f, C2D_Color32(255, 255, 255, 255));

        if (wonObby) {
            C2D_DrawRectSolid(110, 42, 0.95f, 180, 26, C2D_Color32(0, 162, 255, 220));
            drawLabel("OBBY COMPLETE!", 136, 48, 0.50f, C2D_Color32(255, 255, 255, 255));
        }

        // --- BOTTOM SCREEN: 2015 Backpack & Menu UI ---
        C2D_TargetClear(botTarget, C2D_Color32(35, 37, 39, 255));
        C2D_SceneBegin(botTarget);

        // Header bar
        C2D_DrawRectSolid(0, 0, 0.5f, 320, 32, C2D_Color32(25, 27, 29, 255));
        drawLabel("ROBLOX 3DS  |  2015 UI", 14, 8, 0.52f, C2D_Color32(255, 255, 255, 255));

        // Reset & Mode buttons
        C2D_DrawRectSolid(20, 52, 0.5f, 130, 40, C2D_Color32(215, 65, 65, 255));
        drawLabel("Reset Character", 30, 64, 0.45f, C2D_Color32(255, 255, 255, 255));

        C2D_DrawRectSolid(170, 52, 0.5f, 130, 40, C2D_Color32(0, 162, 255, 255));
        drawLabel(sandboxMode ? "Mode: Sandbox" : "Mode: Obby", 185, 64, 0.45f, C2D_Color32(255, 255, 255, 255));

        // Controls hint
        drawLabel("Move: Circle Pad   Jump: A   Cam: D-Pad", 18, 112, 0.40f, C2D_Color32(190, 195, 200, 255));
        drawLabel("Use Tool: X   Switch Tool: L / R / Touch", 18, 130, 0.40f, C2D_Color32(190, 195, 200, 255));

        // Classic 2015 Hotbar (4 slots)
        const char* slotNames[4] = {"1:Sword", "2:Trowel", "3:Hammer", "4:Paint"};
        for (int i = 0; i < 4; ++i) {
            float sx = 24.0f + i * 70.0f;
            bool active = (i == equippedSlot);
            u32 border = active ? C2D_Color32(0, 162, 255, 255) : C2D_Color32(90, 90, 90, 255);
            C2D_DrawRectSolid(sx - 2, 173, 0.45f, 64, 54, border);
            C2D_DrawRectSolid(sx, 175, 0.5f, 60, 50, C2D_Color32(55, 57, 60, 255));
            drawLabel(slotNames[i], sx + 6, 193, 0.38f, C2D_Color32(255, 255, 255, 255));
        }

        C3D_FrameEnd(0);
    }

    C2D_TextBufDelete(uiTextBuf);
    linearFree(cubeVBO);
    shaderProgramFree(&program);
    DVLB_Free(vshader_dvlb);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
