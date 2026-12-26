#pragma once

#include <Windows.h>

namespace esp_cfg {

// Build provenance: CraftRise 1.8.9 (craftrise-x64.exe, OpenJDK 1.8.0_51), measured on PID 30328 & 4764.
// Class names (JVM dot-form for Class.getName()).
inline constexpr const char* kClassMinecraft        = "craftrise.\xD5\x86";
inline constexpr const char* kClassActiveRenderInfo = "craftrise.\xD4\x93";
inline constexpr const char* kClassEntity           = "craftrise.\xC9\xB4\xC9\xB1";
inline constexpr const char* kClassEntityLivingBase = "craftrise.\xC9\xB4\xC3\xA7";
inline constexpr const char* kClassWorld            = "craftrise.\xC5\xB8";

// Minecraft (craftrise.Ն) static getter & instance fields.
inline constexpr const char* kMcStaticGetterName    = "\xCE\xB0";
inline constexpr const char* kMcStaticGetterSig     = "()Lcraftrise/\xD5\x86;";
inline constexpr const char* kFieldLocalPlayer      = "\xC9\xB4";
inline constexpr const char* kFieldWorld            = "\xD3\x80";
inline constexpr const char* kFieldRenderManager    = "\xD2\xB6";
inline constexpr const char* kFieldGameSettings     = "\xCF\x9F";
inline constexpr const char* kFieldGammaSetting     = "\xD3\x84";
inline constexpr const char* kFieldPlayerController = "\xD5\xBD";
inline constexpr const char* kMethodAttackEntity    = "\xC8\xAC";
inline constexpr const char* kMethodAttackEntitySig = "(Lcraftrise/\xD0\x8B\xCE\x9A;Lcraftrise/\xC9\xB4\xC9\xB1;)Z";
inline constexpr float       kFullbrightGamma       = 100.0f;

// ActiveRenderInfo (craftrise.ԓ) static buffers.
inline constexpr const char* kFieldAriModelView     = "\xD0\x9A";
inline constexpr const char* kFieldAriProjection    = "\xC6\x8B";
inline constexpr const char* kFieldAriViewport      = "\xCD\xB0";

// RenderManager (craftrise.ɴҕ) camera origin.
inline constexpr const char* kFieldRenderPosX       = "\xD1\x99";
inline constexpr const char* kFieldRenderPosY       = "\xD2\x99";
inline constexpr const char* kFieldRenderPosZ       = "\xCF\xA2";

// World (craftrise.Ÿ) entity list.
inline constexpr const char* kFieldPlayerEntities   = "\xD1\xBC";

// Entity (craftrise.ɴɱ) coordinates and bounding dimensions.
inline constexpr const char* kFieldPosX             = "\xD5\x8D";
inline constexpr const char* kFieldPosY             = "\xCF\xB5";
inline constexpr const char* kFieldPosZ             = "\xD2\xA4";
inline constexpr const char* kFieldPrevPosX         = "\xCA\xA6";
inline constexpr const char* kFieldPrevPosZ         = "\xCF\xA2";
inline constexpr const char* kFieldWidth            = "\xC3\xAF";
inline constexpr const char* kFieldHeight           = "\xCB\xA0";
inline constexpr const char* kFieldYaw              = "\xC5\xB3";
inline constexpr const char* kFieldPrevYaw          = "\xCE\xA3";
inline constexpr const char* kFieldPitch            = "\xD5\x94";
inline constexpr const char* kFieldPrevPitch        = "\xD0\xB7";

// EntityLivingBase (craftrise.ɴç) health methods.
inline constexpr const char* kMethodGetHealth       = "\xCA\x9A";
inline constexpr const char* kMethodGetMaxHealth    = "\xC4\xA6";

// Hotkeys and visuals.
inline constexpr int   kHotkeyToggleAim = VK_F7;
inline constexpr int   kHotkeyToggleEsp = VK_F8;
inline constexpr int   kHotkeyUnload    = VK_END;
inline constexpr float kMaxRenderDistSq = 256.0f * 256.0f;
inline constexpr float kBoxColor[4]     = { 0.95f, 0.18f, 0.22f, 0.95f };
inline constexpr float kOutlineColor[4] = { 0.00f, 0.00f, 0.00f, 0.85f };
inline constexpr float kSkeletonColor[4]= { 0.96f, 0.96f, 0.98f, 0.95f };

} // namespace esp_cfg
