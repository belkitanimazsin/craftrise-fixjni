# CraftRise 1.8.9 Internal (`SELY - ARDA`)

C++20 / OpenGL / JNI-JVMTI internal overlay, ESP, and combat utility for **CraftRise 1.8.9** (`craftrise-x64.exe`).

## Features

### Visuals
- **ESP Box** (`F8`): Red 2D bounding boxes projected from `ActiveRenderInfo` (`MODELVIEW` / `PROJECTION` / `VIEWPORT`), filtered to `EntityPlayer` instances (excludes `ArmorStand` holograms).
- **HP Bar**: Vertical health bar with dynamic green-to-yellow-to-red color grading.
- **Skeleton**: 3D-to-2D player skeleton with movement-based arm/leg swing animation.
- **Watermark**: Top-left Neverlose-styled bar showing live FPS and version.
- **Fullbright**: Overrides `GameSettings.gammaSetting` to `100.0f` and restores the original value when disabled or unloaded.

### Combat
- **Aimbot** (`F7`): Always-on (when enabled, game focused, menu closed) with configurable `FOV` (`5–90°`), `Smooth` (`Instant` at `1.0` up to `15.0`), `Aim Range` (`3.0–12.0 m`), and **Draw FOV** screen-space circle.
- **Reach**: Ray-AABB hit extension (`3.00–10.00 m`) via `PlayerControllerMP.attackEntity`.
- **Hitbox Expander**: Expands target AABB (`+0.00–+3.00 m`) on left-click without double-hitting inside vanilla range.

### Misc & UI
- **Neverlose-Style Menu** (`INSERT`): Draggable sidebar UI (`Visuals`, `Combat`, `Misc`) with `WndProc` input capture while open.
- **Anti-SS**: Hooks `opengl32.dll!glReadPixels` and `gdi32.dll!BitBlt` to hide overlays during large screen/window captures.
- **Safe Unload** (`END`): Restores `WndProc`, `glReadPixels`, `BitBlt`, `wglSwapBuffers`, and original gamma before `FreeLibraryAndExitThread`.

## Controls

| Key | Action |
| --- | --- |
| `INSERT` | Toggle menu |
| `F7` | Toggle Aimbot |
| `F8` | Toggle ESP Box |
| `END` | Unload DLL |

## Project Structure

- `esp_dll.cpp` — Entry point, `wglSwapBuffers` / `glReadPixels` / `BitBlt` inline hooks, render & combat loop
- `jvm_bridge.hpp` — `JNI_GetCreatedJavaVMs` / `AttachCurrentThread` bypass, reflection field/method bridge
- `esp_config.hpp` — CraftRise 1.8.9 obfuscated class/field/method mappings, hotkeys, colors
- `w2s_math.hpp` — OpenGL column-major World-to-Screen and 8-corner AABB projection
- `aim_math.hpp` — Minecraft yaw/pitch calculation, smoothing, and Ray-AABB intersection
- `menu_ui.hpp` — OpenGL 2D menu, `wglUseFontBitmapsA` text rendering, `WndProc` hook
- `injector.cpp` — `LoadLibraryW` injector with animated ASCII wait loop for `craftrise-x64.exe`
- `build.bat` — Build script for `esp.dll` and `injector.exe`
- `include/` — `jni.h`, `jni_md.h`, `jvmti.h`

## Build

Requires **MinGW-w64 `g++`** (C++20, x64):

```bat
build.bat
```

Outputs `esp.dll` and `injector.exe`.

## Usage

1. Run `injector.exe` (if `craftrise-x64.exe` is not open yet, it waits until `jvm.dll` and `opengl32.dll` are loaded and injects automatically).
2. Or pass explicit arguments:
   ```bat
   injector.exe <pid_or_process_name> <path_to_dll>
   ```
3. Press `INSERT` in-game to open/close the menu, or `END` to unload.
