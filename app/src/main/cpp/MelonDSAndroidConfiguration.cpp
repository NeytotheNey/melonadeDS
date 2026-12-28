#include <jni.h>
#include <algorithm>
#include "MelonDSAndroidConfiguration.h"
#include "renderer/Renderer.h"

// VideoRenderer.SPORKGL's value: the compute renderer with sporkGL set, so Compute paths keep working.
static constexpr jint VIDEO_RENDERER_SPORKGL = 3;

// Reads a Java string as UTF-16, so no conversion can fail, and returns how many code units it put in `text`
static size_t readFirmwareText(JNIEnv* env, jstring string, char16_t* text, size_t maxLength)
{
    if (string == nullptr)
        return 0;

    size_t length = std::min((size_t) env->GetStringLength(string), maxLength);
    env->GetStringRegion(string, 0, (jsize) length, reinterpret_cast<jchar*>(text));
    return MelonDSAndroid::cleanFirmwareText(text, length, maxLength);
}

MelonDSAndroid::EmulatorConfiguration MelonDSAndroidConfiguration::buildEmulatorConfiguration(JNIEnv* env, jobject emulatorConfiguration) {
    jclass emulatorConfigurationClass = env->GetObjectClass(emulatorConfiguration);
    jclass uriClass = env->FindClass("android/net/Uri");
    jclass consoleTypeEnumClass = env->FindClass("me/magnum/melonds/domain/model/ConsoleType");
    jclass audioBitrateEnumClass = env->FindClass("me/magnum/melonds/domain/model/AudioBitrate");
    jclass audioInterpolationEnumClass = env->FindClass("me/magnum/melonds/domain/model/AudioInterpolation");
    jclass audioLatencyEnumClass = env->FindClass("me/magnum/melonds/domain/model/AudioLatency");
    jclass micSourceEnumClass = env->FindClass("me/magnum/melonds/domain/model/MicSource");
    jclass videoRendererEnumClass = env->FindClass("me/magnum/melonds/domain/model/VideoRenderer");
    jclass renderConfigurationClass = env->FindClass("me/magnum/melonds/domain/model/RendererConfiguration");

    jmethodID uriToStringMethod = env->GetMethodID(uriClass, "toString", "()Ljava/lang/String;");

    jobject firmwareConfigurationObject = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "firmwareConfiguration", "Lme/magnum/melonds/domain/model/FirmwareConfiguration;"));
    jobject rendererConfigurationObject = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "rendererConfiguration", "Lme/magnum/melonds/domain/model/RendererConfiguration;"));
    jboolean useCustomBios = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "useCustomBios", "Z"));
    jboolean showBootScreen = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "showBootScreen", "Z"));
    jobject dsBios7Uri = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "dsBios7Uri", "Landroid/net/Uri;"));
    jobject dsBios9Uri = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "dsBios9Uri", "Landroid/net/Uri;"));
    jobject dsFirmwareUri = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "dsFirmwareUri", "Landroid/net/Uri;"));
    jobject dsiBios7Uri = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "dsiBios7Uri", "Landroid/net/Uri;"));
    jobject dsiBios9Uri = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "dsiBios9Uri", "Landroid/net/Uri;"));
    jobject dsiFirmwareUri = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "dsiFirmwareUri", "Landroid/net/Uri;"));
    jobject dsiNandUri = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "dsiNandUri", "Landroid/net/Uri;"));
    jstring internalFilesDir = (jstring) env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "internalDirectory", "Ljava/lang/String;"));
    jstring cacheDirString = (jstring) env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "cacheDirectory", "Ljava/lang/String;"));
    jfloat fastForwardMaxSpeed = env->GetFloatField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "fastForwardSpeedMultiplier", "F"));
    jint adaptive3DMode = env->GetIntField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "adaptive3DMode", "I"));
    jboolean dynamicRes = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "dynamicResEnabled", "Z"));
    jboolean framePacingVsync = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "framePacingVsyncEnabled", "Z"));
    jboolean framePacingBuffer = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "framePacingBufferEnabled", "Z"));
    jboolean framePacingSmooth30Fps = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "framePacingSmooth30FpsEnabled", "Z"));
    jboolean enableRewind = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "rewindEnabled", "Z"));
    jint rewindPeriodSeconds = env->GetIntField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "rewindPeriodSeconds", "I"));
    jint rewindWindowSeconds = env->GetIntField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "rewindWindowSeconds", "I"));
    jboolean useJit = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "useJit", "Z"));
    jboolean syncRtcToDevice = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "syncRtcToDevice", "Z"));
    jboolean luaDrawingsInScreenshots = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "luaDrawingsInScreenshots", "Z"));
    jint wideViewWidth = env->GetIntField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "wideViewWidth", "I"));
    jint wideViewMargin = env->GetIntField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "wideViewMargin", "I"));
    jobject consoleTypeEnum = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "consoleType", "Lme/magnum/melonds/domain/model/ConsoleType;"));
    jint consoleType = env->GetIntField(consoleTypeEnum, env->GetFieldID(consoleTypeEnumClass, "consoleType", "I"));
    jboolean doubleArm9Clock = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "doubleArm9Clock", "Z"));
    jboolean soundEnabled = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "soundEnabled", "Z"));
    jboolean muteFastForwardAudio = env->GetBooleanField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "muteFastForwardAudio", "Z"));
    jint volume = env->GetIntField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "volume", "I"));
    jobject audioInterpolationEnum = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "audioInterpolation", "Lme/magnum/melonds/domain/model/AudioInterpolation;"));
    jint audioInterpolation = env->GetIntField(audioInterpolationEnum, env->GetFieldID(audioInterpolationEnumClass, "interpolationValue", "I"));
    jobject audioBitrateEnum = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "audioBitrate", "Lme/magnum/melonds/domain/model/AudioBitrate;"));
    jint audioBitrate = env->GetIntField(audioBitrateEnum, env->GetFieldID(audioBitrateEnumClass, "bitrateValue", "I"));
    jobject audioLatencyEnum = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "audioLatency", "Lme/magnum/melonds/domain/model/AudioLatency;"));
    jint audioLatency = env->GetIntField(audioLatencyEnum, env->GetFieldID(audioLatencyEnumClass, "latencyValue", "I"));
    jobject micSourceEnum = env->GetObjectField(emulatorConfiguration, env->GetFieldID(emulatorConfigurationClass, "micSource", "Lme/magnum/melonds/domain/model/MicSource;"));
    jint micSource = env->GetIntField(micSourceEnum, env->GetFieldID(micSourceEnumClass, "sourceValue", "I"));
    jobject videoRendererEnum = env->GetObjectField(rendererConfigurationObject, env->GetFieldID(renderConfigurationClass, "renderer", "Lme/magnum/melonds/domain/model/VideoRenderer;"));
    jint videoRendererValue = env->GetIntField(videoRendererEnum, env->GetFieldID(videoRendererEnumClass, "renderer", "I"));
    bool sporkGL = videoRendererValue == VIDEO_RENDERER_SPORKGL;
    MelonDSAndroid::Renderer videoRenderer = sporkGL ? MelonDSAndroid::Renderer::Compute : static_cast<MelonDSAndroid::Renderer>(videoRendererValue);
    jboolean threaded2dRendering = env->GetBooleanField(rendererConfigurationObject, env->GetFieldID(renderConfigurationClass, "threaded2dRendering", "Z"));
    jboolean hiresCapture = env->GetBooleanField(rendererConfigurationObject, env->GetFieldID(renderConfigurationClass, "hiresCapture", "Z"));
    jboolean filter2d = env->GetBooleanField(rendererConfigurationObject, env->GetFieldID(renderConfigurationClass, "filter2d", "Z"));
    jboolean edgeMarking = env->GetBooleanField(rendererConfigurationObject, env->GetFieldID(renderConfigurationClass, "edgeMarking", "Z"));
    jboolean sharperRotated2d = env->GetBooleanField(rendererConfigurationObject, env->GetFieldID(renderConfigurationClass, "sharperRotated2d", "Z"));
    jboolean preciseDepth = env->GetBooleanField(rendererConfigurationObject, env->GetFieldID(renderConfigurationClass, "preciseDepth", "Z"));
    jboolean glSeams = env->GetBooleanField(rendererConfigurationObject, env->GetFieldID(renderConfigurationClass, "glSeams", "Z"));
    jboolean isCopy = JNI_FALSE;
    jstring dsBios7String = dsBios7Uri ? (jstring) env->CallObjectMethod(dsBios7Uri, uriToStringMethod) : nullptr;
    jstring dsBios9String = dsBios9Uri ? (jstring) env->CallObjectMethod(dsBios9Uri, uriToStringMethod) : nullptr;
    jstring dsFirmwareString = dsFirmwareUri ? (jstring) env->CallObjectMethod(dsFirmwareUri, uriToStringMethod) : nullptr;
    jstring dsiBios7String = dsiBios7Uri ? (jstring) env->CallObjectMethod(dsiBios7Uri, uriToStringMethod) : nullptr;
    jstring dsiBios9String = dsiBios9Uri ? (jstring) env->CallObjectMethod(dsiBios9Uri, uriToStringMethod) : nullptr;
    jstring dsiFirmwareString = dsiFirmwareUri ? (jstring) env->CallObjectMethod(dsiFirmwareUri, uriToStringMethod) : nullptr;
    jstring dsiNandString = dsiNandUri ? (jstring) env->CallObjectMethod(dsiNandUri, uriToStringMethod) : nullptr;
    const char* dsBios7Path = dsBios7Uri ? env->GetStringUTFChars(dsBios7String, &isCopy) : nullptr;
    const char* dsBios9Path = dsBios9Uri ? env->GetStringUTFChars(dsBios9String, &isCopy) : nullptr;
    const char* dsFirmwarePath = dsFirmwareUri ? env->GetStringUTFChars(dsFirmwareString, &isCopy) : nullptr;
    const char* dsiBios7Path = dsiBios7Uri ? env->GetStringUTFChars(dsiBios7String, &isCopy) : nullptr;
    const char* dsiBios9Path = dsiBios9Uri ? env->GetStringUTFChars(dsiBios9String, &isCopy) : nullptr;
    const char* dsiFirmwarePath = dsiFirmwareUri ? env->GetStringUTFChars(dsiFirmwareString, &isCopy) : nullptr;
    const char* dsiNandPath = dsiNandUri ? env->GetStringUTFChars(dsiNandString, &isCopy) : nullptr;
    const char* internalDir = env->GetStringUTFChars(internalFilesDir, nullptr);

    MelonDSAndroid::EmulatorConfiguration finalEmulatorConfiguration;
    finalEmulatorConfiguration.userInternalFirmwareAndBios = !useCustomBios;
    finalEmulatorConfiguration.dsBios7Path = const_cast<char*>(dsBios7Path);
    finalEmulatorConfiguration.dsBios9Path = const_cast<char*>(dsBios9Path);
    finalEmulatorConfiguration.dsFirmwarePath = const_cast<char*>(dsFirmwarePath);
    finalEmulatorConfiguration.dsiBios7Path = const_cast<char*>(dsiBios7Path);
    finalEmulatorConfiguration.dsiBios9Path = const_cast<char*>(dsiBios9Path);
    finalEmulatorConfiguration.dsiFirmwarePath = const_cast<char*>(dsiFirmwarePath);
    finalEmulatorConfiguration.dsiNandPath = const_cast<char*>(dsiNandPath);
    finalEmulatorConfiguration.internalFilesDir = const_cast<char*>(internalDir);
    if (cacheDirString)
    {
        const char* cacheDir = env->GetStringUTFChars(cacheDirString, nullptr);
        finalEmulatorConfiguration.cacheDir = cacheDir;
        env->ReleaseStringUTFChars(cacheDirString, cacheDir);
    }
    finalEmulatorConfiguration.fastForwardSpeedMultiplier = fastForwardMaxSpeed;
    finalEmulatorConfiguration.adaptive3D = std::clamp(static_cast<int>(adaptive3DMode), 0, 3);
    finalEmulatorConfiguration.dynamicRes = dynamicRes;
    finalEmulatorConfiguration.framePacingVsync = framePacingVsync;
    finalEmulatorConfiguration.framePacingBuffer = framePacingBuffer;
    finalEmulatorConfiguration.framePacingSmooth30Fps = framePacingSmooth30Fps;
    finalEmulatorConfiguration.showBootScreen = showBootScreen;
    finalEmulatorConfiguration.useJit = useJit;
    finalEmulatorConfiguration.syncRtcToDevice = syncRtcToDevice;
    finalEmulatorConfiguration.luaDrawingsInScreenshots = luaDrawingsInScreenshots;
    finalEmulatorConfiguration.wideViewWidth = wideViewWidth;
    finalEmulatorConfiguration.wideViewMargin = wideViewMargin;
    finalEmulatorConfiguration.consoleType = consoleType;
    finalEmulatorConfiguration.doubleArm9Clock = doubleArm9Clock;
    finalEmulatorConfiguration.audioSettings = MelonDSAndroid::AudioSettings {
        .soundEnabled = (bool) soundEnabled,
        .muteFastForwardAudio = (bool) muteFastForwardAudio,
        .volume = volume,
        .audioInterpolation = audioInterpolation,
        .audioBitrate = audioBitrate,
        .audioLatency = (MelonDSAndroid::AudioLatency) audioLatency,
        .micSource = micSource
    };
    finalEmulatorConfiguration.firmwareConfiguration = buildFirmwareConfiguration(env, firmwareConfigurationObject);
    finalEmulatorConfiguration.rewindEnabled = enableRewind ? 1 : 0;
    finalEmulatorConfiguration.rewindCaptureSpacingSeconds = rewindPeriodSeconds;
    finalEmulatorConfiguration.rewindLengthSeconds = rewindWindowSeconds;
    finalEmulatorConfiguration.renderSettings = std::move(buildRenderSettings(env, videoRenderer, sporkGL, rendererConfigurationObject));
    finalEmulatorConfiguration.threaded2dRendering = threaded2dRendering;
    finalEmulatorConfiguration.hiresCapture = hiresCapture;
    finalEmulatorConfiguration.filter2d = filter2d;
    finalEmulatorConfiguration.edgeMarking = edgeMarking;
    finalEmulatorConfiguration.sharperRotated2d = sharperRotated2d;
    finalEmulatorConfiguration.preciseDepth = preciseDepth;
    finalEmulatorConfiguration.glSeams = glSeams;
    finalEmulatorConfiguration.dsiSdCardSettings = MelonDSAndroid::SdCardSettings { .enabled = false };
    finalEmulatorConfiguration.dldiSdCardSettings = MelonDSAndroid::SdCardSettings { .enabled = false };
    finalEmulatorConfiguration.renderer = videoRenderer;
    return finalEmulatorConfiguration;
}

MelonDSAndroid::FirmwareConfiguration MelonDSAndroidConfiguration::buildFirmwareConfiguration(JNIEnv* env, jobject firmwareConfiguration) {
    jclass firmwareConfigurationClass = env->GetObjectClass(firmwareConfiguration);
    jstring nicknameString = (jstring) env->GetObjectField(firmwareConfiguration, env->GetFieldID(firmwareConfigurationClass, "nickname", "Ljava/lang/String;"));
    jstring messageString = (jstring) env->GetObjectField(firmwareConfiguration, env->GetFieldID(firmwareConfigurationClass, "message", "Ljava/lang/String;"));
    int language = env->GetIntField(firmwareConfiguration, env->GetFieldID(firmwareConfigurationClass, "language", "I"));
    int colour = env->GetIntField(firmwareConfiguration, env->GetFieldID(firmwareConfigurationClass, "favouriteColour", "I"));
    int birthdayDay = env->GetIntField(firmwareConfiguration, env->GetFieldID(firmwareConfigurationClass, "birthdayDay", "I"));
    int birthdayMonth = env->GetIntField(firmwareConfiguration, env->GetFieldID(firmwareConfigurationClass, "birthdayMonth", "I"));
    bool randomizeMacAddress = env->GetBooleanField(firmwareConfiguration, env->GetFieldID(firmwareConfigurationClass, "randomizeMacAddress", "Z"));
    jstring macAddressString = (jstring) env->GetObjectField(firmwareConfiguration, env->GetFieldID(firmwareConfigurationClass, "internalMacAddress", "Ljava/lang/String;"));

    const char* macAddress = macAddressString ? env->GetStringUTFChars(macAddressString, nullptr) : nullptr;

    MelonDSAndroid::FirmwareConfiguration finalFirmwareConfiguration;
    finalFirmwareConfiguration.usernameLength = readFirmwareText(env, nicknameString, finalFirmwareConfiguration.username, MelonDSAndroid::FIRMWARE_NICKNAME_LENGTH);
    finalFirmwareConfiguration.messageLength = readFirmwareText(env, messageString, finalFirmwareConfiguration.message, MelonDSAndroid::FIRMWARE_MESSAGE_LENGTH);
    finalFirmwareConfiguration.language = language;
    finalFirmwareConfiguration.favouriteColour = colour;
    finalFirmwareConfiguration.birthdayDay = birthdayDay;
    finalFirmwareConfiguration.birthdayMonth = birthdayMonth;
    finalFirmwareConfiguration.randomizeMacAddress = randomizeMacAddress;
    if (macAddress != nullptr)
    {
        strncpy(finalFirmwareConfiguration.macAddress, macAddress, sizeof(finalFirmwareConfiguration.macAddress) - 1);
        finalFirmwareConfiguration.macAddress[sizeof(finalFirmwareConfiguration.macAddress) - 1] = '\0';
    }
    else
    {
        finalFirmwareConfiguration.macAddress[0] = '\0';
    }

    if (macAddress) env->ReleaseStringUTFChars(macAddressString, macAddress);

    return finalFirmwareConfiguration;
}

std::unique_ptr<MelonDSAndroid::RenderSettings> MelonDSAndroidConfiguration::buildRenderSettings(JNIEnv* env, MelonDSAndroid::Renderer renderer, bool sporkGL, jobject renderSettings) {
    jclass renderSettingsClass = env->GetObjectClass(renderSettings);
    jmethodID getResolutionScalingMethod = env->GetMethodID(renderSettingsClass, "getResolutionScaling", "()I");
    jboolean threadedRendering = env->GetBooleanField(renderSettings, env->GetFieldID(renderSettingsClass, "threadedRendering", "Z"));
    jint internalResolutionScaling = env->CallIntMethod(renderSettings, getResolutionScalingMethod);
    jboolean colorDithering = env->GetBooleanField(renderSettings, env->GetFieldID(renderSettingsClass, "colorDithering", "Z"));

    std::unique_ptr<MelonDSAndroid::RenderSettings> settings;
    if (renderer == MelonDSAndroid::Renderer::OpenGl || renderer == MelonDSAndroid::Renderer::Vulkan)
    {
        settings = std::make_unique<MelonDSAndroid::OpenGlRenderSettings>(
            MelonDSAndroid::OpenGlRenderSettings {
                .betterPolygons = false,
                .scale = internalResolutionScaling,
            }
        );
    }
    else if (renderer == MelonDSAndroid::Renderer::Compute)
    {
        settings = std::make_unique<MelonDSAndroid::ComputeRenderSettings>(
            MelonDSAndroid::ComputeRenderSettings {
                .scale = internalResolutionScaling,
                .highResCoordinates = true,
                .colorDithering = (bool) colorDithering,
                .sporkGL = sporkGL,
            }
        );
    }
    else
    {
        settings = std::make_unique<MelonDSAndroid::SoftwareRenderSettings>(
            MelonDSAndroid::SoftwareRenderSettings {
                .threadedRendering = (bool) threadedRendering
            }
        );
    }

    return settings;
}