#include "CheatBindings.h"

#include <string>
#include <utility>

#include "Cheats.h"
#include "GameSession.h"
#include "SessionCheats.h"
#include "ui/Host.h"
#include "ui/Ui.h"

namespace Frontend
{

void BindCheats(Ui::Host& host, Ui::App& ui, Cheats& cheats, SessionCheats& sessionCheats, GameSession& session)
{
    session.OnGameReady = [&](const std::string& romFile) { sessionCheats.OnGameReady(romFile); };
    cheats.OnChanged = [&] { sessionCheats.Refresh(); };
    cheats.OnImportDone = [&](const CheatImportResult& result)
    {
        if (result.Outcome == CheatImportResult::Kind::Done)
            ui.Toast("Imported " + std::to_string(result.Cheats) + (result.Cheats == 1 ? " cheat" : " cheats") + " for " + std::to_string(result.Games)
                + (result.Games == 1 ? " game" : " games"));
        else if (result.Outcome == CheatImportResult::Kind::Failed)
            ui.Toast("Import failed: " + result.Error);
    };
    host.Cheats = &cheats;
    host.CheatRom = [&] { return sessionCheats.Rom(); };
    host.ChangeSetting = [&, change = std::move(host.ChangeSetting)](const std::string& key, const picojson::value& value)
    {
        bool isLive = change(key, value);
        if (key == "cheats_enabled")
            sessionCheats.Refresh();
        return isLive;
    };
}

}
