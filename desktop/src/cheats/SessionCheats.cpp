#include "SessionCheats.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <list>
#include <string_view>

#include "CheatCode.h"
#include "Cheats.h"
#include "GameSession.h"
#include "MelonInstance.h"
#include "Settings.h"

namespace Frontend
{

namespace
{

std::optional<CheatRom> ReadCheatRom(const std::string& romFile, const std::string& name)
{
    std::array<char, ROM_HEADER_SIZE> header;
    std::ifstream file(PathFromUtf8(romFile), std::ios::binary);
    file.read(header.data(), header.size());
    std::optional<CheatRom> rom = CheatRomFromHeader(std::string_view(header.data(), (size_t)file.gcount()), name);
    if (!rom)
        fprintf(stderr, "cheats: the ROM's header can't be read\n");
    return rom;
}

}

SessionCheats::SessionCheats(Cheats& cheats, const Settings& settings, GameSession& session) : cheats(cheats), settings(settings), session(session)
{
}

bool SessionCheats::AreAllowed() const
{
    return settings.GetBool("cheats_enabled", false) && !session.HardcoreNow();
}

std::optional<CheatRom> SessionCheats::Rom() const
{
    return session.Emu && !session.IsFirmware ? GameRom : std::nullopt;
}

void SessionCheats::OnGameReady(const std::string& romFile)
{
    Turn++;
    GameRom = ReadCheatRom(romFile, PathToUtf8(PathFromUtf8(session.RomPath).stem()));
    IsHeldBack = session.HardcoreNow();
    if (!GameRom || !AreAllowed())
        return;
    if (std::optional<std::vector<std::string>> codes = cheats.EnabledCodesNow(*GameRom))
        Give(*codes);
    else
    {
        fprintf(stderr, "cheats: the database can't be read now, so the game starts without them\n");
        Refresh();
    }
}

void SessionCheats::Update()
{
    if (!IsHeldBack || !session.Emu || session.HardcoreNow())
        return;
    IsHeldBack = false;
    Refresh();
}

void SessionCheats::Refresh()
{
    std::optional<CheatRom> rom = Rom();
    if (!rom)
        return;
    if (!AreAllowed())
    {
        Give({});
        return;
    }
    using Codes = std::optional<std::vector<std::string>>;
    cheats.Ask<Codes>([rom = *rom](CheatDb& db) { return db.EnabledCodes(rom); },
        [this, turn = Turn](const Codes& codes)
        {
            // (the firmware, started meanwhile, has no cheats)
            if (turn != Turn || !Rom())
                return;
            if (codes || !AreAllowed())
                Give(AreAllowed() ? *codes : std::vector<std::string>());
            else
                fprintf(stderr, "cheats: the database can't be read, so the game keeps the codes it has\n");
        });
}

void SessionCheats::Give(const std::vector<std::string>& codes)
{
    std::list<MelonDSAndroid::Cheat> list;
    for (const std::string& code : codes)
    {
        if (std::optional<std::vector<uint32_t>> words = ParseCheatCode(code))
            list.push_back({std::move(*words)});
    }
    // the last stop: hardcore runs without cheats, whatever asked for them
    if (session.HardcoreNow())
        list.clear();
    printf("cheats: %zu on", list.size());
    if (list.size() < codes.size() && !session.HardcoreNow())
        printf(", %zu left out as their code can't be read", codes.size() - list.size());
    printf("\n");
    fflush(stdout);
    session.Emu->loadCheats(std::move(list));
}

}
