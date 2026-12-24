// The run's configuration: the settings and the command line turned into the core's configuration and switches.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Configuration.h"
#include "debug/DebugProperties.h"

#include "CommandLine.h"
#include "Settings.h"
#include "achievements/AchievementsLogic.h"

namespace MelonDSAndroid { class MelonInstance; }
namespace melonDS { class NDS; }

Frontend::NdsMemoryView AchievementsMemory(melonDS::NDS& nds);
const char* RendererName(RendererType type);
bool LuaDrawingsInStatePictures(const Frontend::Settings& settings);
Options::RenderToggles ReadToggles(const Options& opts, const Frontend::Settings& settings);
Frontend::RewindSettings ReadRewindSettings(const Frontend::Settings& settings);
Frontend::RendererConfig ReadRendererConfig(const Frontend::Settings& settings);
int TexUpscaleFromSetting(const Frontend::Settings& settings);
float FastForwardSpeed(const Frontend::Settings& settings);
RendererType RendererFromSetting(const std::string& value);
void ApplySettings(Options& opts, const Frontend::Settings& settings);
bool FramePacingOn(const Options& opts);
const char* RendererSettingValue(RendererType type);
int SetValue(const std::vector<std::string>& sets, const char* name, int fallback);
RendererType DesktopRenderer(MelonDSAndroid::Renderer renderer);
std::shared_ptr<MelonDSAndroid::EmulatorConfiguration> MakeConfiguration(const Options& opts, RendererType renderer, int scale);
DebugProperties::Overrides ApplySwitches(const Options& opts, melonDS::NDS& nds);
void SetDateTime(const Options& opts, melonDS::NDS& nds);
// Emulator thread, as the game goes on after a pause: the DS clock moves forward to the computer's, if that's on.
void SyncClock(MelonDSAndroid::MelonInstance& instance);
