#include <Windows.h>
#include <GL/gl.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>

#include "aim_math.hpp"
#include "esp_config.hpp"
#include "jvm_bridge.hpp"
#include "menu_ui.hpp"
#include "w2s_math.hpp"

namespace {

using tWglSwapBuffers = BOOL(WINAPI*)(HDC);
using tGlReadPixels   = void(APIENTRY*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
using tBitBlt         = BOOL(WINAPI*)(HDC, int, int, int, int, HDC, int, int, DWORD);
using tGlUseProgram   = void(APIENTRY*)(GLuint);

struct InlineHook15 {
    uint8_t* target = nullptr;
    uint8_t  saved[15]{};
    uint8_t* trampoline = nullptr;
    bool     installed = false;
};

InlineHook15    g_hookSwap;
InlineHook15    g_hookReadPixels;
InlineHook15    g_hookBitBlt;

tWglSwapBuffers g_origSwapBuffers = nullptr;
tGlReadPixels   g_origReadPixels  = nullptr;
tBitBlt         g_origBitBlt      = nullptr;

JvmBridge       g_jvm;
EspFrameData    g_frame;
tGlUseProgram   g_glUseProgram    = nullptr;

std::atomic<bool>      g_shouldUnload{ false };
std::atomic<int>       g_inFlight{ 0 };
std::atomic<ULONGLONG> g_hideUntilMs{ 0 };
HMODULE                g_selfModule = nullptr;

// Expected Windows 10/11 x64 OPENGL32.dll!wglSwapBuffers prologue (15 bytes, no RIP-relative ops):
static const uint8_t kExpectedSwapPrologue[15] = {
    0x48, 0x89, 0x5C, 0x24, 0x08,
    0x48, 0x89, 0x74, 0x24, 0x10,
    0x57,
    0x48, 0x83, 0xEC, 0x40
};

// Expected Windows 10/11 x64 glReadPixels & gdi32.dll!BitBlt prologue (15 bytes, no RIP-relative ops):
static const uint8_t kExpectedSsPrologue[15] = {
    0x48, 0x89, 0x5C, 0x24, 0x08,
    0x48, 0x89, 0x6C, 0x24, 0x10,
    0x48, 0x89, 0x74, 0x24, 0x18
};

static void WriteAbsJump14(uint8_t* dst, uintptr_t target) {
    dst[0] = 0xFF;
    dst[1] = 0x25;
    dst[2] = 0x00;
    dst[3] = 0x00;
    dst[4] = 0x00;
    dst[5] = 0x00;
    std::memcpy(dst + 6, &target, sizeof(target));
}

static void DrawBox2D(const w2s::Box2D& b) {
    glLineWidth(3.0f);
    glColor4fv(esp_cfg::kOutlineColor);
    glBegin(GL_LINE_LOOP);
    glVertex2f(b.x0, b.y0);
    glVertex2f(b.x1, b.y0);
    glVertex2f(b.x1, b.y1);
    glVertex2f(b.x0, b.y1);
    glEnd();

    glLineWidth(1.5f);
    glColor4fv(esp_cfg::kBoxColor);
    glBegin(GL_LINE_LOOP);
    glVertex2f(b.x0, b.y0);
    glVertex2f(b.x1, b.y0);
    glVertex2f(b.x1, b.y1);
    glVertex2f(b.x0, b.y1);
    glEnd();
}

static void DrawHealthBar(const w2s::Box2D& b, float hp, float maxHp) {
    float ratio = (maxHp > 0.0f) ? (hp / maxHp) : 1.0f;
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;

    const float barW = 3.0f;
    const float barX1 = b.x0 - 3.0f;
    const float barX0 = barX1 - barW;
    const float totalH = b.y1 - b.y0;
    const float fillY1 = b.y0 + totalH * ratio;

    // Black outline / background
    glColor4f(0.0f, 0.0f, 0.0f, 0.85f);
    glBegin(GL_QUADS);
    glVertex2f(barX0 - 1.0f, b.y0 - 1.0f);
    glVertex2f(barX1 + 1.0f, b.y0 - 1.0f);
    glVertex2f(barX1 + 1.0f, b.y1 + 1.0f);
    glVertex2f(barX0 - 1.0f, b.y1 + 1.0f);
    glEnd();

    // Dynamic green -> yellow -> red gradient by HP ratio
    const float r = (ratio > 0.5f) ? (1.0f - (ratio - 0.5f) * 2.0f) * 0.95f : 0.95f;
    const float g = (ratio > 0.5f) ? 0.95f : (ratio * 2.0f) * 0.90f;
    glColor4f(r, g, 0.18f, 0.98f);
    glBegin(GL_QUADS);
    glVertex2f(barX0, b.y0);
    glVertex2f(barX1, b.y0);
    glVertex2f(barX1, fillY1);
    glVertex2f(barX0, fillY1);
    glEnd();
}

static void DrawBone(
    float x0, float y0, float z0,
    float x1, float y1, float z1,
    const EspFrameData& frame)
{
    float sx0 = 0.0f, sy0 = 0.0f, sx1 = 0.0f, sy1 = 0.0f;
    if (w2s::ProjectPoint(x0, y0, z0, frame.modelView, frame.projection, frame.viewport, sx0, sy0) &&
        w2s::ProjectPoint(x1, y1, z1, frame.modelView, frame.projection, frame.viewport, sx1, sy1)) {
        glVertex2f(sx0, sy0);
        glVertex2f(sx1, sy1);
    }
}

static void DrawSkeleton(const EspPlayerSample& p, float rx, float ry, float rz, const EspFrameData& frame) {
    constexpr float kDeg2Rad = 0.0174532925f;
    const float yawRad = p.yaw * kDeg2Rad;
    const float pitchRad = p.pitch * kDeg2Rad;

    const float rightX = std::cos(yawRad);
    const float rightZ = std::sin(yawRad);
    const float fwdX   = -std::sin(yawRad);
    const float fwdZ   = std::cos(yawRad);

    const float scaleH = p.height / 1.80f;
    const float pelvisY = ry + 0.72f * scaleH;
    const float neckY   = ry + 1.42f * scaleH;
    const float headLen = 0.36f * scaleH;
    const float headFwd = std::sin(pitchRad) * 0.14f * scaleH;
    const float headTopY = neckY + std::cos(pitchRad) * headLen;

    const float shOff = 0.27f * (p.width / 0.60f);
    const float hipOff = 0.11f * (p.width / 0.60f);
    const float handY = ry + 0.76f * scaleH;

    // Walk limb swing based on horizontal tick delta
    const double moveDist = std::hypot(p.x - p.prevX, p.z - p.prevZ);
    float swing = 0.0f;
    if (moveDist > 0.008) {
        const float amp = (std::min)(1.0f, static_cast<float>(moveDist) / 0.22f) * 0.34f * scaleH;
        const float phase = static_cast<float>(GetTickCount64() % 10000ULL) * 0.015f;
        swing = std::sin(phase) * amp;
    }

    glLineWidth(1.5f);
    glColor4fv(esp_cfg::kSkeletonColor);
    glBegin(GL_LINES);
    // Spine & head
    DrawBone(rx, pelvisY, rz, rx, neckY, rz, frame);
    DrawBone(rx, neckY, rz, rx + fwdX * headFwd, headTopY, rz + fwdZ * headFwd, frame);
    // Shoulders & arms (arms swing opposite to legs)
    DrawBone(rx - rightX * shOff, neckY, rz - rightZ * shOff,
             rx + rightX * shOff, neckY, rz + rightZ * shOff, frame);
    DrawBone(rx - rightX * shOff, neckY, rz - rightZ * shOff,
             rx - rightX * shOff - fwdX * swing, handY, rz - rightZ * shOff - fwdZ * swing, frame);
    DrawBone(rx + rightX * shOff, neckY, rz + rightZ * shOff,
             rx + rightX * shOff + fwdX * swing, handY, rz + rightZ * shOff + fwdZ * swing, frame);
    // Pelvis & legs
    DrawBone(rx - rightX * hipOff, pelvisY, rz - rightZ * hipOff,
             rx + rightX * hipOff, pelvisY, rz + rightZ * hipOff, frame);
    DrawBone(rx - rightX * hipOff, pelvisY, rz - rightZ * hipOff,
             rx - rightX * hipOff + fwdX * swing, ry, rz - rightZ * hipOff + fwdZ * swing, frame);
    DrawBone(rx + rightX * hipOff, pelvisY, rz + rightZ * hipOff,
             rx + rightX * hipOff - fwdX * swing, ry, rz + rightZ * hipOff - fwdZ * swing, frame);
    glEnd();
}

static void RenderOverlay(HDC hdc) {
    menu_ui::EnsureInit(hdc);

    // Update FPS counter every 500ms
    static ULONGLONG lastTick = GetTickCount64();
    static int frameAcc = 0;
    ++frameAcc;
    const ULONGLONG now = GetTickCount64();
    if (now - lastTick >= 500) {
        menu_ui::Get().currentFps = static_cast<int>((frameAcc * 1000ULL) / (now - lastTick));
        frameAcc = 0;
        lastTick = now;
    }

    static bool fbActive = false;
    static float savedGamma = 1.0f;
    const bool wantFb = menu_ui::Get().fullbrightEnabled.load(std::memory_order_relaxed);

    if (menu_ui::Get().unloadRequested.load(std::memory_order_acquire)) {
        if (fbActive) { g_jvm.SetGamma(savedGamma); fbActive = false; }
        g_shouldUnload.store(true, std::memory_order_release);
        return;
    }

    if (wantFb) {
        if (!fbActive) {
            float cur = 1.0f;
            if (g_jvm.GetGamma(cur) && cur < 50.0f) savedGamma = cur;
            fbActive = true;
        }
        g_jvm.SetGamma(esp_cfg::kFullbrightGamma);
    } else if (fbActive) {
        g_jvm.SetGamma(savedGamma);
        fbActive = false;
    }

    if (menu_ui::Get().antiScreenshotEnabled.load(std::memory_order_relaxed)) {
        const ULONGLONG hideUntil = g_hideUntilMs.load(std::memory_order_relaxed);
        if (hideUntil != 0 && GetTickCount64() < hideUntil) {
            return;
        }
    }

    const bool drawEsp  = menu_ui::Get().espBoxEnabled.load(std::memory_order_relaxed);
    const bool drawHp   = menu_ui::Get().hpBarEnabled.load(std::memory_order_relaxed);
    const bool drawSkel = menu_ui::Get().skeletonEnabled.load(std::memory_order_relaxed);
    const bool runAim   = menu_ui::Get().aimbotEnabled.load(std::memory_order_relaxed);
    const bool runReach = menu_ui::Get().reachEnabled.load(std::memory_order_relaxed);
    const bool runHbox  = menu_ui::Get().hitboxEnabled.load(std::memory_order_relaxed);
    const bool drawFov  = menu_ui::Get().drawFovEnabled.load(std::memory_order_relaxed);
    const bool drawWm   = menu_ui::Get().watermarkEnabled.load(std::memory_order_relaxed);
    const bool drawMenu = menu_ui::Get().menuOpen.load(std::memory_order_relaxed);
    if (!drawEsp && !drawHp && !drawSkel && !runAim && !runReach && !runHbox && !drawFov && !drawWm && !drawMenu) return;

    const bool hasFrame = (drawEsp || drawHp || drawSkel || runAim || runReach || runHbox || drawFov) ? g_jvm.CaptureFrame(g_frame) : false;

    static bool prevLmb = false;
    const bool curLmb = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    const bool lmbClicked = curLmb && !prevLmb;
    prevLmb = curLmb;

    if ((runReach || runHbox) && lmbClicked && hasFrame && !drawMenu &&
        menu_ui::Get().hwnd && GetForegroundWindow() == menu_ui::Get().hwnd) {
        const double maxReach = runReach
            ? static_cast<double>(menu_ui::Get().reachDist.load(std::memory_order_relaxed))
            : 3.0;
        const double expand = runHbox
            ? static_cast<double>(menu_ui::Get().hitboxExpand.load(std::memory_order_relaxed))
            : 0.0;
        const double eyeX = g_frame.renderPosX;
        const double eyeY = g_frame.renderPosY + 1.62;
        const double eyeZ = g_frame.renderPosZ;

        double bestDist = maxReach + 0.01;
        jint bestIdx = -1;
        bool bestIsVanilla = false;

        for (const auto& p : g_frame.players) {
            if (p.health <= 0.0f) continue;
            const double vanHw = static_cast<double>(p.width) * 0.5 + 0.10;
            const double expHw = vanHw + expand;
            double hitDist = 0.0;
            if (aim_math::RayIntersectsAABB(
                    eyeX, eyeY, eyeZ, g_frame.localYaw, g_frame.localPitch,
                    p.x - expHw, p.y - 0.10 - expand * 0.25, p.z - expHw,
                    p.x + expHw, p.y + static_cast<double>(p.height) + 0.10 + expand * 0.25, p.z + expHw,
                    maxReach, hitDist)) {
                if (hitDist < bestDist) {
                    bestDist = hitDist;
                    bestIdx = p.listIndex;
                    double vanDist = 0.0;
                    bestIsVanilla = (hitDist <= 2.95) && aim_math::RayIntersectsAABB(
                        eyeX, eyeY, eyeZ, g_frame.localYaw, g_frame.localPitch,
                        p.x - vanHw, p.y - 0.10, p.z - vanHw,
                        p.x + vanHw, p.y + static_cast<double>(p.height) + 0.10, p.z + vanHw,
                        2.95, vanDist);
                }
            }
        }
        if (bestIdx >= 0 && !bestIsVanilla) {
            g_jvm.AttackPlayerAtIndex(bestIdx);
        }
    }

    if (runAim && hasFrame && !drawMenu &&
        menu_ui::Get().hwnd && GetForegroundWindow() == menu_ui::Get().hwnd) {
        const float maxFov = menu_ui::Get().aimFov.load(std::memory_order_relaxed);
        const float smooth = menu_ui::Get().aimSmooth.load(std::memory_order_relaxed);
        const float maxRange = menu_ui::Get().aimRange.load(std::memory_order_relaxed);
        const float maxRangeSq = maxRange * maxRange;

        float bestFov = maxFov;
        float bestYaw = 0.0f, bestPitch = 0.0f;
        bool found = false;

        const double eyeX = g_frame.renderPosX;
        const double eyeY = g_frame.renderPosY + 1.62;
        const double eyeZ = g_frame.renderPosZ;

        for (const auto& p : g_frame.players) {
            if (p.health <= 0.0f) continue;
            const double dx = p.x - eyeX;
            const double dy = (p.y + static_cast<double>(p.height) * 0.80) - eyeY;
            const double dz = p.z - eyeZ;
            const double distSq = dx * dx + dy * dy + dz * dz;
            if (distSq < 0.25 || distSq > static_cast<double>(maxRangeSq)) continue;

            float ty = 0.0f, tp = 0.0f;
            aim_math::ComputeMinecraftAngles(eyeX, eyeY, eyeZ, p.x, p.y + p.height * 0.80, p.z, ty, tp);
            const float fov = aim_math::AngularDistanceDeg(g_frame.localYaw, g_frame.localPitch, ty, tp);
            if (fov < bestFov) {
                bestFov = fov;
                bestYaw = ty;
                bestPitch = tp;
                found = true;
            }
        }
        if (found) {
            float ny = 0.0f, np = 0.0f;
            aim_math::StepSmoothAngles(g_frame.localYaw, g_frame.localPitch, bestYaw, bestPitch, smooth, ny, np);
            g_jvm.SetLocalAngles(ny, np);
        }
    }

    GLint vp[4]{ 0, 0, 0, 0 };
    if (hasFrame && g_frame.viewport[2] > 0 && g_frame.viewport[3] > 0) {
        vp[0] = g_frame.viewport[0];
        vp[1] = g_frame.viewport[1];
        vp[2] = g_frame.viewport[2];
        vp[3] = g_frame.viewport[3];
    } else {
        glGetIntegerv(GL_VIEWPORT, vp);
    }
    if (vp[2] <= 0 || vp[3] <= 0) return;

    if (!g_glUseProgram) {
        g_glUseProgram = reinterpret_cast<tGlUseProgram>(wglGetProcAddress("glUseProgram"));
    }

    GLint prevProg = 0;
    if (g_glUseProgram) {
        glGetIntegerv(0x8B8D /* GL_CURRENT_PROGRAM */, &prevProg);
        if (prevProg != 0) g_glUseProgram(0);
    }

    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // 1. ESP Boxes, HP Bars & Skeletons (bottom-left OpenGL origin)
    if ((drawEsp || drawHp || drawSkel) && hasFrame) {
        glMatrixMode(GL_PROJECTION);
        glPushMatrix();
        glLoadIdentity();
        glOrtho(0.0, static_cast<double>(vp[2]), 0.0, static_cast<double>(vp[3]), -1.0, 1.0);
        glMatrixMode(GL_MODELVIEW);
        glPushMatrix();
        glLoadIdentity();

        for (const auto& p : g_frame.players) {
            const float rx = static_cast<float>(p.x - g_frame.renderPosX);
            const float ry = static_cast<float>(p.y - g_frame.renderPosY);
            const float rz = static_cast<float>(p.z - g_frame.renderPosZ);

            const float distSq = rx * rx + ry * ry + rz * rz;
            if (distSq > esp_cfg::kMaxRenderDistSq || distSq < 0.25f) continue;

            w2s::Box2D box{};
            if (w2s::ProjectEntityBox(rx, ry, rz, p.width, p.height,
                                      g_frame.modelView, g_frame.projection, g_frame.viewport, box)) {
                if (drawEsp)  DrawBox2D(box);
                if (drawHp)   DrawHealthBar(box, p.health, p.maxHealth);
                if (drawSkel) DrawSkeleton(p, rx, ry, rz, g_frame);
            }
        }

        glMatrixMode(GL_MODELVIEW);
        glPopMatrix();
        glMatrixMode(GL_PROJECTION);
        glPopMatrix();
    }

    // 2. Draw FOV circle, Watermark & Menu UI (top-left origin matching Win32 mouse coordinates)
    if (drawMenu || drawWm || drawFov) {
        glMatrixMode(GL_PROJECTION);
        glPushMatrix();
        glLoadIdentity();
        glOrtho(0.0, static_cast<double>(vp[2]), static_cast<double>(vp[3]), 0.0, -1.0, 1.0);
        glMatrixMode(GL_MODELVIEW);
        glPushMatrix();
        glLoadIdentity();

        if (drawFov) {
            const float fovDeg = menu_ui::Get().aimFov.load(std::memory_order_relaxed);
            const float p5 = (hasFrame && g_frame.projection[5] > 0.05f) ? g_frame.projection[5] : 1.0f;
            const float rad = std::tan(fovDeg * 0.0174532925f) * p5 * (static_cast<float>(vp[3]) * 0.5f);
            const float cx = static_cast<float>(vp[2]) * 0.5f;
            const float cy = static_cast<float>(vp[3]) * 0.5f;
            glLineWidth(1.2f);
            glColor4f(0.11f, 0.63f, 1.0f, 0.75f);
            glBegin(GL_LINE_LOOP);
            for (int i = 0; i < 64; ++i) {
                const float a = static_cast<float>(i) * (6.2831853f / 64.0f);
                glVertex2f(cx + std::cos(a) * rad, cy + std::sin(a) * rad);
            }
            glEnd();
        }

        menu_ui::RenderWatermark();
        menu_ui::Render(vp[2], vp[3]);

        glMatrixMode(GL_MODELVIEW);
        glPopMatrix();
        glMatrixMode(GL_PROJECTION);
        glPopMatrix();
    }

    glPopAttrib();

    if (g_glUseProgram && prevProg != 0) {
        g_glUseProgram(static_cast<GLuint>(prevProg));
    }
}

static BOOL WINAPI HookedSwapBuffers(HDC hdc) {
    struct ScopeGuard {
        std::atomic<int>& c;
        explicit ScopeGuard(std::atomic<int>& v) : c(v) { c.fetch_add(1, std::memory_order_acq_rel); }
        ~ScopeGuard() { c.fetch_sub(1, std::memory_order_acq_rel); }
    } guard(g_inFlight);

    static std::atomic<bool> loggedFirst{ false };
    if (!loggedFirst.exchange(true, std::memory_order_relaxed)) {
        if (FILE* f = std::fopen("C:\\Users\\arda\\Desktop\\craftrise\\esp_log.txt", "a")) {
            std::fprintf(f, "HookedSwapBuffers first frame reached.\n");
            std::fclose(f);
        }
    }

    if (!g_shouldUnload.load(std::memory_order_relaxed)) {
        RenderOverlay(hdc);
    }
    return g_origSwapBuffers(hdc);
}

static void APIENTRY HookedGlReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, void* pixels) {
    struct ScopeGuard {
        std::atomic<int>& c;
        explicit ScopeGuard(std::atomic<int>& v) : c(v) { c.fetch_add(1, std::memory_order_acq_rel); }
        ~ScopeGuard() { c.fetch_sub(1, std::memory_order_acq_rel); }
    } guard(g_inFlight);

    if (menu_ui::Get().antiScreenshotEnabled.load(std::memory_order_relaxed) && w >= 320 && h >= 200) {
        g_hideUntilMs.store(GetTickCount64() + 1500ULL, std::memory_order_relaxed);
    }
    g_origReadPixels(x, y, w, h, fmt, type, pixels);
}

static BOOL WINAPI HookedBitBlt(HDC dst, int x, int y, int cx, int cy, HDC src, int x1, int y1, DWORD rop) {
    struct ScopeGuard {
        std::atomic<int>& c;
        explicit ScopeGuard(std::atomic<int>& v) : c(v) { c.fetch_add(1, std::memory_order_acq_rel); }
        ~ScopeGuard() { c.fetch_sub(1, std::memory_order_acq_rel); }
    } guard(g_inFlight);

    if (menu_ui::Get().antiScreenshotEnabled.load(std::memory_order_relaxed) && cx >= 320 && cy >= 200) {
        HWND srcWnd = WindowFromDC(src);
        if (!srcWnd || srcWnd == menu_ui::Get().hwnd) {
            g_hideUntilMs.store(GetTickCount64() + 1500ULL, std::memory_order_relaxed);
        }
    }
    return g_origBitBlt(dst, x, y, cx, cy, src, x1, y1, rop);
}

static bool InstallHook15(InlineHook15& hk, const char* modName, const char* fnName,
                          const uint8_t expected[15], void* detour, void** origOut, FILE* log) {
    HMODULE mod = GetModuleHandleA(modName);
    if (!mod) return false;
    hk.target = reinterpret_cast<uint8_t*>(GetProcAddress(mod, fnName));
    if (!hk.target) return false;

    if (std::memcmp(hk.target, expected, 15) != 0) {
        if (log) std::fprintf(log, "Unexpected %s!%s prologue at %p\n", modName, fnName, hk.target);
        return false;
    }

    std::memcpy(hk.saved, hk.target, 15);
    hk.trampoline = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!hk.trampoline) return false;

    std::memcpy(hk.trampoline, hk.saved, 15);
    WriteAbsJump14(hk.trampoline + 15, reinterpret_cast<uintptr_t>(hk.target + 15));
    *origOut = hk.trampoline;

    DWORD oldProt = 0;
    if (!VirtualProtect(hk.target, 15, PAGE_EXECUTE_READWRITE, &oldProt)) {
        VirtualFree(hk.trampoline, 0, MEM_RELEASE);
        hk.trampoline = nullptr;
        return false;
    }

    WriteAbsJump14(hk.target, reinterpret_cast<uintptr_t>(detour));
    hk.target[14] = 0x90;
    VirtualProtect(hk.target, 15, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), hk.target, 15);

    hk.installed = true;
    if (log) std::fprintf(log, "Hooked %s!%s at %p\n", modName, fnName, hk.target);
    return true;
}

static void RestoreHook15(InlineHook15& hk) {
    if (!hk.installed || !hk.target) return;
    DWORD oldProt = 0;
    if (VirtualProtect(hk.target, 15, PAGE_EXECUTE_READWRITE, &oldProt)) {
        std::memcpy(hk.target, hk.saved, 15);
        VirtualProtect(hk.target, 15, oldProt, &oldProt);
        FlushInstructionCache(GetCurrentProcess(), hk.target, 15);
    }
    hk.installed = false;
}

static bool InstallAllHooks(FILE* log) {
    if (!InstallHook15(g_hookSwap, "opengl32.dll", "wglSwapBuffers", kExpectedSwapPrologue,
                       reinterpret_cast<void*>(&HookedSwapBuffers),
                       reinterpret_cast<void**>(&g_origSwapBuffers), log)) {
        return false;
    }
    InstallHook15(g_hookReadPixels, "opengl32.dll", "glReadPixels", kExpectedSsPrologue,
                  reinterpret_cast<void*>(&HookedGlReadPixels),
                  reinterpret_cast<void**>(&g_origReadPixels), log);
    InstallHook15(g_hookBitBlt, "gdi32.dll", "BitBlt", kExpectedSsPrologue,
                  reinterpret_cast<void*>(&HookedBitBlt),
                  reinterpret_cast<void**>(&g_origBitBlt), log);
    return true;
}

static void RemoveAllHooks() {
    RestoreHook15(g_hookSwap);
    RestoreHook15(g_hookReadPixels);
    RestoreHook15(g_hookBitBlt);

    while (g_inFlight.load(std::memory_order_acquire) > 0) {
        Sleep(1);
    }
    Sleep(50);

    auto freeTramp = [](InlineHook15& hk) {
        if (hk.trampoline) {
            VirtualFree(hk.trampoline, 0, MEM_RELEASE);
            hk.trampoline = nullptr;
        }
    };
    freeTramp(g_hookSwap);
    freeTramp(g_hookReadPixels);
    freeTramp(g_hookBitBlt);
}

static DWORD WINAPI MainThread(LPVOID) {
    FILE* log = std::fopen("C:\\Users\\arda\\Desktop\\craftrise\\esp_log.txt", "w");
    if (log) std::setvbuf(log, nullptr, _IONBF, 0);

    if (!g_jvm.Init(log)) {
        if (log) { std::fprintf(log, "g_jvm.Init failed\n"); std::fclose(log); }
        FreeLibraryAndExitThread(g_selfModule, 1);
        return 1;
    }

    if (!InstallAllHooks(log)) {
        if (log) { std::fprintf(log, "InstallAllHooks failed\n"); std::fclose(log); }
        g_jvm.Shutdown();
        FreeLibraryAndExitThread(g_selfModule, 1);
        return 1;
    }

    if (log) {
        std::fprintf(log, "ESP + Menu active. INSERT=menu, F7=Aim, F8=ESP Box, END=unload\n");
        std::fclose(log);
    }

    while (!g_shouldUnload.load(std::memory_order_relaxed)) {
        if (GetAsyncKeyState(esp_cfg::kHotkeyToggleAim) & 1) {
            auto& en = menu_ui::Get().aimbotEnabled;
            en.store(!en.load(std::memory_order_relaxed), std::memory_order_relaxed);
        }
        if (GetAsyncKeyState(esp_cfg::kHotkeyToggleEsp) & 1) {
            auto& en = menu_ui::Get().espBoxEnabled;
            en.store(!en.load(std::memory_order_relaxed), std::memory_order_relaxed);
        }
        if (GetAsyncKeyState(esp_cfg::kHotkeyUnload) & 1) {
            g_shouldUnload.store(true, std::memory_order_release);
            break;
        }
        Sleep(30);
    }

    menu_ui::Shutdown();
    RemoveAllHooks();
    g_jvm.Shutdown();
    FreeLibraryAndExitThread(g_selfModule, 0);
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_selfModule = hModule;
        DisableThreadLibraryCalls(hModule);
        HANDLE h = CreateThread(nullptr, 0, MainThread, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    }
    return TRUE;
}
