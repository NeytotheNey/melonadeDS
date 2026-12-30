#ifndef CONFIGURATION_H
#define CONFIGURATION_H

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include "renderer/Renderer.h"

// Frame rate the emulator runs at without fast-forward; must match EMULATOR_TARGET_FPS in NDS.kt
constexpr int EMULATOR_TARGET_FPS = 60;

namespace MelonDSAndroid
{

struct RenderSettings
{
};

struct SoftwareRenderSettings : public RenderSettings
{
    bool threadedRendering;
};

// Vulkan's too, so its fallback to OpenGL has them; it ignores betterPolygons
struct OpenGlRenderSettings : public RenderSettings
{
    bool betterPolygons;
    int scale;
};

struct ComputeRenderSettings : public RenderSettings
{
    int scale;
    bool highResCoordinates;
    // Dithers polygon color gradients to 6 bits instead of dropping the low bits (ComputeRenderer::SetColorDither)
    bool colorDithering;
    // The SporkGL setting, a mode of the compute renderer (GPU::SporkGL 1), which keeps the renderer when only this changes
    bool sporkGL;
};

// Must match AudioLatency.latencyValue in AudioLatency.kt
enum class AudioLatency
{
    Low = 0,
    Medium = 1,
    High = 2,
};

struct AudioSettings
{
    bool soundEnabled;
    bool muteFastForwardAudio;
    int volume;
    int audioInterpolation;
    int audioBitrate;
    AudioLatency audioLatency;
    int micSource;
};

struct SdCardSettings
{
    bool enabled;
    char* imagePath;
    int imageSize;
    bool readOnly;
    bool folderSync;
    char* folderPath;
};

// The DS firmware's nickname and message limits, in UTF-16 code units
constexpr size_t FIRMWARE_NICKNAME_LENGTH = 10;
constexpr size_t FIRMWARE_MESSAGE_LENGTH = 26;

// Keeps the first min(length, maxLength) units of text minus unpaired surrogates and U+0000, in place, and returns the new length.
inline size_t cleanFirmwareText(char16_t* text, size_t length, size_t maxLength) noexcept
{
    size_t end = std::min(length, maxLength);
    size_t kept = 0;
    for (size_t i = 0; i < end; i++)
    {
        char16_t unit = text[i];
        bool isHigh = unit >= 0xD800 && unit <= 0xDBFF;
        bool isLow = unit >= 0xDC00 && unit <= 0xDFFF;
        if (isHigh && i + 1 < end && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF)
        {
            text[kept++] = unit;
            text[kept++] = text[++i];
        }
        else if (unit != 0 && !isHigh && !isLow)
        {
            text[kept++] = unit;
        }
    }
    return kept;
}

typedef struct
{
    // UTF-16, not 0-terminated; an empty one keeps the firmware's own
    char16_t username[FIRMWARE_NICKNAME_LENGTH];
    size_t usernameLength;
    int language;
    int birthdayMonth;
    int birthdayDay;
    int favouriteColour;
    char16_t message[FIRMWARE_MESSAGE_LENGTH];
    size_t messageLength;
    bool randomizeMacAddress;
    char macAddress[18];
} FirmwareConfiguration;

typedef struct
{
    bool userInternalFirmwareAndBios;
    char* dsBios7Path;
    char* dsBios9Path;
    char* dsFirmwarePath;
    char* dsiBios7Path;
    char* dsiBios9Path;
    char* dsiFirmwarePath;
    char* dsiNandPath;
    char* internalFilesDir;
    // The app's cache dir, for files Android may delete (the compute program cache)
    std::string cacheDir;
    float fastForwardSpeedMultiplier;
    // Adaptive 3D setting: 0 off, 1 auto, 2 or 3 a forced divisor; debug.melonade.adaptive3d overrides it.
    int adaptive3D;
    // The "Dynamic resolution (Experimental)" setting: on is the auto mode (MelonInstance::updateDynamicRes); debug.melonade.dynres overrides it
    bool dynamicRes;
    bool framePacingVsync;
    bool framePacingBuffer;
    // OpenGL, compute and Vulkan only: in-between 3D scenes in games that run at 30 FPS.
    bool framePacingSmooth30Fps;
    bool showBootScreen;
    bool useJit;
    bool syncRtcToDevice;
    int consoleType;
    // Per game, DS only: the ARM9 at twice its clock (NDS::DoubleARM9Clock), latched when the game starts
    bool doubleArm9Clock;
    AudioSettings audioSettings;
    int rewindEnabled;
    int rewindCaptureSpacingSeconds;
    int rewindLengthSeconds;
    FirmwareConfiguration firmwareConfiguration;
    std::unique_ptr<RenderSettings> renderSettings;
    // Draws the 2D layers on their own thread, for every renderer, so it's not in renderSettings
    bool threaded2dRendering;
    // OpenGL and compute: VRAM display shows display capture redone at the internal resolution (GPU::HiresCapture)
    bool hiresCapture;
    // OpenGL and compute, at internal resolution 2x and up: the compositor smooths 2D edges (GPU::Filter2D)
    bool filter2d;
    // OpenGL and compute at 2x to 6x: sharper rotated 2D layers via the GPU 2D shadow in mode 1.
    bool sharperRotated2d;
    // Every renderer: full-precision Z-buffered 3D depth, latched at the next polygon RAM swap.
    bool preciseDepth;
    // OpenGL and compute: draw the games' edge marking; software always draws it.
    bool edgeMarking;
    // OpenGL and Vulkan only: the "Fix floor seams" setting, 0 on other renderers.
    bool glSeams;
    // Puts the Lua scripts' drawings into savestate and rewind pictures
    bool luaDrawingsInScreenshots;
    // WideMelon top screen 3D width (even, 256..768, else 256), OpenGL and compute only.
    int wideViewWidth;
    // WideMelon camera: 3D rows rendered above and below the top screen's 192 (0..128, 0 when the camera is off).
    int wideViewMargin;
    SdCardSettings dsiSdCardSettings;
    SdCardSettings dldiSdCardSettings;
    Renderer renderer;
} EmulatorConfiguration;

}

#endif
