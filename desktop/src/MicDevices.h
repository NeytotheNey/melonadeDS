// What MicInput records from: the system's default recording device, or --mic-wav's file.
#pragma once

#include <memory>
#include <string>

#include "MicInput.h"

namespace Frontend
{

std::unique_ptr<MicDevice> MakeSystemMic();
// the WAV over and over in real time; null with a line on stderr when it can't be read
std::unique_ptr<MicDevice> MakeWavMic(const std::string& path);

}
