// What the UI thread does with the game around the computer's sleep; no threads, bus or clock of its own, for the tests.
#pragma once

#include <cstdint>

namespace Frontend
{

class SleepHold
{
public:
    enum class Step
    {
        None,
        // silent, but running on: it may be in the middle of a save
        Mute,
        // paused, with its saves held back from their files
        Hold,
        // the saves let go; the game stays paused, by the player or a menu
        Release,
        // the saves let go, and the game goes on
        Resume,
    };

    // the longest wait for a save to reach its file, a little under the watch's own limit
    static constexpr int64_t MAX_SAVE_WAIT_MS = 1900;
    // the longest wait for the picture after a wake
    static constexpr int64_t MAX_PICTURE_WAIT_MS = 5000;
    // a frozen compositor still takes a picture or two at once, and makes each after that wait about a second
    static constexpr int SMOOTH_PRESENTS = 4;
    static constexpr int64_t SMOOTH_PRESENT_MS = 200;

    Step OnSleep(int64_t nowMs)
    {
        // asleep again before the picture was back: it's still held
        bool isHeld = Now == State::Asleep || Now == State::Waking;
        Now = isHeld ? State::Asleep : State::Saving;
        SinceMs = nowMs;
        return isHeld ? Step::Hold : Step::Mute;
    }
    // [isPlayerPaused]: there's no game, or one paused by the player or a menu
    Step OnWake(bool isPlayerPaused, int64_t nowMs)
    {
        if (Now == State::Awake)
            return Step::None;
        // called off before the game was even paused, or nothing to show the picture for
        if (isPlayerPaused || Now == State::Saving)
            return End(isPlayerPaused);
        Now = State::Waking;
        SinceMs = nowMs;
        Presents = 0;
        return Step::None;
    }
    // each pass of the loop
    Step OnPass(bool isSavePending, bool isPlayerPaused, int64_t nowMs)
    {
        if (Now == State::Saving && (!isSavePending || nowMs - SinceMs >= MAX_SAVE_WAIT_MS))
        {
            Now = State::Asleep;
            return Step::Hold;
        }
        if (Now == State::Waking && (isPlayerPaused || Presents >= SMOOTH_PRESENTS || nowMs - SinceMs >= MAX_PICTURE_WAIT_MS))
            return End(isPlayerPaused);
        return Step::None;
    }
    void OnPresent(int64_t tookMs) { Presents = tookMs < SMOOTH_PRESENT_MS ? Presents + 1 : 0; }

    // the loop draws each pass, to see the picture move
    bool WantsPresents() const { return Now == State::Waking; }

private:
    enum class State { Awake, Saving, Asleep, Waking };

    Step End(bool isPlayerPaused)
    {
        Now = State::Awake;
        return isPlayerPaused ? Step::Release : Step::Resume;
    }

    State Now = State::Awake;
    int64_t SinceMs = 0;
    int Presents = 0;
};

}
