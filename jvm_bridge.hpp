#pragma once

#include <Windows.h>
#include <jni.h>
#include <jvmti.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "esp_config.hpp"

struct EspPlayerSample {
    jint listIndex;
    double x, y, z;
    double prevX, prevZ;
    float width, height;
    float yaw, pitch;
    float health, maxHealth;
};

struct EspFrameData {
    float modelView[16]{};
    float projection[16]{};
    int   viewport[4]{};
    double renderPosX = 0.0;
    double renderPosY = 0.0;
    double renderPosZ = 0.0;
    double localX = 0.0;
    double localY = 0.0;
    double localZ = 0.0;
    float  localYaw = 0.0f;
    float  localPitch = 0.0f;
    std::vector<EspPlayerSample> players;
};

class JvmBridge {
public:
    bool Init(FILE* log) {
        HMODULE jvmMod = GetModuleHandleA("jvm.dll");
        if (!jvmMod) return false;

        using tGetVMs = jint(JNICALL*)(JavaVM**, jsize, jsize*);
        auto getVMs = reinterpret_cast<tGetVMs>(GetProcAddress(jvmMod, "JNI_GetCreatedJavaVMs"));
        if (!getVMs) return false;

        jsize count = 0;
        if (getVMs(&vm_, 1, &count) != JNI_OK || !vm_) {
            vm_ = ResolveMainVmFromStub(reinterpret_cast<const uint8_t*>(getVMs));
        }
        if (!vm_) {
            if (log) std::fprintf(log, "JvmBridge: failed to resolve JavaVM*\n");
            return false;
        }

        JNIEnv* env = nullptr;
        bool attached = false;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_8) == JNI_EDETACHED) {
            if (!AttachBypassed(jvmMod, &env)) {
                if (log) std::fprintf(log, "JvmBridge: failed to attach setup thread\n");
                return false;
            }
            attached = true;
        }

        bool ok = ResolveIds(env, log);
        if (attached) {
            vm_->DetachCurrentThread();
        }
        ready_ = ok;
        return ok;
    }

    void Shutdown() {
        if (!vm_) return;
        JNIEnv* env = nullptr;
        bool attached = false;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_8) == JNI_EDETACHED) {
            HMODULE jvmMod = GetModuleHandleA("jvm.dll");
            if (jvmMod && AttachBypassed(jvmMod, &env)) attached = true;
        }
        if (env) {
            auto del = [&](auto& ref) {
                if (ref) { env->DeleteGlobalRef(ref); ref = nullptr; }
            };
            del(clsMinecraft_);
            del(clsEntityPlayer_);
            del(clsEntityLivingBase_);
            del(fldLocalPlayer_);
            del(fldWorld_);
            del(fldRenderMgr_);
            del(fldGameSettings_);
            del(fldGammaSetting_);
            del(fldPlayerController_);
            del(fldRenderPosX_);
            del(fldRenderPosY_);
            del(fldRenderPosZ_);
            del(fldPlayerEntities_);
            del(fldPosX_);
            del(fldPosY_);
            del(fldPosZ_);
            del(fldPrevPosX_);
            del(fldPrevPosZ_);
            del(fldWidth_);
            del(fldHeight_);
            del(fldYaw_);
            del(fldPrevYaw_);
            del(fldPitch_);
            del(fldPrevPitch_);
            del(bufModelView_);
            del(bufProjection_);
            del(bufViewport_);
        }
        if (attached) vm_->DetachCurrentThread();
        ready_ = false;
    }

    // Must be called from an already-attached JVM thread (e.g. main OpenGL render thread).
    bool CaptureFrame(EspFrameData& out) {
        if (!ready_ || !vm_) return false;
        JNIEnv* env = nullptr;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_8) != JNI_OK || !env) {
            return false;
        }

        if (env->PushLocalFrame(64) != 0) return false;

        jobject mc = env->CallStaticObjectMethod(clsMinecraft_, midGetMc_);
        if (ClearIfException(env) || !mc) {
            env->PopLocalFrame(nullptr);
            return false;
        }

        jobject localPlayer = env->CallObjectMethod(fldLocalPlayer_, midFldGet_, mc);
        jobject world       = env->CallObjectMethod(fldWorld_, midFldGet_, mc);
        jobject renderMgr   = env->CallObjectMethod(fldRenderMgr_, midFldGet_, mc);
        if (ClearIfException(env) || !localPlayer || !world || !renderMgr) {
            env->PopLocalFrame(nullptr);
            return false;
        }

        out.renderPosX = env->CallDoubleMethod(fldRenderPosX_, midFldGetDouble_, renderMgr);
        out.renderPosY = env->CallDoubleMethod(fldRenderPosY_, midFldGetDouble_, renderMgr);
        out.renderPosZ = env->CallDoubleMethod(fldRenderPosZ_, midFldGetDouble_, renderMgr);
        out.localX     = env->CallDoubleMethod(fldPosX_, midFldGetDouble_, localPlayer);
        out.localY     = env->CallDoubleMethod(fldPosY_, midFldGetDouble_, localPlayer);
        out.localZ     = env->CallDoubleMethod(fldPosZ_, midFldGetDouble_, localPlayer);
        out.localYaw   = fldYaw_ ? env->CallFloatMethod(fldYaw_, midFldGetFloat_, localPlayer) : 0.0f;
        out.localPitch = fldPitch_ ? env->CallFloatMethod(fldPitch_, midFldGetFloat_, localPlayer) : 0.0f;
        if (ClearIfException(env) ||
            !std::isfinite(out.renderPosX) || !std::isfinite(out.renderPosY) || !std::isfinite(out.renderPosZ) ||
            !std::isfinite(out.localX) || !std::isfinite(out.localY) || !std::isfinite(out.localZ)) {
            env->PopLocalFrame(nullptr);
            return false;
        }

        for (int i = 0; i < 16; ++i) {
            out.modelView[i]  = env->CallFloatMethod(bufModelView_, midFbGet_, i);
            out.projection[i] = env->CallFloatMethod(bufProjection_, midFbGet_, i);
        }
        for (int i = 0; i < 4; ++i) {
            out.viewport[i] = env->CallIntMethod(bufViewport_, midIbGet_, i);
        }
        if (ClearIfException(env) || out.viewport[2] <= 0 || out.viewport[3] <= 0) {
            env->PopLocalFrame(nullptr);
            return false;
        }

        jobject playerList = env->CallObjectMethod(fldPlayerEntities_, midFldGet_, world);
        if (ClearIfException(env) || !playerList) {
            env->PopLocalFrame(nullptr);
            return false;
        }

        jint count = env->CallIntMethod(playerList, midListSize_);
        if (ClearIfException(env) || count <= 0) {
            env->PopLocalFrame(nullptr);
            return false;
        }
        if (count > 512) count = 512;

        if (out.players.capacity() < static_cast<size_t>(count)) {
            out.players.reserve(static_cast<size_t>(count));
        }
        out.players.clear();

        for (jint i = 0; i < count; ++i) {
            jobject ent = env->CallObjectMethod(playerList, midListGet_, i);
            if (ClearIfException(env) || !ent) continue;

            if (!env->IsSameObject(ent, localPlayer) &&
                (!clsEntityPlayer_ || env->IsInstanceOf(ent, clsEntityPlayer_))) {
                double px   = env->CallDoubleMethod(fldPosX_, midFldGetDouble_, ent);
                double py   = env->CallDoubleMethod(fldPosY_, midFldGetDouble_, ent);
                double pz   = env->CallDoubleMethod(fldPosZ_, midFldGetDouble_, ent);
                double prx  = fldPrevPosX_ ? env->CallDoubleMethod(fldPrevPosX_, midFldGetDouble_, ent) : px;
                double prz  = fldPrevPosZ_ ? env->CallDoubleMethod(fldPrevPosZ_, midFldGetDouble_, ent) : pz;
                float w     = env->CallFloatMethod(fldWidth_, midFldGetFloat_, ent);
                float h     = env->CallFloatMethod(fldHeight_, midFldGetFloat_, ent);
                float yaw   = fldYaw_ ? env->CallFloatMethod(fldYaw_, midFldGetFloat_, ent) : 0.0f;
                float pitch = fldPitch_ ? env->CallFloatMethod(fldPitch_, midFldGetFloat_, ent) : 0.0f;
                float hp    = midGetHealth_ ? env->CallFloatMethod(ent, midGetHealth_) : 20.0f;
                float mhp   = midGetMaxHealth_ ? env->CallFloatMethod(ent, midGetMaxHealth_) : 20.0f;
                if (!ClearIfException(env) &&
                    std::isfinite(px) && std::isfinite(py) && std::isfinite(pz) &&
                    w > 0.05f && w < 5.0f && h > 0.1f && h < 5.0f) {
                    if (!std::isfinite(prx)) prx = px;
                    if (!std::isfinite(prz)) prz = pz;
                    if (!std::isfinite(yaw)) yaw = 0.0f;
                    if (!std::isfinite(pitch)) pitch = 0.0f;
                    if (!std::isfinite(mhp) || mhp < 1.0f) mhp = 20.0f;
                    if (!std::isfinite(hp) || hp < 0.0f) hp = 0.0f;
                    if (hp > mhp) hp = mhp;
                    out.players.push_back({ i, px, py, pz, prx, prz, w, h, yaw, pitch, hp, mhp });
                }
            }
            env->DeleteLocalRef(ent);
        }

        env->PopLocalFrame(nullptr);
        return !out.players.empty();
    }

    bool SetLocalAngles(float yaw, float pitch) {
        if (!ready_ || !vm_ || !fldYaw_ || !fldPitch_ || !midFldSetFloat_) return false;
        if (!std::isfinite(yaw) || !std::isfinite(pitch)) return false;
        JNIEnv* env = nullptr;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_8) != JNI_OK || !env) {
            return false;
        }
        if (env->PushLocalFrame(16) != 0) return false;
        jobject mc = env->CallStaticObjectMethod(clsMinecraft_, midGetMc_);
        jobject lp = (!ClearIfException(env) && mc) ? env->CallObjectMethod(fldLocalPlayer_, midFldGet_, mc) : nullptr;
        bool ok = false;
        if (!ClearIfException(env) && lp) {
            env->CallVoidMethod(fldYaw_, midFldSetFloat_, lp, yaw);
            if (fldPrevYaw_) env->CallVoidMethod(fldPrevYaw_, midFldSetFloat_, lp, yaw);
            env->CallVoidMethod(fldPitch_, midFldSetFloat_, lp, pitch);
            if (fldPrevPitch_) env->CallVoidMethod(fldPrevPitch_, midFldSetFloat_, lp, pitch);
            ok = !ClearIfException(env);
        }
        env->PopLocalFrame(nullptr);
        return ok;
    }

    bool AttackPlayerAtIndex(jint listIndex) {
        if (!ready_ || !vm_ || !fldPlayerController_ || !midAttackEntity_ || listIndex < 0) return false;
        JNIEnv* env = nullptr;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_8) != JNI_OK || !env) return false;
        if (env->PushLocalFrame(32) != 0) return false;

        jobject mc = env->CallStaticObjectMethod(clsMinecraft_, midGetMc_);
        jobject lp = (!ClearIfException(env) && mc) ? env->CallObjectMethod(fldLocalPlayer_, midFldGet_, mc) : nullptr;
        jobject w  = (!ClearIfException(env) && mc) ? env->CallObjectMethod(fldWorld_, midFldGet_, mc) : nullptr;
        jobject pc = (!ClearIfException(env) && mc) ? env->CallObjectMethod(fldPlayerController_, midFldGet_, mc) : nullptr;
        jobject pl = (!ClearIfException(env) && w)  ? env->CallObjectMethod(fldPlayerEntities_, midFldGet_, w) : nullptr;

        bool ok = false;
        if (!ClearIfException(env) && lp && pc && pl) {
            jint sz = env->CallIntMethod(pl, midListSize_);
            if (!ClearIfException(env) && listIndex < sz) {
                jobject target = env->CallObjectMethod(pl, midListGet_, listIndex);
                if (!ClearIfException(env) && target && !env->IsSameObject(target, lp)) {
                    env->CallBooleanMethod(pc, midAttackEntity_, lp, target);
                    ok = !ClearIfException(env);
                }
            }
        }
        env->PopLocalFrame(nullptr);
        return ok;
    }

    bool GetGamma(float& outGamma) {
        if (!ready_ || !vm_ || !fldGameSettings_ || !fldGammaSetting_) return false;
        JNIEnv* env = nullptr;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_8) != JNI_OK || !env) return false;
        if (env->PushLocalFrame(16) != 0) return false;
        jobject mc = env->CallStaticObjectMethod(clsMinecraft_, midGetMc_);
        jobject gs = (!ClearIfException(env) && mc) ? env->CallObjectMethod(fldGameSettings_, midFldGet_, mc) : nullptr;
        bool ok = false;
        if (!ClearIfException(env) && gs) {
            outGamma = env->CallFloatMethod(fldGammaSetting_, midFldGetFloat_, gs);
            ok = !ClearIfException(env) && std::isfinite(outGamma);
        }
        env->PopLocalFrame(nullptr);
        return ok;
    }

    bool SetGamma(float gamma) {
        if (!ready_ || !vm_ || !fldGameSettings_ || !fldGammaSetting_ || !midFldSetFloat_) return false;
        if (!std::isfinite(gamma)) return false;
        JNIEnv* env = nullptr;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_8) != JNI_OK || !env) return false;
        if (env->PushLocalFrame(16) != 0) return false;
        jobject mc = env->CallStaticObjectMethod(clsMinecraft_, midGetMc_);
        jobject gs = (!ClearIfException(env) && mc) ? env->CallObjectMethod(fldGameSettings_, midFldGet_, mc) : nullptr;
        bool ok = false;
        if (!ClearIfException(env) && gs) {
            env->CallVoidMethod(fldGammaSetting_, midFldSetFloat_, gs, gamma);
            ok = !ClearIfException(env);
        }
        env->PopLocalFrame(nullptr);
        return ok;
    }

private:
    JavaVM* vm_ = nullptr;
    bool ready_ = false;

    jclass clsMinecraft_ = nullptr;
    jclass clsEntityPlayer_ = nullptr;
    jclass clsEntityLivingBase_ = nullptr;
    jmethodID midGetMc_ = nullptr;
    jmethodID midGetHealth_ = nullptr;
    jmethodID midGetMaxHealth_ = nullptr;
    jmethodID midAttackEntity_ = nullptr;

    jmethodID midFldGet_       = nullptr;
    jmethodID midFldGetDouble_ = nullptr;
    jmethodID midFldGetFloat_  = nullptr;
    jmethodID midFldSetFloat_  = nullptr;

    jobject fldLocalPlayer_    = nullptr;
    jobject fldWorld_          = nullptr;
    jobject fldRenderMgr_      = nullptr;
    jobject fldGameSettings_   = nullptr;
    jobject fldGammaSetting_   = nullptr;
    jobject fldPlayerController_ = nullptr;
    jobject fldRenderPosX_     = nullptr;
    jobject fldRenderPosY_     = nullptr;
    jobject fldRenderPosZ_     = nullptr;
    jobject fldPlayerEntities_ = nullptr;
    jobject fldPosX_           = nullptr;
    jobject fldPosY_           = nullptr;
    jobject fldPosZ_           = nullptr;
    jobject fldPrevPosX_       = nullptr;
    jobject fldPrevPosZ_       = nullptr;
    jobject fldWidth_          = nullptr;
    jobject fldHeight_         = nullptr;
    jobject fldYaw_            = nullptr;
    jobject fldPrevYaw_        = nullptr;
    jobject fldPitch_          = nullptr;
    jobject fldPrevPitch_      = nullptr;

    jobject bufModelView_  = nullptr;
    jobject bufProjection_ = nullptr;
    jobject bufViewport_   = nullptr;
    jmethodID midFbGet_    = nullptr;
    jmethodID midIbGet_    = nullptr;
    jmethodID midListSize_ = nullptr;
    jmethodID midListGet_  = nullptr;

    static bool ClearIfException(JNIEnv* env) {
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            return true;
        }
        return false;
    }

    static JavaVM* ResolveMainVmFromStub(const uint8_t* fn) {
        static const uint8_t kSuffix[] = { 0x48, 0x89, 0x01, 0x33, 0xC0, 0xC3 };
        for (size_t i = 0; i + 7 + sizeof(kSuffix) <= 64; ++i) {
            if (fn[i] == 0x48 && fn[i + 1] == 0x8D && fn[i + 2] == 0x05 &&
                std::memcmp(fn + i + 7, kSuffix, sizeof(kSuffix)) == 0) {
                int32_t disp = 0;
                std::memcpy(&disp, fn + i + 3, sizeof(disp));
                return reinterpret_cast<JavaVM*>(reinterpret_cast<uintptr_t>(fn + i + 7) + disp);
            }
        }
        return nullptr;
    }

    bool AttachBypassed(HMODULE jvmMod, JNIEnv** outEnv) {
        uintptr_t attachAddr = reinterpret_cast<uintptr_t>(vm_->functions->AttachCurrentThread);
        const uint8_t* b = reinterpret_cast<const uint8_t*>(attachAddr);
        if (b[0] != 0xE9 && !(b[0] == 0xFF && b[1] == 0x25)) {
            return vm_->AttachCurrentThread(reinterpret_cast<void**>(outEnv), nullptr) == JNI_OK && *outEnv;
        }

        char jvmPath[MAX_PATH]{};
        if (!GetModuleFileNameA(jvmMod, jvmPath, MAX_PATH)) return false;
        HMODULE diskJvm = LoadLibraryExA(jvmPath, nullptr, DONT_RESOLVE_DLL_REFERENCES);
        if (!diskJvm) return false;

        uintptr_t liveBase = reinterpret_cast<uintptr_t>(jvmMod);
        uintptr_t diskBase = reinterpret_cast<uintptr_t>(diskJvm);
        const uint8_t* diskFn = reinterpret_cast<const uint8_t*>(diskBase + (attachAddr - liveBase));
        static const uint8_t kPrefix[] = { 0x45, 0x33, 0xC0, 0x49, 0x8B, 0xD1, 0x49, 0x8B, 0xCA, 0xE9 };
        uintptr_t targetRva = 0;
        for (size_t i = 0; i + sizeof(kPrefix) + 4 <= 64; ++i) {
            if (std::memcmp(diskFn + i, kPrefix, sizeof(kPrefix)) == 0) {
                int32_t disp = 0;
                std::memcpy(&disp, diskFn + i + sizeof(kPrefix), sizeof(disp));
                targetRva = (reinterpret_cast<uintptr_t>(diskFn + i + sizeof(kPrefix) + 4) + disp) - diskBase;
                break;
            }
        }

        using tAttachInternal = jint(__fastcall*)(void**, void*, uint8_t);
        bool ok = false;
        if (targetRva && std::memcmp(reinterpret_cast<const void*>(liveBase + targetRva),
                                     reinterpret_cast<const void*>(diskBase + targetRva), 16) == 0) {
            auto fn = reinterpret_cast<tAttachInternal>(liveBase + targetRva);
            ok = (fn(reinterpret_cast<void**>(outEnv), nullptr, 0) == JNI_OK && *outEnv);
        }
        FreeLibrary(diskJvm);
        return ok;
    }

    static std::string JStringToStd(JNIEnv* env, jstring js) {
        if (!js) return "";
        const char* utf = env->GetStringUTFChars(js, nullptr);
        std::string s = utf ? utf : "";
        if (utf) env->ReleaseStringUTFChars(js, utf);
        return s;
    }

    static jobject FindDeclaredFieldGlobal(JNIEnv* env, jclass cls, const char* fieldName, jclass* outTypeCls = nullptr) {
        jclass clsClass = env->FindClass("java/lang/Class");
        jclass fldClass = env->FindClass("java/lang/reflect/Field");
        jmethodID midDeclFields = env->GetMethodID(clsClass, "getDeclaredFields", "()[Ljava/lang/reflect/Field;");
        jmethodID midFldName = env->GetMethodID(fldClass, "getName", "()Ljava/lang/String;");
        jmethodID midFldType = env->GetMethodID(fldClass, "getType", "()Ljava/lang/Class;");
        jmethodID midSetAcc  = env->GetMethodID(fldClass, "setAccessible", "(Z)V");

        jobjectArray arr = static_cast<jobjectArray>(env->CallObjectMethod(cls, midDeclFields));
        jobject result = nullptr;
        if (arr) {
            jsize n = env->GetArrayLength(arr);
            for (jsize i = 0; i < n; ++i) {
                jobject f = env->GetObjectArrayElement(arr, i);
                jstring jn = static_cast<jstring>(env->CallObjectMethod(f, midFldName));
                std::string fn = JStringToStd(env, jn);
                env->DeleteLocalRef(jn);
                if (fn == fieldName) {
                    env->CallVoidMethod(f, midSetAcc, JNI_TRUE);
                    result = env->NewGlobalRef(f);
                    if (outTypeCls) {
                        *outTypeCls = static_cast<jclass>(env->CallObjectMethod(f, midFldType));
                    }
                    env->DeleteLocalRef(f);
                    break;
                }
                env->DeleteLocalRef(f);
            }
            env->DeleteLocalRef(arr);
        }
        env->DeleteLocalRef(fldClass);
        env->DeleteLocalRef(clsClass);
        return result;
    }

    bool ResolveIds(JNIEnv* env, FILE* log) {
        jvmtiEnv* jvmti = nullptr;
        if (vm_->GetEnv(reinterpret_cast<void**>(&jvmti), JVMTI_VERSION_1_2) != JNI_OK || !jvmti) {
            if (log) std::fprintf(log, "JvmBridge: JVMTI unavailable\n");
            return false;
        }

        jint clsCount = 0;
        jclass* classes = nullptr;
        if (jvmti->GetLoadedClasses(&clsCount, &classes) != JVMTI_ERROR_NONE || !classes) {
            return false;
        }

        jclass clsClass = env->FindClass("java/lang/Class");
        jmethodID midClsName = env->GetMethodID(clsClass, "getName", "()Ljava/lang/String;");

        jclass localMc = nullptr, localAri = nullptr, localEntity = nullptr, localWorld = nullptr;
        for (jint i = 0; i < clsCount; ++i) {
            jstring jn = static_cast<jstring>(env->CallObjectMethod(classes[i], midClsName));
            if (ClearIfException(env)) continue;
            std::string name = JStringToStd(env, jn);
            env->DeleteLocalRef(jn);
            if (name == esp_cfg::kClassMinecraft)        localMc     = static_cast<jclass>(env->NewLocalRef(classes[i]));
            if (name == esp_cfg::kClassActiveRenderInfo) localAri    = static_cast<jclass>(env->NewLocalRef(classes[i]));
            if (name == esp_cfg::kClassEntity)           localEntity = static_cast<jclass>(env->NewLocalRef(classes[i]));
            if (name == esp_cfg::kClassEntityLivingBase) clsEntityLivingBase_ = static_cast<jclass>(env->NewGlobalRef(classes[i]));
            if (name == esp_cfg::kClassWorld)            localWorld  = static_cast<jclass>(env->NewLocalRef(classes[i]));
            if (name == "craftrise.\xD0\x8B\xCA\xA4")    clsEntityPlayer_ = static_cast<jclass>(env->NewGlobalRef(classes[i]));
        }
        jvmti->Deallocate(reinterpret_cast<unsigned char*>(classes));
        env->DeleteLocalRef(clsClass);

        if (!localMc || !localAri || !localEntity || !localWorld) {
            if (log) std::fprintf(log, "JvmBridge: missing class (mc=%p ari=%p ent=%p w=%p)\n",
                                  localMc, localAri, localEntity, localWorld);
            return false;
        }

        jclass fldClass = env->FindClass("java/lang/reflect/Field");
        midFldGet_       = env->GetMethodID(fldClass, "get", "(Ljava/lang/Object;)Ljava/lang/Object;");
        midFldGetDouble_ = env->GetMethodID(fldClass, "getDouble", "(Ljava/lang/Object;)D");
        midFldGetFloat_  = env->GetMethodID(fldClass, "getFloat", "(Ljava/lang/Object;)F");
        midFldSetFloat_  = env->GetMethodID(fldClass, "setFloat", "(Ljava/lang/Object;F)V");
        env->DeleteLocalRef(fldClass);

        clsMinecraft_ = static_cast<jclass>(env->NewGlobalRef(localMc));
        midGetMc_ = env->GetStaticMethodID(clsMinecraft_, esp_cfg::kMcStaticGetterName, esp_cfg::kMcStaticGetterSig);
        if (ClearIfException(env) || !midGetMc_) {
            if (log) std::fprintf(log, "JvmBridge: missing getMinecraft()\n");
            return false;
        }

        jclass clsRenderMgr = nullptr;
        jclass clsGameSettings = nullptr;
        jclass clsPlayerCtrl = nullptr;
        fldLocalPlayer_      = FindDeclaredFieldGlobal(env, localMc, esp_cfg::kFieldLocalPlayer);
        fldWorld_            = FindDeclaredFieldGlobal(env, localMc, esp_cfg::kFieldWorld);
        fldRenderMgr_        = FindDeclaredFieldGlobal(env, localMc, esp_cfg::kFieldRenderManager, &clsRenderMgr);
        fldGameSettings_     = FindDeclaredFieldGlobal(env, localMc, esp_cfg::kFieldGameSettings, &clsGameSettings);
        fldPlayerController_ = FindDeclaredFieldGlobal(env, localMc, esp_cfg::kFieldPlayerController, &clsPlayerCtrl);

        if (!fldLocalPlayer_ || !fldWorld_ || !fldRenderMgr_ || !clsRenderMgr) {
            if (log) std::fprintf(log, "JvmBridge: missing MC fields\n");
            return false;
        }
        if (clsGameSettings) {
            fldGammaSetting_ = FindDeclaredFieldGlobal(env, clsGameSettings, esp_cfg::kFieldGammaSetting);
        }
        if (clsPlayerCtrl) {
            midAttackEntity_ = env->GetMethodID(clsPlayerCtrl, esp_cfg::kMethodAttackEntity, esp_cfg::kMethodAttackEntitySig);
            if (ClearIfException(env)) midAttackEntity_ = nullptr;
        }

        fldRenderPosX_ = FindDeclaredFieldGlobal(env, clsRenderMgr, esp_cfg::kFieldRenderPosX);
        fldRenderPosY_ = FindDeclaredFieldGlobal(env, clsRenderMgr, esp_cfg::kFieldRenderPosY);
        fldRenderPosZ_ = FindDeclaredFieldGlobal(env, clsRenderMgr, esp_cfg::kFieldRenderPosZ);

        fldPlayerEntities_ = FindDeclaredFieldGlobal(env, localWorld, esp_cfg::kFieldPlayerEntities);

        fldPosX_      = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldPosX);
        fldPosY_      = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldPosY);
        fldPosZ_      = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldPosZ);
        fldPrevPosX_  = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldPrevPosX);
        fldPrevPosZ_  = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldPrevPosZ);
        fldWidth_  = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldWidth);
        fldHeight_ = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldHeight);
        fldYaw_       = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldYaw);
        fldPrevYaw_   = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldPrevYaw);
        fldPitch_     = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldPitch);
        fldPrevPitch_ = FindDeclaredFieldGlobal(env, localEntity, esp_cfg::kFieldPrevPitch);

        jobject fMv = FindDeclaredFieldGlobal(env, localAri, esp_cfg::kFieldAriModelView);
        jobject fPr = FindDeclaredFieldGlobal(env, localAri, esp_cfg::kFieldAriProjection);
        jobject fVp = FindDeclaredFieldGlobal(env, localAri, esp_cfg::kFieldAriViewport);

        jobject mvObj = fMv ? env->CallObjectMethod(fMv, midFldGet_, nullptr) : nullptr;
        jobject prObj = fPr ? env->CallObjectMethod(fPr, midFldGet_, nullptr) : nullptr;
        jobject vpObj = fVp ? env->CallObjectMethod(fVp, midFldGet_, nullptr) : nullptr;
        if (fMv) env->DeleteGlobalRef(fMv);
        if (fPr) env->DeleteGlobalRef(fPr);
        if (fVp) env->DeleteGlobalRef(fVp);

        if (ClearIfException(env) || !mvObj || !prObj || !vpObj) {
            if (log) std::fprintf(log, "JvmBridge: missing ARI buffers\n");
            return false;
        }

        bufModelView_  = env->NewGlobalRef(mvObj);
        bufProjection_ = env->NewGlobalRef(prObj);
        bufViewport_   = env->NewGlobalRef(vpObj);

        jclass fbCls = env->FindClass("java/nio/FloatBuffer");
        jclass ibCls = env->FindClass("java/nio/IntBuffer");
        jclass listCls = env->FindClass("java/util/List");
        midFbGet_    = env->GetMethodID(fbCls, "get", "(I)F");
        midIbGet_    = env->GetMethodID(ibCls, "get", "(I)I");
        midListSize_ = env->GetMethodID(listCls, "size", "()I");
        midListGet_  = env->GetMethodID(listCls, "get", "(I)Ljava/lang/Object;");

        if (clsEntityLivingBase_) {
            midGetHealth_    = env->GetMethodID(clsEntityLivingBase_, esp_cfg::kMethodGetHealth, "()F");
            if (ClearIfException(env)) midGetHealth_ = nullptr;
            midGetMaxHealth_ = env->GetMethodID(clsEntityLivingBase_, esp_cfg::kMethodGetMaxHealth, "()F");
            if (ClearIfException(env)) midGetMaxHealth_ = nullptr;
        }

        bool allOk = fldRenderPosX_ && fldRenderPosY_ && fldRenderPosZ_ &&
                     fldPlayerEntities_ && fldPosX_ && fldPosY_ && fldPosZ_ &&
                     fldWidth_ && fldHeight_ && midFbGet_ && midIbGet_ && midListSize_ && midListGet_;
        if (log) std::fprintf(log, "JvmBridge: ResolveIds=%d\n", allOk ? 1 : 0);
        return allOk;
    }
};
