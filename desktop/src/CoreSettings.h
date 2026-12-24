// The app's settings for the core that games start with: audio quality, Adaptive 3D, the clock, the microphone and the widescreen default.
#pragma once

#include <string>

#include "SPU.h"

namespace Frontend
{

class Settings;

struct CoreSettings
{
    melonDS::AudioInterpolation Interpolation = melonDS::AudioInterpolation::None;
    melonDS::AudioBitDepth BitDepth = melonDS::AudioBitDepth::Auto;
    int Adaptive3D = 0;             // 0 off, 1 auto, 2 or 3 a forced divisor
    bool SyncsRtcToDevice = true;
    int MicSource = 0;              // the app's MicSource: 0 none, 1 blow, 2 device; the app starts at blow, which games hear at once
    std::string WidescreenDefault = "off"; // a ratio of WidescreenAspectKeys, anything else is off
};
// By the app's keys; an unknown value counts as the default.
CoreSettings ReadCoreSettings(const Settings& settings);

}
