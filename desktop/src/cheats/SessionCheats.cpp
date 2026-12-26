#include "SessionCheats.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <list>
#include <string_view>

#include "CheatCode.h"
#include "Cheats.h"
#include "GameSession.h"
#include "GbaCheats.h"
#include "GbaCore.h"
#include "MelonInstance.h"
#include "Settings.h"

namespace Frontend
{

namespace
{

// [gba]: the core that loaded the ROM, null for a DS game
std::optional<CheatRom> ReadCheatRom(const std::string& romFile, const std::string& name, const MelonDSAndroid::GbaCore* gba)
{
    std::array<char, ROM_HEADER_SIZE> header;
    std::ifstream file(PathFromUtf8(romFile), std::ios::binary);
    file.read(header.data(), header.size());
    std::string_view read(header.data(), (size_t)file.gcount());
    std::optional<CheatRom> rom = gba ? GbaCheatRom(read, gba->getRomCrc32(), name) : CheatRomFromHeader(read, name);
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
    GameRom = ReadCheatRom(romFile, PathToUtf8(PathFromUtf8(session.RomPath).stem()), session.Gba);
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
    if (session.Gba)
    {
        GiveGba(codes);
        return;
    }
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
    session.Ds->loadCheats(std::move(list));
}

void SessionCheats::GiveGba(const std::vector<std::string>& codes)
{
    // one cheat each, a line for each code; the core's log says how many mGBA took
    std::vector<std::string> list;
    for (const std::string& code : codes)
    {
        if (GbaCheatLines(code) && !session.HardcoreNow())
            list.push_back(FormatGbaCheatCode(code));
    }
    printf("cheats: %zu on", list.size());
    if (list.size() < codes.size() && !session.HardcoreNow())
        printf(", %zu left out as their code can't be read", codes.size() - list.size());
    printf("\n");
    fflush(stdout);
    session.Gba->setCheats(std::move(list));
}

}
