// The running game's cheats: which game it is to the cheat database, and the codes the core gets; UI thread.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "CheatModel.h"

namespace MelonDSAndroid { class MelonInstance; }

namespace Frontend
{

class Cheats;
class GameSession;
class Settings;

class SessionCheats
{
public:
    SessionCheats(Cheats& cheats, const Settings& settings, GameSession& session);

    // a game that's about to run its first frame, from the ROM file [romFile]
    void OnGameReady(const std::string& romFile);
    // Each pass: a hardcore session that became softcore (a login that failed, a logout) gets the codes it started without.
    void Update();
    // The running game's codes again, after a cheat or the setting changed.
    void Refresh();
    // the running game, none without one
    std::optional<CheatRom> Rom() const;

private:
    // the setting is on and the session isn't hardcore
    bool AreAllowed() const;
    void Give(const std::vector<std::string>& codes);
    void GiveGba(const std::vector<std::string>& codes);

    Cheats& cheats;
    const Settings& settings;
    GameSession& session;
    std::optional<CheatRom> GameRom;
    // the game began in hardcore, which only ever ends
    bool IsHeldBack = false;
    // one more with each game, so an answer for the last one is dropped
    unsigned Turn = 0;
};

}
