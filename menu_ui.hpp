#pragma once

#include <Windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace menu_ui {

struct State {
    std::atomic<bool> menuOpen{ true };
    std::atomic<bool> espBoxEnabled{ true };
    std::atomic<bool> hpBarEnabled{ true };
    std::atomic<bool> skeletonEnabled{ true };
    std::atomic<bool> watermarkEnabled{ true };
    std::atomic<bool> fullbrightEnabled{ true };
    std::atomic<bool> antiScreenshotEnabled{ true };
    std::atomic<bool> aimbotEnabled{ false };
    std::atomic<bool> drawFovEnabled{ true };
    std::atomic<bool> reachEnabled{ false };
    std::atomic<bool> hitboxEnabled{ false };
    std::atomic<float> aimFov{ 35.0f };
    std::atomic<float> aimSmooth{ 1.0f };
    std::atomic<float> aimRange{ 6.0f };
    std::atomic<float> reachDist{ 3.5f };
    std::atomic<float> hitboxExpand{ 0.5f };
    std::atomic<bool> unloadRequested{ false };
    std::atomic<int>  wndProcInFlight{ 0 };

    int activeTab = 0; // 0 = Visuals, 1 = Combat, 2 = Misc
    int currentFps = 0;
    int activeSlider = 0; // 0=none, 1=fov, 2=smooth, 3=range, 4=reach, 5=hitbox

    HWND hwnd = nullptr;
    WNDPROC origWndProc = nullptr;
    GLuint fontBase = 0;
    GLuint titleFontBase = 0;
    bool fontReady = false;

    float posX = 60.0f;
    float posY = 90.0f;
    float width = 410.0f;
    float height = 450.0f;
    float sidebarW = 118.0f;
    float headerH = 40.0f;

    bool dragging = false;
    float dragOffX = 0.0f;
    float dragOffY = 0.0f;
    int mouseX = 0;
    int mouseY = 0;
};

inline State& Get() {
    static State s;
    return s;
}

inline bool PointInRect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= x + w && py >= y && py <= y + h;
}

inline void UpdateSliderFromMouse(float mx) {
    auto& st = Get();
    const float cardX = st.posX + st.sidebarW + 14.0f;
    const float cardW = st.width - st.sidebarW - 28.0f;
    const float slX = cardX + 14.0f;
    const float slW = cardW - 28.0f;
    float t = (mx - slX) / slW;
    t = (std::max)(0.0f, (std::min)(1.0f, t));

    if (st.activeSlider == 1) {
        st.aimFov.store(5.0f + t * 85.0f, std::memory_order_relaxed);
    } else if (st.activeSlider == 2) {
        st.aimSmooth.store(1.0f + t * 14.0f, std::memory_order_relaxed);
    } else if (st.activeSlider == 3) {
        st.aimRange.store(3.0f + t * 9.0f, std::memory_order_relaxed);
    } else if (st.activeSlider == 4) {
        st.reachDist.store(3.0f + t * 7.0f, std::memory_order_relaxed);
    } else if (st.activeSlider == 5) {
        st.hitboxExpand.store(t * 3.0f, std::memory_order_relaxed);
    }
}

inline LRESULT CALLBACK HookedWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto& st = Get();
    struct WndGuard {
        std::atomic<int>& c;
        explicit WndGuard(std::atomic<int>& v) : c(v) { c.fetch_add(1, std::memory_order_acq_rel); }
        ~WndGuard() { c.fetch_sub(1, std::memory_order_acq_rel); }
    } guard(st.wndProcInFlight);

    if (msg == WM_KEYDOWN && wParam == VK_INSERT && ((lParam & (1LL << 30)) == 0)) {
        st.menuOpen.store(!st.menuOpen.load(std::memory_order_relaxed), std::memory_order_relaxed);
        if (!st.menuOpen.load(std::memory_order_relaxed)) {
            st.dragging = false;
            st.activeSlider = 0;
        }
        return 0;
    }

    if (st.menuOpen.load(std::memory_order_relaxed)) {
        const float mx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        const float my = static_cast<float>(static_cast<short>(HIWORD(lParam)));

        switch (msg) {
        case WM_MOUSEMOVE:
            st.mouseX = static_cast<int>(mx);
            st.mouseY = static_cast<int>(my);
            if (st.dragging) {
                st.posX = (std::max)(0.0f, mx - st.dragOffX);
                st.posY = (std::max)(0.0f, my - st.dragOffY);
                return 0;
            }
            if (st.activeSlider != 0) {
                UpdateSliderFromMouse(mx);
                return 0;
            }
            break;

        case WM_LBUTTONDOWN: {
            st.mouseX = static_cast<int>(mx);
            st.mouseY = static_cast<int>(my);
            if (PointInRect(mx, my, st.posX, st.posY, st.width, st.height)) {
                if (PointInRect(mx, my, st.posX, st.posY, st.width, st.headerH)) {
                    st.dragging = true;
                    st.dragOffX = mx - st.posX;
                    st.dragOffY = my - st.posY;
                    return 0;
                }

                const float tabX = st.posX + 8.0f;
                const float tabW = st.sidebarW - 16.0f;
                for (int t = 0; t < 3; ++t) {
                    const float ty = st.posY + st.headerH + 14.0f + t * 34.0f;
                    if (PointInRect(mx, my, tabX, ty, tabW, 28.0f)) {
                        st.activeTab = t;
                        st.activeSlider = 0;
                        return 0;
                    }
                }

                const float cardX = st.posX + st.sidebarW + 14.0f;
                const float cardY = st.posY + st.headerH + 14.0f;
                const float cardW = st.width - st.sidebarW - 28.0f;

                if (st.activeTab == 0) {
                    const float r1 = cardY + 36.0f;
                    const float r2 = r1 + 32.0f;
                    const float r3 = r2 + 32.0f;
                    const float r4 = r3 + 32.0f;
                    const float r5 = r4 + 32.0f;
                    if (PointInRect(mx, my, cardX + 10.0f, r1, cardW - 20.0f, 28.0f)) {
                        st.espBoxEnabled.store(!st.espBoxEnabled.load(std::memory_order_relaxed), std::memory_order_relaxed);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, r2, cardW - 20.0f, 28.0f)) {
                        st.hpBarEnabled.store(!st.hpBarEnabled.load(std::memory_order_relaxed), std::memory_order_relaxed);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, r3, cardW - 20.0f, 28.0f)) {
                        st.skeletonEnabled.store(!st.skeletonEnabled.load(std::memory_order_relaxed), std::memory_order_relaxed);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, r4, cardW - 20.0f, 28.0f)) {
                        st.watermarkEnabled.store(!st.watermarkEnabled.load(std::memory_order_relaxed), std::memory_order_relaxed);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, r5, cardW - 20.0f, 28.0f)) {
                        st.fullbrightEnabled.store(!st.fullbrightEnabled.load(std::memory_order_relaxed), std::memory_order_relaxed);
                        return 0;
                    }
                } else if (st.activeTab == 1) {
                    const float r1 = cardY + 36.0f;
                    const float r2 = r1 + 30.0f;
                    const float r3 = r2 + 30.0f;
                    const float r4 = r3 + 30.0f;
                    if (PointInRect(mx, my, cardX + 10.0f, r1, cardW - 20.0f, 26.0f)) {
                        st.aimbotEnabled.store(!st.aimbotEnabled.load(std::memory_order_relaxed), std::memory_order_relaxed);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, r2, cardW - 20.0f, 26.0f)) {
                        st.drawFovEnabled.store(!st.drawFovEnabled.load(std::memory_order_relaxed), std::memory_order_relaxed);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, r3, cardW - 20.0f, 26.0f)) {
                        st.reachEnabled.store(!st.reachEnabled.load(std::memory_order_relaxed), std::memory_order_relaxed);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, r4, cardW - 20.0f, 26.0f)) {
                        st.hitboxEnabled.store(!st.hitboxEnabled.load(std::memory_order_relaxed), std::memory_order_relaxed);
                        return 0;
                    }
                    const float sl1Y = r4 + 32.0f;
                    const float sl2Y = sl1Y + 40.0f;
                    const float sl3Y = sl2Y + 40.0f;
                    const float sl4Y = sl3Y + 40.0f;
                    const float sl5Y = sl4Y + 40.0f;
                    if (PointInRect(mx, my, cardX + 10.0f, sl1Y, cardW - 20.0f, 36.0f)) {
                        st.activeSlider = 1;
                        UpdateSliderFromMouse(mx);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, sl2Y, cardW - 20.0f, 36.0f)) {
                        st.activeSlider = 2;
                        UpdateSliderFromMouse(mx);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, sl3Y, cardW - 20.0f, 36.0f)) {
                        st.activeSlider = 3;
                        UpdateSliderFromMouse(mx);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, sl4Y, cardW - 20.0f, 36.0f)) {
                        st.activeSlider = 4;
                        UpdateSliderFromMouse(mx);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 10.0f, sl5Y, cardW - 20.0f, 36.0f)) {
                        st.activeSlider = 5;
                        UpdateSliderFromMouse(mx);
                        return 0;
                    }
                } else {
                    const float r1 = cardY + 36.0f;
                    const float btnY = r1 + 40.0f;
                    if (PointInRect(mx, my, cardX + 10.0f, r1, cardW - 20.0f, 26.0f)) {
                        st.antiScreenshotEnabled.store(!st.antiScreenshotEnabled.load(std::memory_order_relaxed),
                                                       std::memory_order_relaxed);
                        return 0;
                    }
                    if (PointInRect(mx, my, cardX + 12.0f, btnY, cardW - 24.0f, 30.0f)) {
                        st.unloadRequested.store(true, std::memory_order_release);
                        return 0;
                    }
                }
                return 0;
            }
            break;
        }

        case WM_LBUTTONUP:
            if (st.dragging || st.activeSlider != 0) {
                st.dragging = false;
                st.activeSlider = 0;
                return 0;
            }
            break;

        default:
            break;
        }
    }

    return CallWindowProcW(st.origWndProc, hwnd, msg, wParam, lParam);
}

inline void EnsureInit(HDC hdc) {
    auto& st = Get();
    if (!st.hwnd) {
        HWND w = WindowFromDC(hdc);
        if (w) {
            st.hwnd = w;
            st.origWndProc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(w, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&HookedWndProc)));
        }
    }
    if (!st.fontReady && hdc) {
        st.fontBase = glGenLists(96);
        st.titleFontBase = glGenLists(96);
        HFONT fBody = CreateFontA(
            -14, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
            ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, FF_DONTCARE | DEFAULT_PITCH, "Segoe UI");
        HFONT fTitle = CreateFontA(
            -16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, FF_DONTCARE | DEFAULT_PITCH, "Segoe UI");
        if (fBody && fTitle) {
            HGDIOBJ old = SelectObject(hdc, fBody);
            bool ok1 = wglUseFontBitmapsA(hdc, 32, 96, st.fontBase) != FALSE;
            SelectObject(hdc, fTitle);
            bool ok2 = wglUseFontBitmapsA(hdc, 32, 96, st.titleFontBase) != FALSE;
            SelectObject(hdc, old);
            st.fontReady = ok1 && ok2;
        }
        if (fBody) DeleteObject(fBody);
        if (fTitle) DeleteObject(fTitle);
    }
}

inline void Shutdown() {
    auto& st = Get();
    if (st.hwnd && st.origWndProc) {
        SetWindowLongPtrW(st.hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(st.origWndProc));
        while (st.wndProcInFlight.load(std::memory_order_acquire) > 0) {
            Sleep(1);
        }
        Sleep(20);
        st.origWndProc = nullptr;
        st.hwnd = nullptr;
    }
    if (st.fontReady) {
        if (st.fontBase) glDeleteLists(st.fontBase, 96);
        if (st.titleFontBase) glDeleteLists(st.titleFontBase, 96);
        st.fontBase = 0;
        st.titleFontBase = 0;
        st.fontReady = false;
    }
}

inline void DrawRect(float x, float y, float w, float h, float r, float g, float b, float a) {
    glColor4f(r, g, b, a);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x, y + h);
    glEnd();
}

inline void DrawRectOutline(float x, float y, float w, float h, float lw, float r, float g, float b, float a) {
    glLineWidth(lw);
    glColor4f(r, g, b, a);
    glBegin(GL_LINE_LOOP);
    glVertex2f(x, y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x, y + h);
    glEnd();
}

inline void DrawCircle(float cx, float cy, float radius, float r, float g, float b, float a) {
    glColor4f(r, g, b, a);
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(cx, cy);
    for (int i = 0; i <= 14; ++i) {
        float ang = static_cast<float>(i) * (6.2831853f / 14.0f);
        glVertex2f(cx + std::cos(ang) * radius, cy + std::sin(ang) * radius);
    }
    glEnd();
}

inline void DrawText2D(float x, float y, const char* text, float r, float g, float b, float a, bool bold = false) {
    auto& st = Get();
    if (!st.fontReady || !text) return;
    GLuint base = bold ? st.titleFontBase : st.fontBase;
    glColor4f(r, g, b, a);
    glRasterPos2f(x, y);
    glPushAttrib(GL_LIST_BIT);
    glListBase(base - 32);
    glCallLists(static_cast<GLsizei>(std::strlen(text)), GL_UNSIGNED_BYTE, text);
    glPopAttrib();
}

inline void DrawToggleSwitch(float x, float y, bool on) {
    const float w = 32.0f;
    const float h = 15.0f;
    const float r = h * 0.5f;
    if (on) {
        DrawRect(x + r, y, w - h, h, 0.05f, 0.55f, 0.95f, 1.0f);
        DrawCircle(x + r, y + r, r, 0.05f, 0.55f, 0.95f, 1.0f);
        DrawCircle(x + w - r, y + r, r, 0.05f, 0.55f, 0.95f, 1.0f);
        DrawCircle(x + w - r, y + r, r - 2.2f, 0.96f, 0.98f, 1.0f, 1.0f);
    } else {
        DrawRect(x + r, y, w - h, h, 0.14f, 0.17f, 0.23f, 1.0f);
        DrawCircle(x + r, y + r, r, 0.14f, 0.17f, 0.23f, 1.0f);
        DrawCircle(x + w - r, y + r, r, 0.14f, 0.17f, 0.23f, 1.0f);
        DrawCircle(x + r, y + r, r - 2.2f, 0.52f, 0.57f, 0.66f, 1.0f);
    }
}

inline void DrawSlider(float x, float y, float w, const char* label, const char* valText, float norm) {
    norm = (std::max)(0.0f, (std::min)(1.0f, norm));
    DrawText2D(x, y + 12.0f, label, 0.86f, 0.89f, 0.95f, 1.0f);
    DrawText2D(x + w - 42.0f, y + 12.0f, valText, 0.55f, 0.72f, 0.95f, 1.0f);

    const float barY = y + 20.0f;
    const float barH = 5.0f;
    DrawRect(x, barY, w, barH, 0.12f, 0.15f, 0.21f, 1.0f);
    DrawRect(x, barY, w * norm, barH, 0.08f, 0.58f, 0.98f, 1.0f);
    DrawCircle(x + w * norm, barY + barH * 0.5f, 5.5f, 0.95f, 0.97f, 1.0f, 1.0f);
}

inline void Render(int vpW, int vpH) {
    auto& st = Get();
    if (!st.menuOpen.load(std::memory_order_relaxed)) return;
    if (vpW <= 0 || vpH <= 0) return;

    const float x = st.posX;
    const float y = st.posY;
    const float mx = static_cast<float>(st.mouseX);
    const float my = static_cast<float>(st.mouseY);

    DrawRect(x, y, st.width, st.height, 0.051f, 0.063f, 0.090f, 0.96f);
    DrawRect(x, y, st.sidebarW, st.height, 0.031f, 0.043f, 0.063f, 0.98f);
    DrawRect(x + st.sidebarW, y, 1.0f, st.height, 0.10f, 0.13f, 0.19f, 1.0f);
    DrawRect(x, y + st.headerH, st.width, 1.0f, 0.10f, 0.13f, 0.19f, 1.0f);
    DrawRectOutline(x, y, st.width, st.height, 1.0f, 0.11f, 0.15f, 0.22f, 1.0f);

    DrawText2D(x + 14.0f, y + 26.0f, "CRAFTRISE", 0.11f, 0.63f, 1.0f, 1.0f, true);
    DrawText2D(x + st.sidebarW + 14.0f, y + 25.0f, "INS - Menu | F7 - Aim | F8 - Box", 0.45f, 0.51f, 0.61f, 1.0f);
    DrawText2D(x + 16.0f, y + st.height - 14.0f, "SELY - ARDA", 0.11f, 0.63f, 1.0f, 0.95f, true);

    const char* tabNames[3] = { "Visuals", "Combat", "Misc" };
    const float tabX = x + 8.0f;
    const float tabW = st.sidebarW - 16.0f;
    for (int t = 0; t < 3; ++t) {
        const float ty = y + st.headerH + 14.0f + t * 34.0f;
        const bool active = (st.activeTab == t);
        const bool hover = PointInRect(mx, my, tabX, ty, tabW, 28.0f);
        if (active) {
            DrawRect(tabX, ty, tabW, 28.0f, 0.08f, 0.11f, 0.17f, 1.0f);
            DrawRect(tabX, ty + 4.0f, 3.0f, 20.0f, 0.11f, 0.63f, 1.0f, 1.0f);
        } else if (hover) {
            DrawRect(tabX, ty, tabW, 28.0f, 0.06f, 0.08f, 0.12f, 0.9f);
        }
        DrawText2D(tabX + 12.0f, ty + 19.0f, tabNames[t],
                   active ? 0.95f : 0.60f, active ? 0.97f : 0.65f, active ? 1.0f : 0.74f, 1.0f, active);
    }

    const float cardX = x + st.sidebarW + 14.0f;
    const float cardY = y + st.headerH + 14.0f;
    const float cardW = st.width - st.sidebarW - 28.0f;
    const float cardH = st.height - st.headerH - 28.0f;
    DrawRect(cardX, cardY, cardW, cardH, 0.067f, 0.082f, 0.118f, 0.98f);
    DrawRectOutline(cardX, cardY, cardW, cardH, 1.0f, 0.11f, 0.15f, 0.22f, 1.0f);
    DrawRect(cardX, cardY + 28.0f, cardW, 1.0f, 0.11f, 0.15f, 0.22f, 1.0f);

    if (st.activeTab == 0) {
        DrawText2D(cardX + 12.0f, cardY + 19.0f, "PLAYER ESP", 0.11f, 0.63f, 1.0f, 1.0f, true);
        const float rowW = cardW - 20.0f;
        const char* labels[5] = { "ESP Box", "HP Bar", "Skeleton", "Watermark", "Fullbright" };
        bool vals[5] = {
            st.espBoxEnabled.load(std::memory_order_relaxed),
            st.hpBarEnabled.load(std::memory_order_relaxed),
            st.skeletonEnabled.load(std::memory_order_relaxed),
            st.watermarkEnabled.load(std::memory_order_relaxed),
            st.fullbrightEnabled.load(std::memory_order_relaxed)
        };
        for (int i = 0; i < 5; ++i) {
            const float ry = cardY + 36.0f + i * 32.0f;
            if (PointInRect(mx, my, cardX + 10.0f, ry, rowW, 28.0f)) {
                DrawRect(cardX + 10.0f, ry, rowW, 28.0f, 0.09f, 0.11f, 0.16f, 1.0f);
            }
            DrawText2D(cardX + 16.0f, ry + 19.0f, labels[i], 0.88f, 0.91f, 0.96f, 1.0f);
            DrawToggleSwitch(cardX + cardW - 44.0f, ry + 6.5f, vals[i]);
        }
    } else if (st.activeTab == 1) {
        DrawText2D(cardX + 12.0f, cardY + 19.0f, "COMBAT  (Always On)", 0.11f, 0.63f, 1.0f, 1.0f, true);
        const float r1 = cardY + 36.0f;
        const float r2 = r1 + 30.0f;
        const float r3 = r2 + 30.0f;
        const float r4 = r3 + 30.0f;
        const float rowW = cardW - 20.0f;
        if (PointInRect(mx, my, cardX + 10.0f, r1, rowW, 26.0f)) {
            DrawRect(cardX + 10.0f, r1, rowW, 26.0f, 0.09f, 0.11f, 0.16f, 1.0f);
        }
        DrawText2D(cardX + 16.0f, r1 + 18.0f, "Aimbot  [F7]", 0.88f, 0.91f, 0.96f, 1.0f);
        DrawToggleSwitch(cardX + cardW - 44.0f, r1 + 5.5f, st.aimbotEnabled.load(std::memory_order_relaxed));

        if (PointInRect(mx, my, cardX + 10.0f, r2, rowW, 26.0f)) {
            DrawRect(cardX + 10.0f, r2, rowW, 26.0f, 0.09f, 0.11f, 0.16f, 1.0f);
        }
        DrawText2D(cardX + 16.0f, r2 + 18.0f, "Draw FOV", 0.88f, 0.91f, 0.96f, 1.0f);
        DrawToggleSwitch(cardX + cardW - 44.0f, r2 + 5.5f, st.drawFovEnabled.load(std::memory_order_relaxed));

        if (PointInRect(mx, my, cardX + 10.0f, r3, rowW, 26.0f)) {
            DrawRect(cardX + 10.0f, r3, rowW, 26.0f, 0.09f, 0.11f, 0.16f, 1.0f);
        }
        DrawText2D(cardX + 16.0f, r3 + 18.0f, "Reach", 0.88f, 0.91f, 0.96f, 1.0f);
        DrawToggleSwitch(cardX + cardW - 44.0f, r3 + 5.5f, st.reachEnabled.load(std::memory_order_relaxed));

        if (PointInRect(mx, my, cardX + 10.0f, r4, rowW, 26.0f)) {
            DrawRect(cardX + 10.0f, r4, rowW, 26.0f, 0.09f, 0.11f, 0.16f, 1.0f);
        }
        DrawText2D(cardX + 16.0f, r4 + 18.0f, "Hitbox Expander", 0.88f, 0.91f, 0.96f, 1.0f);
        DrawToggleSwitch(cardX + cardW - 44.0f, r4 + 5.5f, st.hitboxEnabled.load(std::memory_order_relaxed));

        const float fov = st.aimFov.load(std::memory_order_relaxed);
        const float smooth = st.aimSmooth.load(std::memory_order_relaxed);
        const float range = st.aimRange.load(std::memory_order_relaxed);
        const float reach = st.reachDist.load(std::memory_order_relaxed);
        const float hbox = st.hitboxExpand.load(std::memory_order_relaxed);

        char bufFov[16]{}, bufSm[16]{}, bufRng[16]{}, bufRch[16]{}, bufHb[16]{};
        std::snprintf(bufFov, sizeof(bufFov), "%.0f deg", fov);
        if (smooth <= 1.05f) std::snprintf(bufSm, sizeof(bufSm), "Instant");
        else std::snprintf(bufSm, sizeof(bufSm), "%.1f", smooth);
        std::snprintf(bufRng, sizeof(bufRng), "%.1f m", range);
        std::snprintf(bufRch, sizeof(bufRch), "%.2f m", reach);
        std::snprintf(bufHb, sizeof(bufHb), "+%.2f m", hbox);

        DrawSlider(cardX + 14.0f, r4 + 32.0f, cardW - 28.0f, "FOV", bufFov, (fov - 5.0f) / 85.0f);
        DrawSlider(cardX + 14.0f, r4 + 72.0f, cardW - 28.0f, "Smooth", bufSm, (smooth - 1.0f) / 14.0f);
        DrawSlider(cardX + 14.0f, r4 + 112.0f, cardW - 28.0f, "Aim Range", bufRng, (range - 3.0f) / 9.0f);
        DrawSlider(cardX + 14.0f, r4 + 152.0f, cardW - 28.0f, "Reach Dist", bufRch, (reach - 3.0f) / 7.0f);
        DrawSlider(cardX + 14.0f, r4 + 192.0f, cardW - 28.0f, "Hitbox Size", bufHb, hbox / 3.0f);
    } else {
        DrawText2D(cardX + 12.0f, cardY + 19.0f, "SESSION", 0.11f, 0.63f, 1.0f, 1.0f, true);
        const float r1 = cardY + 36.0f;
        const float rowW = cardW - 20.0f;
        if (PointInRect(mx, my, cardX + 10.0f, r1, rowW, 26.0f)) {
            DrawRect(cardX + 10.0f, r1, rowW, 26.0f, 0.09f, 0.11f, 0.16f, 1.0f);
        }
        DrawText2D(cardX + 16.0f, r1 + 18.0f, "Anti-SS", 0.88f, 0.91f, 0.96f, 1.0f);
        DrawToggleSwitch(cardX + cardW - 44.0f, r1 + 5.5f, st.antiScreenshotEnabled.load(std::memory_order_relaxed));

        const float btnY = r1 + 40.0f;
        const bool hoverBtn = PointInRect(mx, my, cardX + 12.0f, btnY, cardW - 24.0f, 30.0f);
        DrawRect(cardX + 12.0f, btnY, cardW - 24.0f, 30.0f,
                 hoverBtn ? 0.30f : 0.20f, 0.10f, 0.13f, 1.0f);
        DrawRectOutline(cardX + 12.0f, btnY, cardW - 24.0f, 30.0f, 1.0f, 0.78f, 0.24f, 0.28f, 0.9f);
        DrawText2D(cardX + 22.0f, btnY + 20.0f, "Unload  [END]", 0.96f, 0.84f, 0.86f, 1.0f);
    }
}

inline void RenderWatermark() {
    auto& st = Get();
    if (!st.watermarkEnabled.load(std::memory_order_relaxed)) return;

    char buf[64]{};
    std::snprintf(buf, sizeof(buf), " |  FPS: %d  |  1.8.9", st.currentFps);

    const float x = 12.0f;
    const float y = 12.0f;
    const float w = 225.0f;
    const float h = 26.0f;

    DrawRect(x, y, w, h, 0.051f, 0.063f, 0.090f, 0.92f);
    DrawRect(x, y, w, 2.0f, 0.11f, 0.63f, 1.0f, 1.0f);
    DrawRectOutline(x, y, w, h, 1.0f, 0.11f, 0.15f, 0.22f, 1.0f);

    DrawText2D(x + 10.0f, y + 18.0f, "CRAFTRISE", 0.11f, 0.63f, 1.0f, 1.0f, true);
    DrawText2D(x + 92.0f, y + 18.0f, buf, 0.88f, 0.91f, 0.96f, 1.0f, false);
}

} // namespace menu_ui
