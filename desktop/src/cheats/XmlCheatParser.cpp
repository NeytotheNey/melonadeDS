// The XML cheat databases (<codelist>, <game>, <folder>, <cheat>), which the app reads with XmlCheatDatabaseSAXHandler.kt
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "CheatParsers.h"
#include "CheatText.h"
#include "XmlReader.h"

namespace Frontend
{

namespace
{

constexpr std::string_view BLANKS = " \t\r\n";

CheatEncoding EncodingFor(std::string_view name)
{
    std::string lower;
    for (char c : name)
        lower += (char)tolower((unsigned char)c);
    if (lower == "gbk" || lower == "gb2312")
        return CheatEncoding::Gbk;
    if (lower == "big5")
        return CheatEncoding::Big5;
    if (lower == "shift_jis" || lower == "shift-jis" || lower == "sjis" || lower == "windows-31j")
        return CheatEncoding::ShiftJis;
    if (lower == "iso-8859-1" || lower == "windows-1252")
        return CheatEncoding::Latin1;
    return CheatEncoding::Utf8;
}

// [text] without what's in parentheses, which is usually the database's version
std::string WithoutParentheses(const std::string& text)
{
    std::string name;
    size_t at = 0;
    while (at < text.size())
    {
        size_t open = text.find('(', at), close = open == std::string::npos ? open : text.find(')', open);
        if (close == std::string::npos)
            break;
        name += text.substr(at, open - at);
        at = close + 1;
    }
    name += text.substr(at);
    size_t start = name.find_first_not_of(BLANKS);
    return start == std::string::npos ? "" : name.substr(start, name.find_last_not_of(BLANKS) - start + 1);
}

// "ABCE 12345678"
bool ReadGameId(const std::string& text, CheatRom& rom)
{
    size_t blank = text.find_first_of(BLANKS);
    size_t start = blank == std::string::npos ? blank : text.find_first_not_of(BLANKS, blank);
    if (start == std::string::npos)
        return false;
    rom.GameCode = text.substr(0, blank);
    rom.Checksum = text.substr(start, text.find_first_of(BLANKS, start) - start);
    std::transform(rom.Checksum.begin(), rom.Checksum.end(), rom.Checksum.begin(), [](unsigned char c) { return (char)toupper(c); });
    return rom.GameCode.size() == 4 && rom.Checksum.size() == 8;
}

class XmlCheatFile
{
public:
    XmlCheatFile(std::string_view file, const CheatGameSink& onGame, const CheatLimits& limits)
        : Size(file.size()), Reader(file), Decoder(EncodingFor(Reader.Encoding())), OnGame(onGame), Limits(limits), Count(limits)
    {
    }

    CheatParseResult Parse()
    {
        while (true)
        {
            XmlReader::Token token = Reader.Next();
            if (token == XmlReader::Token::Done)
            {
                Result.IsOk = IsCodeList;
                Result.Error = IsCodeList ? "" : "it isn't a cheat database";
                return Result;
            }
            if (token == XmlReader::Token::Bad)
            {
                Result.Error = CHEAT_FILE_DAMAGED;
                return Result;
            }
            if (token == XmlReader::Token::Text)
                Text += Reader.Text();
            else if (token == XmlReader::Token::Start)
                StartElement();
            else if (!EndElement())
                return Result;
        }
    }

private:
    // the element just ended was in a <[parent]>
    bool IsIn(std::string_view parent) const { return !Reader.Path().empty() && Reader.Path().back() == parent; }

    void StartElement()
    {
        Text.clear();
        std::string_view name = Reader.Name();
        size_t depth = Reader.Path().size();
        if (depth == 1)
            IsCodeList = name == "codelist";
        else if (!IsCodeList)
            return;
        else if (depth == 2 && name == "game")
        {
            Game = {};
            Root = {};
            HasGameId = false;
        }
        else if (name == "folder")
            EndFolder();
        else if (name == "cheat")
        {
            Entry = {};
            HasCode = false;
        }
    }

    // false stops: the file has too much in it, or the caller doesn't want more
    bool EndElement()
    {
        std::string_view name = Reader.Name();
        if (!IsCodeList)
            return true;
        if (name == "game" && IsIn("codelist"))
            return EndGame();
        if (name == "folder")
            EndFolder();
        else if (name == "cheat")
        {
            if (!EndCheat())
                return false;
        }
        else if (name == "name")
            EndName();
        else if (name == "gameid" && IsIn("game"))
            HasGameId = ReadGameId(Decoder.Decode(Text, Limits.NameBytes), Game.Rom);
        else if (name == "note" && IsIn("cheat"))
            Entry.Description = Decoder.Decode(Text, Limits.DescriptionBytes);
        else if (name == "codes" && IsIn("cheat") && Text.size() <= Limits.CodeBytes)
        {
            Entry.Code = Decoder.Decode(Text, Limits.CodeBytes);
            HasCode = !Entry.Code.empty();
        }
        Text.clear();
        return true;
    }

    void EndName()
    {
        std::string name = Decoder.Decode(Text, Limits.NameBytes);
        if (IsIn("codelist"))
            Result.DatabaseName = WithoutParentheses(name);
        else if (IsIn("game"))
            Game.Rom.Name = name;
        else if (IsIn("folder"))
            Folder.Name = name;
        else if (IsIn("cheat"))
            Entry.Name = name;
    }

    // counted here, as a single game can have the whole file's cheats
    bool EndCheat()
    {
        if (!Entry.Name.empty() && HasCode)
        {
            if (!Count.AddCheats(1))
            {
                Result.Error = CHEAT_FILE_TOO_LARGE;
                return false;
            }
            (IsIn("folder") ? Folder : Root).Cheats.push_back(std::move(Entry));
        }
        Entry = {};
        return true;
    }

    void EndFolder()
    {
        if (Folder.Name.empty())
            Folder.Name = Game.Rom.Name;
        if (!Folder.Cheats.empty())
            Game.Folders.push_back(std::move(Folder));
        Folder = {};
    }

    bool EndGame()
    {
        // cheats outside a folder go into one with the game's name, as those of a usrcheat.dat
        if (!Root.Cheats.empty())
        {
            Root.Name = Game.Rom.Name;
            Game.Folders.insert(Game.Folders.begin(), std::move(Root));
        }
        bool goesOn = true;
        if (HasGameId && !Game.Rom.Name.empty() && !Game.Folders.empty())
        {
            if (!Count.AddGame())
            {
                Result.Error = CHEAT_FILE_TOO_LARGE;
                return false;
            }
            goesOn = OnGame(Game, (float)Reader.Position() / (float)Size);
        }
        Game = {};
        Root = {};
        return goesOn;
    }

    size_t Size;
    XmlReader Reader;
    CheatTextDecoder Decoder;
    const CheatGameSink& OnGame;
    const CheatLimits& Limits;
    CheatFileCount Count;
    CheatParseResult Result;
    std::string Text;
    ParsedGame Game;
    ParsedFolder Root, Folder;
    ParsedCheat Entry;
    bool IsCodeList = false, HasGameId = false, HasCode = false;
};

}

CheatParseResult ParseXmlCheats(std::string_view file, const CheatGameSink& onGame, const CheatLimits& limits)
{
    return XmlCheatFile(file, onGame, limits).Parse();
}

}
