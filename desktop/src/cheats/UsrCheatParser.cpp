// usrcheat.dat, read as the app's UsrCheatDatabaseParser.kt does; the format is described in the core's ARDatabaseDAT.cpp
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>

#include "CheatParsers.h"
#include "CheatText.h"

namespace Frontend
{

namespace
{

constexpr std::string_view MAGIC = "R4 CheatCode";
constexpr size_t HEADER_SIZE = 0x100, NAME_AT = 0x10, NAME_SIZE = 0x3C, ENCODING_AT = 0x4C, ENTRY_SIZE = 16;
constexpr size_t MASTER_CODE_SIZE = 32;
constexpr uint32_t FLAG_FOLDER = 0x1000, FLAG_FOLDER_ONE_HOT = 0x1100;

// Reads a block of the file in order; once anything goes past its end, IsOk stays false and the rest reads as nothing.
class BlockReader
{
public:
    explicit BlockReader(std::string_view data) : Data(data) {}

    bool IsOk() const { return Ok; }
    size_t Position() const { return At; }
    size_t Left() const { return Data.size() - At; }

    std::string_view Bytes(size_t count)
    {
        if (!Ok || count > Left())
        {
            Ok = false;
            return {};
        }
        std::string_view bytes = Data.substr(At, count);
        At += count;
        return bytes;
    }

    uint32_t U32()
    {
        std::string_view bytes = Bytes(4);
        uint32_t value = 0;
        for (size_t i = 0; i < bytes.size(); i++)
            value |= (uint32_t)(unsigned char)bytes[i] << (8 * i);
        return value;
    }

    // up to a zero, which is read too
    std::string_view Text()
    {
        size_t end = Ok ? Data.find('\0', At) : std::string_view::npos;
        if (end == std::string_view::npos)
        {
            Ok = false;
            return {};
        }
        std::string_view text = Data.substr(At, end - At);
        At = end + 1;
        return text;
    }

    // to the next multiple of four from [start]
    void Align(size_t start) { (void)Bytes((4 - (At - start) % 4) % 4); }

private:
    std::string_view Data;
    size_t At = 0;
    bool Ok = true;
};

struct AddressEntry
{
    std::string GameCode, Checksum;
    size_t Offset;
};

CheatEncoding ReadEncoding(std::string_view header)
{
    switch ((unsigned char)header[ENCODING_AT] | (unsigned char)header[ENCODING_AT + 1] << 8)
    {
    case 0x53D5: return CheatEncoding::Gbk;
    case 0x53F5: return CheatEncoding::Big5;
    case 0x5375: return CheatEncoding::ShiftJis;
    default: return CheatEncoding::Utf8;
    }
}

std::string HexWords(BlockReader& reader, size_t count)
{
    std::string text;
    text.reserve(count * 9);
    char word[10];
    for (size_t i = 0; i < count; i++)
    {
        snprintf(word, sizeof(word), i ? " %08X" : "%08X", reader.U32());
        text += word;
    }
    return text;
}

class GameBlockParser
{
public:
    GameBlockParser(std::string_view block, CheatTextDecoder& decoder, const CheatLimits& limits) : Reader(block), Decoder(decoder), Limits(limits) {}

    // false when the block is damaged; a game without a name or cheats comes back without folders
    bool Parse(ParsedGame& game)
    {
        if (Reader.Left() == 0)
            return true;
        game.Rom.Name = Decoder.Decode(Reader.Text(), Limits.NameBytes);
        if (!Reader.IsOk() || game.Rom.Name.empty())
            return Reader.IsOk();
        Reader.Align(0);
        uint32_t itemCount = Reader.U32() & 0xFFFF;
        (void)Reader.Bytes(MASTER_CODE_SIZE);
        ParsedFolder root {game.Rom.Name, {}};
        for (uint32_t i = 0; i < itemCount && Reader.IsOk(); i++)
        {
            uint32_t item = Reader.U32(), flags = item >> 16;
            if (flags != FLAG_FOLDER && flags != FLAG_FOLDER_ONE_HOT)
            {
                ReadCheat(root);
                continue;
            }
            ParsedFolder folder;
            std::string description;
            ReadNames(folder.Name, description);
            for (uint32_t inFolder = item & 0xFFFF; inFolder > 0 && Reader.IsOk(); inFolder--, i++)
            {
                (void)Reader.U32();
                ReadCheat(folder);
            }
            if (!folder.Cheats.empty())
                game.Folders.push_back(std::move(folder));
        }
        if (!root.Cheats.empty())
            game.Folders.insert(game.Folders.begin(), std::move(root));
        return Reader.IsOk();
    }

private:
    void ReadNames(std::string& name, std::string& description)
    {
        size_t start = Reader.Position();
        std::string_view rawName = Reader.Text(), rawDescription = Reader.Text();
        Reader.Align(start);
        name = Decoder.Decode(rawName, Limits.NameBytes);
        description = Decoder.Decode(rawDescription, Limits.DescriptionBytes);
    }

    void ReadCheat(ParsedFolder& folder)
    {
        ParsedCheat cheat;
        ReadNames(cheat.Name, cheat.Description);
        size_t words = Reader.U32();
        if (words > Reader.Left() / 4)
        {
            // past the end: the block is damaged
            (void)Reader.Bytes(Reader.Left() + 1);
            return;
        }
        if (cheat.Name.empty() || words * 9 > Limits.CodeBytes)
        {
            (void)Reader.Bytes(words * 4);
            return;
        }
        cheat.Code = HexWords(Reader, words);
        folder.Cheats.push_back(std::move(cheat));
    }

    BlockReader Reader;
    CheatTextDecoder& Decoder;
    const CheatLimits& Limits;
};

// The games' list after the header, sorted by where their cheats are; none when it's damaged or has too many. [end] is where it ends.
std::optional<std::vector<AddressEntry>> ReadAddressBook(std::string_view file, size_t maxGames, size_t& end)
{
    std::vector<AddressEntry> entries;
    BlockReader reader(file.substr(HEADER_SIZE));
    while (true)
    {
        std::string_view code = reader.Bytes(4);
        uint32_t checksum = reader.U32(), offset = reader.U32();
        (void)reader.U32();
        if (!reader.IsOk() || entries.size() > maxGames)
            return std::nullopt;
        if (code == std::string_view("\0\0\0\0", 4) && checksum == 0 && offset == 0)
            break;
        std::array<char, 9> text;
        snprintf(text.data(), text.size(), "%08X", checksum);
        entries.push_back({std::string(code), text.data(), offset});
    }
    end = HEADER_SIZE + reader.Position();
    std::stable_sort(entries.begin(), entries.end(), [](const AddressEntry& a, const AddressEntry& b) { return a.Offset < b.Offset; });
    return entries;
}

}

CheatParseResult ParseUsrCheats(std::string_view file, const CheatGameSink& onGame, const CheatLimits& limits)
{
    CheatParseResult result;
    if (file.size() < HEADER_SIZE || file.substr(0, MAGIC.size()) != MAGIC)
    {
        result.Error = "it isn't a usrcheat.dat file that can be read";
        return result;
    }
    CheatTextDecoder decoder(ReadEncoding(file));
    std::string_view name = file.substr(NAME_AT, NAME_SIZE);
    result.DatabaseName = decoder.Decode(name.substr(0, name.find('\0')), limits.NameBytes);
    if (result.DatabaseName.empty())
        result.DatabaseName = "usrcheat.dat";

    size_t position = 0;
    std::optional<std::vector<AddressEntry>> entries = ReadAddressBook(file, limits.Games, position);
    result.Error = CHEAT_FILE_DAMAGED;
    if (!entries)
        return result;
    CheatFileCount count(limits);
    for (size_t i = 0; i < entries->size(); i++)
    {
        const AddressEntry& entry = (*entries)[i];
        // one that points into the list or into another game's cheats, which the app skips too
        if (entry.Offset < position)
            continue;
        if (entry.Offset >= file.size())
            return result;
        // each byte belongs to one game at most, so the whole costs no more than the file is long
        position = i + 1 < entries->size() ? std::min((*entries)[i + 1].Offset, file.size()) : file.size();
        ParsedGame game;
        game.Rom.GameCode = entry.GameCode;
        game.Rom.Checksum = entry.Checksum;
        if (!GameBlockParser(file.substr(entry.Offset, position - entry.Offset), decoder, limits).Parse(game))
            return result;
        if (game.Folders.empty())
            continue;
        // a game's own counts have 16 bits, so one can't have too many for the memory
        size_t cheats = 0;
        for (const ParsedFolder& folder : game.Folders)
            cheats += folder.Cheats.size();
        if (!count.AddGame() || !count.AddCheats(cheats))
        {
            result.Error = CHEAT_FILE_TOO_LARGE;
            return result;
        }
        if (!onGame(game, (float)position / (float)file.size()))
        {
            result.Error.clear();
            return result;
        }
    }
    result.Error.clear();
    result.IsOk = true;
    return result;
}

}
