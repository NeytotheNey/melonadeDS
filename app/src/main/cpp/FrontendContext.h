#ifndef FRONTENDCONTEXT_H
#define FRONTENDCONTEXT_H

#include <atomic>
#include <memory>
#include <string>
#include "MelonEventMessenger.h"

namespace MelonDSAndroid
{

/** What the shared native code needs from its frontend (Android app or desktop); each frontend fills it in before making an instance. */
struct FrontendContext
{
    // The app's internal files directory, for the internal firmware's save (wfcsettings.bin) and the internal BIOS files
    std::string internalFilesDir;
    // Where the emulator's events go (rumble, RetroAchievements, Lua requests, stops)
    std::shared_ptr<MelonEventMessenger> eventMessenger;
    // See setHalvesAt1xSupported(), setOutputScaleNeed() and setOutputDeband()
    std::atomic_bool halvesAt1xSupported = false;
    std::atomic_int outputScaleNeed = 0;
    std::atomic_bool outputDeband = false;
};

extern FrontendContext frontendContext;

/** Set by the render thread after presenting, read by the emulator thread each frame; off until a presentation says so. */
void setHalvesAt1xSupported(bool supported);
bool areHalvesAt1xSupported();
/** Largest screen scale over all presenting surfaces (0 = unknown), set by the render thread, read each frame. */
void setOutputScaleNeed(int need);
int getOutputScaleNeed();
/** True if any presenting surface debands, set by the render thread, read each frame. */
void setOutputDeband(bool deband);
bool getOutputDeband();

}

#endif //FRONTENDCONTEXT_H
