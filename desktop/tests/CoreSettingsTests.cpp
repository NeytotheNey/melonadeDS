// The app's keys and values (SharedPreferencesSettingsRepository.kt, arrays.xml) as ReadCoreSettings reads them, with the desktop's defaults
#include <string>

#include "CoreSettings.h"
#include "Settings.h"
#include "Test.h"

using namespace Frontend;
using melonDS::AudioBitDepth;
using melonDS::AudioInterpolation;

namespace
{

CoreSettings With(const char* key, const std::string& text)
{
    Settings settings;
    settings.Override(key, Settings::ParseValue(text));
    return ReadCoreSettings(settings);
}

}

TEST(CoreSettings, anEmptyProfileHasTheDefaults)
{
    CoreSettings core = ReadCoreSettings(Settings());
    CHECK(core.Interpolation == AudioInterpolation::None);
    CHECK(core.BitDepth == AudioBitDepth::_16Bit);
    CHECK_EQ(0, core.Adaptive3D);
    CHECK(core.SyncsRtcToDevice);
    // the app's is blow, which would change how games start that listen right away
    CHECK_EQ(0, core.MicSource);
    CHECK(core.WidescreenDefault == "off");
}

TEST(CoreSettings, everyValueOfTheAppIsRead)
{
    CHECK(With("audio_interpolation", "none").Interpolation == AudioInterpolation::None);
    CHECK(With("audio_interpolation", "linear").Interpolation == AudioInterpolation::Linear);
    CHECK(With("audio_interpolation", "cosine").Interpolation == AudioInterpolation::Cosine);
    CHECK(With("audio_interpolation", "cubic").Interpolation == AudioInterpolation::Cubic);
    CHECK(With("audio_bitrate", "auto").BitDepth == AudioBitDepth::Auto);
    CHECK(With("audio_bitrate", "bit10").BitDepth == AudioBitDepth::_10Bit);
    CHECK(With("audio_bitrate", "bit16").BitDepth == AudioBitDepth::_16Bit);
    CHECK_EQ(0, With("mic_source", "none").MicSource);
    CHECK_EQ(1, With("mic_source", "blow").MicSource);
    CHECK_EQ(2, With("mic_source", "device").MicSource);
    CHECK(!With("sync_rtc_to_device", "false").SyncsRtcToDevice);
    CHECK(With("widescreen_default", "16:9").WidescreenDefault == "16:9");
    Settings settings;
    // the app stores this list's values as text
    settings.Override("adaptive_3d", picojson::value(std::string("3")));
    CHECK_EQ(3, ReadCoreSettings(settings).Adaptive3D);
}

TEST(CoreSettings, unknownValuesCountAsTheDefault)
{
    CHECK(With("audio_interpolation", "gaussian").Interpolation == AudioInterpolation::None);
    CHECK(With("audio_bitrate", "10").BitDepth == AudioBitDepth::_16Bit);
    CHECK_EQ(0, With("mic_source", "").MicSource);
    CHECK_EQ(0, With("adaptive_3d", "4").Adaptive3D);
    CHECK_EQ(0, With("adaptive_3d", "-1").Adaptive3D);
    CHECK_EQ(0, With("adaptive_3d", "auto").Adaptive3D);
}
