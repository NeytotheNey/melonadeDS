#include "CoreSettings.h"

#include "Settings.h"

namespace Frontend
{

namespace
{

// the place of [key]'s value in [values], or [fallback]
template <size_t N> int IndexOf(const Settings& settings, const char* key, const char* const (&values)[N], int fallback)
{
    std::string value = settings.GetString(key, "");
    for (size_t i = 0; i < N; i++)
    {
        if (value == values[i])
            return (int)i;
    }
    return fallback;
}

}

CoreSettings ReadCoreSettings(const Settings& settings)
{
    // each list in the order of the numbers the core takes
    static const char* const INTERPOLATIONS[] = {"none", "linear", "cosine", "cubic"};
    static const char* const BIT_DEPTHS[] = {"auto", "bit10", "bit16"};
    static const char* const MIC_SOURCES[] = {"none", "blow", "device"};
    CoreSettings core;
    core.Interpolation = (melonDS::AudioInterpolation)IndexOf(settings, "audio_interpolation", INTERPOLATIONS, (int)core.Interpolation);
    core.BitDepth = (melonDS::AudioBitDepth)IndexOf(settings, "audio_bitrate", BIT_DEPTHS, (int)core.BitDepth);
    int adaptive3D = settings.GetInt("adaptive_3d", core.Adaptive3D);
    if (adaptive3D >= 0 && adaptive3D <= 3)
        core.Adaptive3D = adaptive3D;
    core.SyncsRtcToDevice = settings.GetBool("sync_rtc_to_device", core.SyncsRtcToDevice);
    core.MicSource = IndexOf(settings, "mic_source", MIC_SOURCES, core.MicSource);
    core.WidescreenDefault = settings.GetString("widescreen_default", core.WidescreenDefault);
    return core;
}

}
