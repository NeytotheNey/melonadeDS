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

// How many of the first `length` UTF-16 code units of `text` to keep within `maxLength`: a high surrogate left last is dropped, so the
// cut never splits a surrogate pair
inline size_t firmwareTextCutLength(const char16_t* text, size_t length, size_t maxLength) noexcept
{
    size_t cut = std::min(length, maxLength);
    if (cut > 0 && text[cut - 1] >= 0xD800 && text[cut - 1] <= 0xDBFF)
        cut--;
    return cut;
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
    // The "Adaptive 3D (Experimental)" setting: 0 off, 1 auto, 2 or 3 a forced divisor (MelonInstance::updateAdaptive3D);
    // debug.melonade.adaptive3d overrides it
    int adaptive3D;
    bool framePacingVsync;
    bool framePacingBuffer;
    // OpenGL and compute only: in-between 3D scenes in games that run at 30 FPS (GPU3D_HalfCamera.h), applied in MelonInstance::updateRenderer()
    bool framePacingSmooth30Fps;
    bool showBootScreen;
    bool useJit;
    bool syncRtcToDevice;
    int consoleType;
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
    // OpenGL and compute, at internal resolution 2x to 6x: rotated and scaled 2D layers drawn at that resolution, the GPU 2D shadow in mode 1
    // (GPU::SetShadow2D, GPU_Shadow2D.h), applied in MelonInstance::updateRenderer()
    bool sharperRotated2d;
    // Every renderer: Z-buffered 3D depth at full precision instead of the DS's 0x200 steps (GPU::PreciseDepth, latched at the next polygon RAM
    // swap), applied in MelonInstance::updateRenderer()
    bool preciseDepth;
    // OpenGL and compute: draw the games' edge marking (GPU::GLEdgeMark 1, or 0 when off). Software always draws it
    bool edgeMarking;
    // OpenGL only: the floor seams fix, the "Fix floor seams" setting (GPU::GLSeams 3, or 0 when off or on another renderer), applied in
    // MelonInstance::updateRenderer()
    bool glSeams;
    // Puts the Lua scripts' drawings into savestate and rewind pictures
    bool luaDrawingsInScreenshots;
    // WideMelon: width of the top screen's 3D view (even, 256..768; anything else, 0 when it's off, means 256), on the OpenGL and compute renderers
    // only
    int wideViewWidth;
    // WideMelon camera, stage 2: 3D rows rendered above and below the top screen's 192 (0..128, 0 when the camera is off), with wideViewWidth
    int wideViewMargin;
    SdCardSettings dsiSdCardSettings;
    SdCardSettings dldiSdCardSettings;
    Renderer renderer;
} EmulatorConfiguration;

}

#endif
