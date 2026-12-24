// Makes cheat database files for the tests, in the formats of usrcheat.dat and the XML ones.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "cheats/CheatModel.h"

namespace Tests
{

inline void AppendU32(std::string& out, uint32_t value)
{
    for (int i = 0; i < 4; i++)
        out += (char)(value >> (8 * i));
}

inline void AlignTo4(std::string& out, size_t start)
{
    while ((out.size() - start) % 4 != 0)
        out += '\0';
}

struct UsrCheat
{
    std::string Name, Description;
    std::vector<uint32_t> Code;
};

struct UsrFolder
{
    std::string Name;
    std::vector<UsrCheat> Cheats;
    bool IsOneHot = false;
};

struct UsrGame
{
    std::string Name, Code;
    uint32_t Checksum;
    std::vector<UsrFolder> Folders;
    std::vector<UsrCheat> Cheats; // outside folders
};

inline void AppendUsrCheat(std::string& out, const UsrCheat& cheat)
{
    std::string text = cheat.Name + '\0' + cheat.Description + '\0';
    AlignTo4(text, 0);
    AppendU32(out, (uint32_t)(text.size() / 4 + 1 + cheat.Code.size()));
    out += text;
    AppendU32(out, (uint32_t)cheat.Code.size());
    for (uint32_t word : cheat.Code)
        AppendU32(out, word);
}

inline std::string UsrGameBlock(const UsrGame& game)
{
    std::string out = game.Name + '\0';
    AlignTo4(out, 0);
    size_t items = game.Cheats.size();
    for (const UsrFolder& folder : game.Folders)
        items += 1 + folder.Cheats.size();
    AppendU32(out, (uint32_t)items | 0xF0000000);
    out += std::string(32, '\0');
    for (const UsrFolder& folder : game.Folders)
    {
        AppendU32(out, (uint32_t)folder.Cheats.size() | (folder.IsOneHot ? 0x11000000 : 0x10000000));
        size_t start = out.size();
        out += folder.Name + '\0' + '\0';
        AlignTo4(out, start);
        for (const UsrCheat& cheat : folder.Cheats)
            AppendUsrCheat(out, cheat);
    }
    for (const UsrCheat& cheat : game.Cheats)
        AppendUsrCheat(out, cheat);
    return out;
}

inline std::string UsrFile(const std::vector<UsrGame>& games, uint32_t encoding = 0x7355, const std::string& name = "Test database")
{
    std::string out = "R4 CheatCode";
    AppendU32(out, 0x100);
    out += name;
    out.resize(0x4C);
    AppendU32(out, encoding);
    out.resize(0x100);
    std::string blocks;
    size_t blocksAt = out.size() + 16 * (games.size() + 1);
    for (const UsrGame& game : games)
    {
        out += game.Code;
        AppendU32(out, game.Checksum);
        AppendU32(out, (uint32_t)(blocksAt + blocks.size()));
        AppendU32(out, 0);
        blocks += UsrGameBlock(game);
    }
    out += std::string(16, '\0');
    return out + blocks;
}

inline UsrGame SampleGame()
{
    return {"Sample Game", "ASME", 0x1234ABCD, {{"Lives", {{"Many lives", "Hold L", {0x94000130, 0xFCFF0000, 0x02000000, 99}}, {"One life", "", {0x02000000, 1}}}, true}},
        {{"Money", "All of it", {0x02000004, 0x000F423F}}}};
}

}
