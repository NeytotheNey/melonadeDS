#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <jni.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <string>
#include <unistd.h>
#include <cstdlib>
#include <MelonDS.h>
#include <MelonDSAudio.h>
#include <RomGbaSlotConfig.h>
#include <android/asset_manager_jni.h>
#include "UriFileHandler.h"
#include "JniEnvHandler.h"
#include "AndroidMelonEventMessenger.h"
#include "MelonDSAndroidInterface.h"
#include "MelonDSAndroidConfiguration.h"
#include "MelonDSAndroidCameraHandler.h"
#include "RetroAchievementsMapper.h"
#include "EmulatorThread.h"
#include "BattleNetworkCompanion.h"
#include "GbaWideView.h"
#include "PerfJNI.h"
#include "debug/DebugLog.h"
#include "PlatformAndroid.h"

#include "Platform.h"
#ifdef MELONADE_DEBUG_TOOLS
#include <cstring>
#include <sys/system_properties.h>
#include "debug/DebugProperties.h"
#endif
#include "perf/PgoDump.h"

enum GbaSlotType {
    NONE = 0,
    GBA_ROM = 1,
    RUMBLE_PAK = 2,
    MEMORY_EXPANSION = 3,
    MOTION_PAK_HOMEBREW = 4,
    MOTION_PAK_RETAIL = 5,
};

MelonDSAndroid::RomGbaSlotConfig* buildGbaSlotConfig(GbaSlotType slotType, const char* romPath, const char* savePath);

static jobject globalCameraManager;
static MelonDSAndroidCameraHandler* androidCameraHandler;

// Returned by getPerformanceEmulationStateFlags(); must match MelonEmulator.PERF_STATE_FLAG_*
static const jint PERF_STATE_FLAG_PAUSED = 1;
static const jint PERF_STATE_FLAG_DS_SLEEP = 2;
static const jint PERF_STATE_FLAG_FAST_FORWARD = 4;

// Paced frames are due a fixed offset after a vsync, so half a refresh of tolerance absorbs that offset and phase error.
static const int64_t PRESENT_DUE_TOLERANCE_REFRESH_DENOMINATOR = 2;
// PresentFrameWrapper.depthCamera's layout (PresentFrameWrapper.kt's DEPTH_CAMERA_*): the projection's 16 floats, then the viewport's 4
static const jsize DEPTH_CAMERA_PROJECTION = 0;
static const jsize DEPTH_CAMERA_VIEWPORT = 16;
static const jsize DEPTH_CAMERA_SIZE = 20;
// FrameRenderCallback.renderFrame's result bits (FrameRenderCallback.RESULT_*)
static const jint RENDER_RESULT_HALVES_AT_1X = 1;
static const jint RENDER_RESULT_ALL_SKIPPED = 2;
// The last render fence waited on, its frame and its context; later commands in that context already run after it. Render thread only.
static EGLSyncKHR waitedRenderFence = EGL_NO_SYNC_KHR;
static uint64_t waitedFrameSequence = 0;
static EGLContext waitedContext = EGL_NO_CONTEXT;

/** Looked up on first call through a never-released global ref, which keeps the method ID valid. */
static jmethodID getRenderFrameMethodId(JNIEnv* env)
{
    static const jmethodID renderFrameMethodId = [env]() {
        jclass localCallbackClass = env->FindClass("me/magnum/melonds/domain/model/render/FrameRenderCallback");
        jclass callbackClass = (jclass) env->NewGlobalRef(localCallbackClass);
        env->DeleteLocalRef(localCallbackClass);
        return env->GetMethodID(callbackClass, "renderFrame", "(ZIIIIIIIIIIIIIIIIIIIIZZFJJJ)I");
    }();
    return renderFrameMethodId;
}

extern "C"
{
JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setupEmulator(JNIEnv* env, jobject thiz, jobject emulatorConfiguration, jobject cameraManager, jobject screenshotBuffer)
{
    // Before anything logs from the emulator, render or audio threads
    DebugLog::startLogQueue();

    MelonDSAndroid::EmulatorConfiguration finalEmulatorConfiguration = MelonDSAndroidConfiguration::buildEmulatorConfiguration(env, emulatorConfiguration);
    EmulatorThread::setPacingSettings(finalEmulatorConfiguration.fastForwardSpeedMultiplier, finalEmulatorConfiguration.framePacingVsync,
            finalEmulatorConfiguration.framePacingBuffer);

    globalCameraManager = env->NewGlobalRef(cameraManager);

    auto androidEventMessenger = std::make_shared<AndroidMelonEventMessenger>();
    androidCameraHandler = new MelonDSAndroidCameraHandler(jniEnvHandler, globalCameraManager);
    u32* screenshotBufferPointer = (u32*) env->GetDirectBufferAddress(screenshotBuffer);

    MelonDSAndroid::setup(std::move(finalEmulatorConfiguration), androidCameraHandler, std::move(androidEventMessenger), screenshotBufferPointer, 0);
    // After setup(), which sets the internal files dir it reads; called in every build so this function matches the profile (perf/PgoDump.h)
    PgoDump::onSetup(env, emulatorConfiguration);
    EmulatorThread::clearPause();
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_setupGbaEmulatorInternal(JNIEnv* env, jobject thiz, jobject emulatorConfiguration, jstring romPath, jstring savePath, jobject screenshotBuffer)
{
    DebugLog::startLogQueue();

    MelonDSAndroid::EmulatorConfiguration finalEmulatorConfiguration = MelonDSAndroidConfiguration::buildEmulatorConfiguration(env, emulatorConfiguration);
    EmulatorThread::setPacingSettings(finalEmulatorConfiguration.fastForwardSpeedMultiplier, finalEmulatorConfiguration.framePacingVsync,
            finalEmulatorConfiguration.framePacingBuffer);

    const char* rom = env->GetStringUTFChars(romPath, nullptr);
    const char* save = env->GetStringUTFChars(savePath, nullptr);
    u32* screenshotBufferPointer = (u32*) env->GetDirectBufferAddress(screenshotBuffer);
    auto androidEventMessenger = std::make_shared<AndroidMelonEventMessenger>();
    bool isLoaded = MelonDSAndroid::setupGba(std::move(finalEmulatorConfiguration), std::move(androidEventMessenger), rom, save, screenshotBufferPointer);
    env->ReleaseStringUTFChars(romPath, rom);
    env->ReleaseStringUTFChars(savePath, save);

    EmulatorThread::clearPause();
    return isLoaded;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setupCheats(JNIEnv* env, jobject thiz, jobjectArray cheats)
{
    jsize cheatCount = env->GetArrayLength(cheats);
    if (cheatCount < 1) {
        MelonDSAndroid::setCodeList(std::list<MelonDSAndroid::Cheat>());
        return;
    }

    jclass cheatClass = env->GetObjectClass(env->GetObjectArrayElement(cheats, 0));
    jfieldID codeField = env->GetFieldID(cheatClass, "code", "Ljava/lang/String;");

    std::list<MelonDSAndroid::Cheat> internalCheats;

    for (int i = 0; i < cheatCount; ++i) {
        jobject cheat = env->GetObjectArrayElement(cheats, i);
        jstring code = (jstring) env->GetObjectField(cheat, codeField);
        const char* codeStringPtr = env->GetStringUTFChars(code, JNI_FALSE);
        std::string codeString = codeStringPtr;
        // Each part is 8 hex digits and a space, and the last part has no space, so this counts the parts
        size_t codeLength = (codeString.size() + 1) / 9;

        bool isBad = false;
        std::size_t start = 0;
        std::size_t end = 0;

        MelonDSAndroid::Cheat internalCheat;
        internalCheat.code.reserve(codeLength);

        // Split code string into sections separated by a space
        while ((end = codeString.find(' ', start)) != std::string::npos) {
            if (end != start) {
                char* endPointer;
                std::string sectionString = codeString.substr(start, end - start);
                // Each code section must be 4 bytes (8 hex characters)
                if (sectionString.size() != 8) {
                    isBad = true;
                    break;
                }

                unsigned long section = strtoul(sectionString.c_str(), &endPointer, 16);
                if (*endPointer == 0) {
                    internalCheat.code.push_back((u32) section);
                } else {
                    isBad = true;
                    break;
                }
            }
            start = end + 1;
        }

        if (!isBad && end != start) {
            char* endPointer;
            std::string sectionString = codeString.substr(start, end - start);
            if (sectionString.size() != 8) {
                isBad = true;
            } else {
                unsigned long section = strtoul(sectionString.c_str(), &endPointer, 16);
                internalCheat.code.push_back((u32) section);
            }
        }

        env->ReleaseStringUTFChars(code, codeStringPtr);

        if (isBad) {
            continue;
        }

        internalCheats.push_back(internalCheat);
    }

    MelonDSAndroid::setCodeList(internalCheats);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setupAchievements(JNIEnv* env, jobject thiz, jobjectArray achievements, jobjectArray leaderboards, jstring richPresenceScript)
{
    std::list<MelonDSAndroid::RetroAchievements::RAAchievement> internalAchievements;
    std::list<MelonDSAndroid::RetroAchievements::RALeaderboard> internalLeaderboards;
    mapAchievementsFromJava(env, achievements, internalAchievements);
    mapLeaderboardsFromJava(env, leaderboards, internalLeaderboards);

    std::optional<std::string> richPresence = std::nullopt;

    if (richPresenceScript != nullptr)
    {
        jboolean isStringCopy;
        const char* richPresenceString = env->GetStringUTFChars(richPresenceScript, &isStringCopy);
        richPresence = richPresenceString;

        if (isStringCopy)
            env->ReleaseStringUTFChars(richPresenceScript, richPresenceString);
    }

    MelonDSAndroid::setupAchievements(internalAchievements, internalLeaderboards, richPresence);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_unloadRetroAchievementsData(JNIEnv* env, jobject thiz)
{
    MelonDSAndroid::unloadRetroAchievementsData();
}

JNIEXPORT jstring JNICALL
Java_me_magnum_melonds_MelonEmulator_getRichPresenceStatus(JNIEnv* env, jobject thiz)
{
    std::string richPresenceString = MelonDSAndroid::getRichPresenceStatus();
    if (richPresenceString.empty())
        return nullptr;
    else
        return env->NewStringUTF(richPresenceString.c_str());
}

JNIEXPORT jobjectArray JNICALL
Java_me_magnum_melonds_MelonEmulator_getRuntimeAchievements(JNIEnv* env, jobject thiz)
{
    jclass simpleRuntimeAchievementClass = env->FindClass("me/magnum/melonds/domain/model/retroachievements/RASimpleRuntimeAchievement");
    jmethodID simpleRuntimeAchievementConstructor = env->GetMethodID(simpleRuntimeAchievementClass, "<init>", "(JII)V");

    auto runtimeAchievements = MelonDSAndroid::getRuntimeAchievements();

    jobjectArray achievements = env->NewObjectArray(runtimeAchievements.size(), simpleRuntimeAchievementClass, nullptr);

    int index = 0;
    for (const auto &item: runtimeAchievements)
    {
        jobject simpleRuntimeAchievement = env->NewObject(simpleRuntimeAchievementClass, simpleRuntimeAchievementConstructor, item.id, (jint) item.value, (jint) item.target);
        env->SetObjectArrayElement(achievements, index++, simpleRuntimeAchievement);
    }

    return achievements;
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_loadRomInternal(JNIEnv* env, jobject thiz, jstring romPath, jstring sramPath, jint gbaSlotType, jstring gbaRomPath, jstring gbaSramPath)
{
    jboolean isCopy = JNI_FALSE;
    const char* rom = romPath == nullptr ? nullptr : env->GetStringUTFChars(romPath, &isCopy);
    const char* sram = sramPath == nullptr ? nullptr : env->GetStringUTFChars(sramPath, &isCopy);
    const char* gbaRom = gbaRomPath == nullptr ? nullptr : env->GetStringUTFChars(gbaRomPath, &isCopy);
    const char* gbaSram = gbaSramPath == nullptr ? nullptr : env->GetStringUTFChars(gbaSramPath, &isCopy);

    MelonDSAndroid::RomGbaSlotConfig* gbaSlotConfig = buildGbaSlotConfig((GbaSlotType) gbaSlotType, gbaRom, gbaSram);
    int result = MelonDSAndroid::loadRom(rom, sram, gbaSlotConfig);
    delete gbaSlotConfig;

    if (isCopy == JNI_TRUE) {
        if (romPath) env->ReleaseStringUTFChars(romPath, rom);
        if (sramPath) env->ReleaseStringUTFChars(sramPath, sram);
        if (gbaRomPath) env->ReleaseStringUTFChars(gbaRomPath, gbaRom);
        if (gbaSramPath) env->ReleaseStringUTFChars(gbaSramPath, gbaSram);
    }

    return result;
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_bootFirmwareInternal(JNIEnv* env, jobject thiz) {
    return MelonDSAndroid::bootFirmware();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_startEmulation(JNIEnv* env, jobject thiz)
{
    EmulatorThread::start();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_onDisplayVsync(JNIEnv* env, jobject thiz, jlong vsyncTimeNs)
{
    EmulatorThread::onDisplayVsync((int64_t) vsyncTimeNs);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_presentFrame(JNIEnv* env, jobject thiz, jlong deadlineNs, jlong vsyncTimeNs, jfloatArray depthCamera, jobject renderFrameCallback)
{
    jmethodID renderFrameMethodId = getRenderFrameMethodId(env);

    std::optional<std::chrono::time_point<std::chrono::steady_clock>> deadlineTime;
    if (deadlineNs > 0)
    {
        std::chrono::nanoseconds deadline(deadlineNs);
        deadlineTime = std::make_optional(std::chrono::time_point<std::chrono::steady_clock>(deadline));
    }
    else
    {
        deadlineTime = std::nullopt;
    }

    int64_t dueToleranceNs = EmulatorThread::getRefreshPeriodNs() / PRESENT_DUE_TOLERANCE_REFRESH_DENOMINATOR;
    int64_t emulatingFrameDueNs = EmulatorThread::getUpcomingFrameDueNs();
    // Keeps the instance (and so the frame, its texture and its fences) from being destroyed by another thread until the frame is presented
    std::lock_guard presentationLock(MelonDSAndroid::presentationMutex);
    Frame* presentationFrame = MelonDSAndroid::getPresentationFrame(deadlineTime, (int64_t) vsyncTimeNs, dueToleranceNs, emulatingFrameDueNs);
    EGLDisplay currentDisplay = eglGetCurrentDisplay();

    if (presentationFrame != nullptr)
    {
        EGLContext currentContext = eglGetCurrentContext();
        bool isWaitQueued = false;
        if (presentationFrame->renderFence != waitedRenderFence || presentationFrame->sequence != waitedFrameSequence || currentContext != waitedContext)
        {
            isWaitQueued = eglWaitSyncKHR(currentDisplay, presentationFrame->renderFence, 0) == EGL_TRUE;
            // A failed wait (no current context yet) is tried again on the next present of the frame
            waitedRenderFence = isWaitQueued ? presentationFrame->renderFence : EGL_NO_SYNC_KHR;
            waitedFrameSequence = presentationFrame->sequence;
            waitedContext = currentContext;
        }
        // Bit 0: the top screen has Lua drawings, bit 1: the bottom screen has
        jint overlayScreens = (presentationFrame->overlayRows[0].isEmpty() ? 0 : 1) | (presentationFrame->overlayRows[1].isEmpty() ? 0 : 2);
        // Only a depth the compositor wrote this frame, since the texture outlives a switch to a draw that doesn't
        jint depthTexture = presentationFrame->hasDepth ? (jint) presentationFrame->depthTexture : 0;
        // The camera is written whenever there is depth, valid or not, because depth of field needs the projection either way.
        bool hasDepthCamera = depthTexture != 0 && depthCamera != nullptr && env->GetArrayLength(depthCamera) >= DEPTH_CAMERA_SIZE;
        jboolean depthCameraValid = hasDepthCamera && presentationFrame->depthCameraValid;
        jfloat depthFocus = depthTexture != 0 ? presentationFrame->depthFocus : NO_DEPTH_FOCUS;
        if (hasDepthCamera)
        {
            env->SetFloatArrayRegion(depthCamera, DEPTH_CAMERA_PROJECTION, 16, presentationFrame->depthProjection.data());
            env->SetFloatArrayRegion(depthCamera, DEPTH_CAMERA_VIEWPORT, 4, presentationFrame->depthViewport.data());
        }
        // GPU::Comp1x: the screens at 1x in the texture (Frame::halvesAt1x); the callback says whether every surface can draw such a frame
        jint renderResult = env->CallIntMethod(renderFrameCallback, renderFrameMethodId, true, (jint) presentationFrame->frameTexture, (jint) presentationFrame->width, (jint) presentationFrame->height, (jint) presentationFrame->topScreenWidth, (jint) presentationFrame->topScreenMargin, (jint) presentationFrame->oneScreenHeight, (jint) presentationFrame->viewOffsetX, (jint) presentationFrame->viewOffsetY, (jint) presentationFrame->topScreenGuard.left, (jint) presentationFrame->topScreenGuard.right, (jint) presentationFrame->topScreenGuard.top, (jint) presentationFrame->topScreenGuard.bottom, (jint) presentationFrame->overlayTexture, overlayScreens, (jint) presentationFrame->halvesAt1x, (jint) presentationFrame->drawnHalves, (jint) presentationFrame->scaleAt1x, (jint) presentationFrame->halfScaleAt1x, (jint) presentationFrame->topWingLines, depthTexture, (jboolean) presentationFrame->isDepthPending, depthCameraValid, depthFocus, (jlong) presentationFrame->sequence, (jlong) presentationFrame->pictureIds[0], (jlong) presentationFrame->pictureIds[1]);
        MelonDSAndroid::setHalvesAt1xSupported((renderResult & RENDER_RESULT_HALVES_AT_1X) != 0);
        // With every surface skipped nothing read the frame texture, so the fence after its last draw still marks the end of the reads
        if ((renderResult & RENDER_RESULT_ALL_SKIPPED) == 0)
        {
            if (presentationFrame->presentFence)
                eglDestroySyncKHR(currentDisplay, presentationFrame->presentFence);
            presentationFrame->presentFence = eglCreateSyncKHR(currentDisplay, EGL_SYNC_FENCE_KHR, nullptr);
        }
        else if (isWaitQueued)
        {
            // No swap sends the new frame's fence wait, and a still picture would pile up one a frame
            glFlush();
        }
    }
    else
    {
        jint renderResult = env->CallIntMethod(renderFrameCallback, renderFrameMethodId, false, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 1, 1, 0, 0, JNI_FALSE, JNI_FALSE, (jfloat) NO_DEPTH_FOCUS, (jlong) 0, (jlong) 0, (jlong) 0);
        MelonDSAndroid::setHalvesAt1xSupported((renderResult & RENDER_RESULT_HALVES_AT_1X) != 0);
    }
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_isPresentIdle(JNIEnv* env, jobject thiz, jlong presentedFrameSequence)
{
    // Parked first: a parked emulator thread pushes no frame until a resume, so the newest frame stays the newest
    if (!EmulatorThread::isParked())
        return JNI_FALSE;

    return presentedFrameSequence != 0 && MelonDSAndroid::getNewestFrameSequence() == (uint64_t) presentedFrameSequence;
}

JNIEXPORT jfloat JNICALL
Java_me_magnum_melonds_MelonEmulator_getFPS(JNIEnv* env, jobject thiz)
{
    return EmulatorThread::getFps();
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_getShownShaderBuild(JNIEnv* env, jobject thiz)
{
    return melonDS::Platform::GetShownShaderBuild();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setDebugLogEnabled(JNIEnv* env, jobject thiz, jboolean enabled)
{
    DebugLog::setEnabled(enabled);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setDebugSwitches(JNIEnv* env, jobject thiz, jstring switches)
{
#ifdef MELONADE_DEBUG_TOOLS
    // the app's Debug switches setting, already split into "name=value" lines (DebugSwitches.kt)
    std::string text;
    if (switches != nullptr)
    {
        const char* chars = env->GetStringUTFChars(switches, nullptr);
        if (chars != nullptr)
        {
            text = chars;
            env->ReleaseStringUTFChars(switches, chars);
        }
    }
    DebugProperties::setOverrides(text);
#endif
}


JNIEXPORT jstring JNICALL
Java_me_magnum_melonds_MelonEmulator_getActiveDebugSwitches(JNIEnv* env, jobject thiz)
{
#ifdef MELONADE_DEBUG_TOOLS
    return env->NewStringUTF(DebugProperties::describeActive().c_str());
#else
    return env->NewStringUTF("");
#endif
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_getPerformanceEmulationStateFlags(JNIEnv* env, jobject thiz)
{
    jint flags = 0;
    if (EmulatorThread::isPaused())
        flags |= PERF_STATE_FLAG_PAUSED;
    if (MelonDSAndroid::isSleeping())
        flags |= PERF_STATE_FLAG_DS_SLEEP;
    if (EmulatorThread::isFastForwarding())
        flags |= PERF_STATE_FLAG_FAST_FORWARD;
    return flags;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_pauseEmulation(JNIEnv* env, jobject thiz)
{
    EmulatorThread::pause(true);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_resumeEmulation(JNIEnv* env, jobject thiz)
{
    EmulatorThread::resume();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_resetEmulation(JNIEnv* env, jobject thiz) {
    bool wasPaused = false;
    if (!EmulatorThread::pauseAndWait(wasPaused, true))
        return;

    MelonDSAndroid::reset();
    // A reset always resumes
    Java_me_magnum_melonds_MelonEmulator_resumeEmulation(env, thiz);
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_saveStateInternal(JNIEnv* env, jobject thiz, jstring path)
{
    bool wasPaused = false;
    if (!EmulatorThread::pauseAndWait(wasPaused, false))
        return JNI_FALSE;

    const char* saveStatePath = env->GetStringUTFChars(path, nullptr);
    bool result = MelonDSAndroid::saveState(saveStatePath);
    env->ReleaseStringUTFChars(path, saveStatePath);

    if (!wasPaused)
        Java_me_magnum_melonds_MelonEmulator_resumeEmulation(env, thiz);
    else
        // The save parked the thread at once, so the wait of a pause for the game's save starts again
        EmulatorThread::pause(true);

    return result;
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_loadStateInternal(JNIEnv* env, jobject thiz, jstring path)
{
    bool wasPaused = false;
    if (!EmulatorThread::pauseAndWait(wasPaused, true))
        return JNI_FALSE;

    const char* saveStatePath = env->GetStringUTFChars(path, nullptr);
    bool result = MelonDSAndroid::loadState(saveStatePath);
    env->ReleaseStringUTFChars(path, saveStatePath);

    if (!wasPaused)
        Java_me_magnum_melonds_MelonEmulator_resumeEmulation(env, thiz);

    return result;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setupGbaCheats(JNIEnv* env, jobject thiz, jobjectArray codes, jint romCrc32)
{
    jsize codeCount = env->GetArrayLength(codes);
    std::vector<std::string> internalCodes;
    internalCodes.reserve(codeCount);
    for (jsize i = 0; i < codeCount; i++) {
        auto code = (jstring) env->GetObjectArrayElement(codes, i);
        const char* codeChars = code ? env->GetStringUTFChars(code, nullptr) : nullptr;
        // An empty code is one the core counts as not read
        internalCodes.emplace_back(codeChars ? codeChars : "");
        if (codeChars)
            env->ReleaseStringUTFChars(code, codeChars);
        env->DeleteLocalRef(code);
    }

    // The emulator thread applies the list before its next frame, so this call neither pauses it nor waits for it
    MelonDSAndroid::setGbaCheats(std::move(internalCodes), (u32) romCrc32);
}

JNIEXPORT jlong JNICALL
Java_me_magnum_melonds_MelonEmulator_getGbaRomCrc32Internal(JNIEnv* env, jobject thiz)
{
    std::optional<u32> crc = MelonDSAndroid::getGbaRomCrc32();
    return crc ? (jlong) *crc : -1;
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_loadRewindState(JNIEnv* env, jobject thiz, jobject rewindSaveState) {
    bool result = false;

    // Not loaded, and false, while the emulation is stopping or was resumed before the thread parked
    bool wasPaused = false;
    if (EmulatorThread::pauseAndWait(wasPaused, true)) {
        jclass rewindSaveStateClass = env->FindClass("me/magnum/melonds/domain/model/rewind/RewindSaveState");
        jfieldID bufferField = env->GetFieldID(rewindSaveStateClass, "buffer", "Ljava/nio/ByteBuffer;");
        jfieldID bufferContentSizeField = env->GetFieldID(rewindSaveStateClass, "bufferContentSize", "J");
        jfieldID screenshotBufferField = env->GetFieldID(rewindSaveStateClass, "screenshotBuffer", "Ljava/nio/ByteBuffer;");
        jfieldID frameField = env->GetFieldID(rewindSaveStateClass, "frame", "I");
        jobject buffer = env->GetObjectField(rewindSaveState, bufferField);
        jlong bufferContentSize = env->GetLongField(rewindSaveState, bufferContentSizeField);
        jobject screenshotBuffer = env->GetObjectField(rewindSaveState, screenshotBufferField);
        jint frame = (int) env->GetIntField(rewindSaveState, frameField);

        melonDS::RewindSaveState state = melonDS::RewindSaveState {
            .buffer = (u8*) env->GetDirectBufferAddress(buffer),
            .bufferSize = (u32) env->GetDirectBufferCapacity(buffer),
            .bufferContentSize = (u32) bufferContentSize,
            .screenshot = (u8*) env->GetDirectBufferAddress(screenshotBuffer),
            .screenshotSize = (u32) env->GetDirectBufferCapacity(screenshotBuffer),
            .frame = frame
        };

        result = MelonDSAndroid::loadRewindState(state);

        // Resume emulation if it was running
        if (!wasPaused) {
            Java_me_magnum_melonds_MelonEmulator_resumeEmulation(env, thiz);
        }
    }

    return result;
}

JNIEXPORT jobject JNICALL
Java_me_magnum_melonds_MelonEmulator_getRewindWindow(JNIEnv* env, jobject thiz) {
    // Wait for the emulator thread to park after its frame and the last capture screenshot, until resume or stop.
    EmulatorThread::waitForPark();

    auto currentRewindWindow = MelonDSAndroid::getRewindWindow();

    jclass rewindSaveStateClass = env->FindClass("me/magnum/melonds/domain/model/rewind/RewindSaveState");
    jmethodID rewindSaveStateConstructor = env->GetMethodID(rewindSaveStateClass, "<init>", "(Ljava/nio/ByteBuffer;JLjava/nio/ByteBuffer;III)V");

    jclass listClass = env->FindClass("java/util/ArrayList");
    jmethodID listConstructor = env->GetMethodID(listClass, "<init>", "()V");
    jmethodID listAddMethod = env->GetMethodID(listClass, "add", "(ILjava/lang/Object;)V");
    jobject rewindStateList = env->NewObject(listClass, listConstructor);

    int index = 0;
    for (auto state : currentRewindWindow.rewindStates) {
        jobject stateBuffer = env->NewDirectByteBuffer(state.buffer, state.bufferSize);
        jobject stateScreenshot = env->NewDirectByteBuffer(state.screenshot, state.screenshotSize);
        jobject rewindSaveState = env->NewObject(rewindSaveStateClass, rewindSaveStateConstructor, stateBuffer, (jlong) state.bufferContentSize, stateScreenshot, state.frame,
            currentRewindWindow.screenshotWidth, currentRewindWindow.screenshotHeight);
        env->CallVoidMethod(rewindStateList, listAddMethod, index++, rewindSaveState);
    }

    jclass rewindWindowClass = env->FindClass("me/magnum/melonds/domain/model/rewind/RewindWindow");
    jmethodID rewindWindowConstructor = env->GetMethodID(rewindWindowClass, "<init>", "(ILjava/util/ArrayList;)V");
    jobject rewindWindow = env->NewObject(rewindWindowClass, rewindWindowConstructor, currentRewindWindow.currentFrame, rewindStateList);
    return rewindWindow;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_closeMultiplayerSession(JNIEnv* env, jobject thiz)
{
    MelonDSAndroid::closeMultiplayerSession();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_stopEmulation(JNIEnv* env, jobject thiz)
{
    EmulatorThread::stopAndJoin();

    MelonDSAndroid::cleanup();
    // After the emulator thread has ended; empty unless this is a PGO generate build.
    PgoDump::onStop();

    env->DeleteGlobalRef(globalCameraManager);

    globalCameraManager = nullptr;

    delete androidCameraHandler;
    // A GBA run makes none, so a later stop must not delete this one again
    androidCameraHandler = nullptr;

    // The session's last lines go out before the activity finishes
    LogQueue::flush();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_onScreenTouch(JNIEnv* env, jobject thiz, jint x, jint y)
{
    MelonDSAndroid::touchScreen(x, y);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_onScreenRelease(JNIEnv* env, jobject thiz)
{
    MelonDSAndroid::releaseScreen();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_onKeyPress(JNIEnv* env, jobject thiz, jint key)
{
    MelonDSAndroid::pressKey(key);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_onKeyRelease(JNIEnv* env, jobject thiz, jint key)
{
    MelonDSAndroid::releaseKey(key);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_updateMotionData(JNIEnv* env, jobject thiz, jfloat ax, jfloat ay, jfloat az, jfloat rx, jfloat ry, jfloat rz)
{
    MelonDSAndroid::updateMotionData(ax, ay, az, rx, ry, rz);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setWideView(JNIEnv* env, jobject thiz, jint width, jint margin)
{
    MelonDSAndroid::setWideView(width, margin);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setLookBand(JNIEnv* env, jobject thiz, jint left, jint right, jint top, jint bottom)
{
    MelonDSAndroid::setLookBand(left, right, top, bottom);
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_getLookLimits(JNIEnv* env, jobject thiz)
{
    return MelonDSAndroid::getLookLimits();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setGbaWideView(JNIEnv* env, jobject thiz, jboolean enabled, jint sideMargin, jint rowMargin, jint offsetX, jint offsetY)
{
    MelonDSAndroid::setGbaWideView(enabled, sideMargin, rowMargin, offsetX, offsetY);
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_isExpandKnown(JNIEnv* env, jobject thiz, jint romCrc32)
{
    return MelonDSAndroid::GbaWideView::isKnown((u32) romCrc32);
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_hasGbaCompanion(JNIEnv* env, jobject thiz)
{
    return MelonDSAndroid::getGbaCompanion() != nullptr;
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_askGbaCompanion(JNIEnv* env, jobject thiz, jintArray status)
{
    auto companion = MelonDSAndroid::getGbaCompanion();
    if (!companion)
        return JNI_FALSE;

    auto latest = companion->ask();
    // The order of GbaCompanionSource.kt, whose last values are the folder's chips, each with its code from bit 8 on
    const jint values[] = { latest.mapId, latest.mapWidth, latest.mapHeight, latest.placeX, latest.placeY, latest.hp, latest.maxHp, (jint) latest.zenny, (jint) latest.usedSlots, latest.isInBattle };
    std::array<jint, MelonDSAndroid::BattleNetworkCompanion::FOLDER_CHIPS> folder;
    std::transform(latest.folder.begin(), latest.folder.end(), folder.begin(), [](auto chip) { return chip.id | chip.code << 8; });
    if (env->GetArrayLength(status) != (jsize) (std::size(values) + folder.size()))
        return JNI_FALSE;
    env->SetIntArrayRegion(status, 0, std::size(values), values);
    env->SetIntArrayRegion(status, std::size(values), folder.size(), folder.data());
    return JNI_TRUE;
}

JNIEXPORT jobjectArray JNICALL
Java_me_magnum_melonds_MelonEmulator_loadGbaCompanionChip(JNIEnv* env, jobject thiz, jint id, jintArray icon, jintArray picture)
{
    using MelonDSAndroid::BattleNetworkChips;
    auto companion = MelonDSAndroid::getGbaCompanion();
    const BattleNetworkChips::Chip* chip = companion ? companion->getChips().getChip(id) : nullptr;
    std::array<u32, BattleNetworkChips::ICON_WIDTH * BattleNetworkChips::ICON_HEIGHT> iconPixels;
    std::array<u32, BattleNetworkChips::PICTURE_WIDTH * BattleNetworkChips::PICTURE_HEIGHT> picturePixels;
    if (!chip || env->GetArrayLength(icon) != (jsize) iconPixels.size() || env->GetArrayLength(picture) != (jsize) picturePixels.size())
        return nullptr;

    companion->getChips().drawIcon(*chip, iconPixels.data());
    BattleNetworkChips::drawPicture(*chip, picturePixels.data());
    env->SetIntArrayRegion(icon, 0, iconPixels.size(), reinterpret_cast<const jint*>(iconPixels.data()));
    env->SetIntArrayRegion(picture, 0, picturePixels.size(), reinterpret_cast<const jint*>(picturePixels.data()));
    const std::string texts[] = { chip->name, chip->description, chip->damage ? std::to_string(chip->damage) : "" };
    jclass stringClass = env->FindClass("java/lang/String");
    jobjectArray result = stringClass ? env->NewObjectArray(std::size(texts), stringClass, nullptr) : nullptr;
    for (jsize i = 0; result && i < (jsize) std::size(texts); i++)
    {
        jstring text = env->NewStringUTF(texts[i].c_str());
        // Out of memory, which Kotlin gets as an exception
        if (!text)
            return nullptr;
        env->SetObjectArrayElement(result, i, text);
    }
    return result;
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_drawGbaCompanionMap(JNIEnv* env, jobject thiz, jint mapId, jintArray pixels)
{
    auto companion = MelonDSAndroid::getGbaCompanion();
    if (!companion)
        return JNI_FALSE;

    // Not a critical array, as the drawing takes long enough to hold up a garbage collection
    jint* target = env->GetIntArrayElements(pixels, nullptr);
    if (!target)
        return JNI_FALSE;
    bool isDrawn = companion->drawMap(mapId, reinterpret_cast<u32*>(target), (size_t) env->GetArrayLength(pixels));
    env->ReleaseIntArrayElements(pixels, target, isDrawn ? 0 : JNI_ABORT);
    return isDrawn;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setOutputScaleNeed(JNIEnv* env, jobject thiz, jint need)
{
    MelonDSAndroid::setOutputScaleNeed(need);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setOutputDeband(JNIEnv* env, jobject thiz, jboolean deband)
{
    MelonDSAndroid::setOutputDeband(deband);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setShownScreens(JNIEnv* env, jobject thiz, jint mask)
{
    MelonDSAndroid::setShownScreens(mask);
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_MelonEmulator_takeScreenshot(JNIEnv* env, jobject thiz, jintArray size)
{
    int width = 0;
    int height = 0;
    if (!MelonDSAndroid::takeScreenshot(width, height))
        return JNI_FALSE;

    if (size == nullptr || env->GetArrayLength(size) < 2)
        return JNI_FALSE;
    jint sizeValues[2] = { width, height };
    env->SetIntArrayRegion(size, 0, 2, sizeValues);
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setFastForwardEnabled(JNIEnv* env, jobject thiz, jboolean enabled)
{
    EmulatorThread::setFastForward(enabled);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setMicrophoneEnabled(JNIEnv* env, jobject thiz, jboolean enabled)
{
    if (enabled)
        MelonDSAndroid::userEnableMic();
    else
        MelonDSAndroid::userDisableMic();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_updateEmulatorConfiguration(JNIEnv* env, jobject thiz, jobject emulatorConfiguration)
{
    MelonDSAndroid::EmulatorConfiguration newConfiguration = MelonDSAndroidConfiguration::buildEmulatorConfiguration(env, emulatorConfiguration);

    float speedMultiplier = newConfiguration.fastForwardSpeedMultiplier;
    EmulatorThread::setPacingSettings(speedMultiplier, newConfiguration.framePacingVsync, newConfiguration.framePacingBuffer);

    MelonDSAndroid::updateEmulatorConfiguration(std::make_unique<MelonDSAndroid::EmulatorConfiguration>(std::move(newConfiguration)));

    EmulatorThread::reapplyFastForward(speedMultiplier);
}
}

MelonDSAndroid::RomGbaSlotConfig* buildGbaSlotConfig(GbaSlotType slotType, const char* romPath, const char* savePath)
{
    if (slotType == GbaSlotType::GBA_ROM && romPath != nullptr)
    {
        MelonDSAndroid::RomGbaSlotConfigGbaRom* gbaSlotConfigGbaRom = new MelonDSAndroid::RomGbaSlotConfigGbaRom {
            .romPath = std::string(romPath),
            .savePath = savePath ? std::string(savePath) : "",
        };
        return (MelonDSAndroid::RomGbaSlotConfig*) gbaSlotConfigGbaRom;
    }
    else if (slotType == GbaSlotType::RUMBLE_PAK)
    {
        return (MelonDSAndroid::RomGbaSlotConfig*) new MelonDSAndroid::RomGbaSlotRumblePak;
    }
    else if (slotType == GbaSlotType::MEMORY_EXPANSION)
    {
        return (MelonDSAndroid::RomGbaSlotConfig*) new MelonDSAndroid::RomGbaSlotConfigMemoryExpansion;
    }
    else if (slotType == GbaSlotType::MOTION_PAK_HOMEBREW)
    {
        return (MelonDSAndroid::RomGbaSlotConfig*) new MelonDSAndroid::RomGbaSlotMotionPakHomebrew;
    }
    else if (slotType == GbaSlotType::MOTION_PAK_RETAIL)
    {
        return (MelonDSAndroid::RomGbaSlotConfig*) new MelonDSAndroid::RomGbaSlotMotionPakRetail;
    }
    else
    {
        return (MelonDSAndroid::RomGbaSlotConfig*) new MelonDSAndroid::RomGbaSlotConfigNone;
    }
}
