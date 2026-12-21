#ifndef MELONDSAUDIO_H
#define MELONDSAUDIO_H

#include "Configuration.h"
#include <memory>
#include "EmulatorCore.h"
#include "types.h"

namespace MelonDSAndroid
{
    extern void userEnableMic();
    extern void userDisableMic();
    extern void enableMic();
    extern void disableMic();
    extern int readMic(melonDS::s16* data, int maxlength);

    extern void setupAudio(AudioSettings audioSettings);
    /** Applies the fast-forward mute at once and leaves the stream changes to the audio control thread, without waiting; the latest request wins. */
    extern void updateAudioSettings(AudioSettings audioSettings);
    /** [speedMultiplier] is the fast-forward speed, 0 or less if unlimited; call again when it changes. */
    extern void setAudioFastForwardActive(bool active, float speedMultiplier = 0);
    extern bool shouldMuteAudioOutput();
    // Lock-free, for the output callback
    extern bool isAudioFastForwarding();
    // Lock-free, for the output callback: the fast-forward speed multiplier, or 0 or less if fast-forward is unlimited
    extern float getAudioFastForwardSpeed();
    // Lock-free for the output callback; changes when the drift control must restart.
    extern uint32_t getAudioRateGeneration();
    // Lock-free, for the output callback: changes whenever the output stream is about to (re)start, so the callback primes again
    extern uint32_t getAudioStartGeneration();
    /** Emulator thread, after each frame: runs the trim that ending fast-forward asked for. */
    extern void runPendingAudioOutputTrim(EmulatorCore& instance);
    /** Lock-free, for the callback: asks the emulator thread to trim at its next frame start and returns the request id. */
    extern uint32_t requestAudioOutputTrimBeforeFrame();
    // Lock-free, for the output callback: whether the emulator thread ran the trim [request] asked for.
    extern bool isAudioOutputTrimBeforeFrameDone(uint32_t request);
    /** Emulator thread, before each frame: runs the trim the output callback asked for. */
    extern void runAudioOutputTrimBeforeFrame(EmulatorCore& instance);
    extern void setAudioActiveInstance(std::shared_ptr<EmulatorCore> instance);
    extern void cleanupAudio();
    /** Starts or pauses audio on the audio control thread without waiting; the latest request wins. */
    extern void requestAudioRunning(bool shouldRun);
    /** Passes the output stream to AudioDiagnostics::onXRunCount() without blocking; false if another thread holds it. */
    extern bool pollAudioOutputXRuns();
}

#endif //MELONDSAUDIO_H
