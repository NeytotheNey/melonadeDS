// The cheat files' parsers: what they read, and that a damaged or hostile file only gives an error
#include "Test.h"

#include <string>
#include <vector>

#include "cheats/CheatParsers.h"
#include "cheats/CheatText.h"
#include "CheatTestFiles.h"

using namespace Frontend;

namespace Tests
{

namespace
{

struct Parsed
{
    CheatParseResult Result;
    std::vector<ParsedGame> Games;
};

template <class Parser>
Parsed Parse(Parser parser, const std::string& file, const CheatLimits& limits = {})
{
    Parsed parsed;
    parsed.Result = parser(file, [&](const ParsedGame& game, float progress)
    {
        parsed.Games.push_back(game);
        return progress >= 0 && progress <= 1;
    }, limits);
    return parsed;
}

const std::string XML = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE codelist [ <!ENTITY a "b"> ]>
<!-- a <comment> -->
<codelist>
  <name>Some list (v1.2)</name>
  <game>
    <name>Tom &amp; Jerry &#233;</name>
    <gameid>ATJE 0a1b2c3d</gameid>
    <date/>
    <folder>
      <name>Lives</name>
      <allowedon>1</allowedon>
      <cheat><name>Many</name><note> </note><codes>02000000 00000063</codes></cheat>
      <cheat><name>One</name><note a=">">Only <![CDATA[<one>]]></note><codes>02000000
 00000001</codes></cheat>
      <cheat><name>Without a code</name></cheat>
    </folder>
    <folder><name>Empty</name></folder>
    <cheat><name>Loose</name><codes>02000004 00000001</codes></cheat>
  </game>
  <game><name>No id</name><folder><name>x</name><cheat><name>y</name><codes>02000000 00000001</codes></cheat></folder></game>
</codelist>
)";

}

TEST(UsrCheats, foldersAndLooseCheatsAreRead)
{
    UsrGame second {"Second", "BSEE", 1, {}, {{"Only", "", {0x02000000, 2}}}};
    Parsed parsed = Parse(ParseUsrCheats, UsrFile({SampleGame(), second}));
    CHECK(parsed.Result.IsOk && parsed.Result.Error.empty());
    CHECK(parsed.Result.DatabaseName == "Test database");
    CHECK(parsed.Games.size() == 2);
    const ParsedGame& game = parsed.Games[0];
    CHECK(game.Rom.Name == "Sample Game" && game.Rom.GameCode == "ASME" && game.Rom.Checksum == "1234ABCD");
    // the loose ones first, in a folder with the game's name
    CHECK(game.Folders.size() == 2 && game.Folders[0].Name == "Sample Game" && game.Folders[1].Name == "Lives");
    CHECK(game.Folders[0].Cheats.size() == 1 && game.Folders[0].Cheats[0].Code == "02000004 000F423F");
    CHECK(game.Folders[1].Cheats.size() == 2);
    const ParsedCheat& cheat = game.Folders[1].Cheats[0];
    CHECK(cheat.Name == "Many lives" && cheat.Description == "Hold L" && cheat.Code == "94000130 FCFF0000 02000000 00000063");
    CHECK(parsed.Games[1].Rom.Checksum == "00000001");
}

TEST(UsrCheats, theHeaderNamesTheEncoding)
{
    UsrGame game {"\x83\x7c\x83\x50", "ASMJ", 1, {}, {{"\x93\xfa", "", {0, 0}}}};
    CHECK(Parse(ParseUsrCheats, UsrFile({game}, 0x5375)).Games[0].Rom.Name == "\xe3\x83\x9d\xe3\x82\xb1");
    game = {"\xce\xd2", "ASMC", 1, {}, {{"\xc4\xe3", "", {0, 0}}}};
    CHECK(Parse(ParseUsrCheats, UsrFile({game}, 0x53D5)).Games[0].Rom.Name == "\xe6\x88\x91");
    game = {"\xa7\xda", "ASMT", 1, {}, {{"\xa7\x41", "", {0, 0}}}};
    Parsed parsed = Parse(ParseUsrCheats, UsrFile({game}, 0x53F5));
    CHECK(parsed.Games[0].Rom.Name == "\xe6\x88\x91" && parsed.Games[0].Folders[0].Cheats[0].Name == "\xe4\xbd\xa0");
    // not UTF-8, though the file says so
    game = {"A\xff" "B", "ASME", 1, {}, {{"x", "", {0, 0}}}};
    CHECK(Parse(ParseUsrCheats, UsrFile({game})).Games[0].Rom.Name == "A\xef\xbf\xbd" "B");
}

TEST(UsrCheats, everyCutOffFileIsAnError)
{
    std::string file = UsrFile({SampleGame(), SampleGame()});
    for (size_t size = 0; size < file.size(); size++)
        CHECK(!Parse(ParseUsrCheats, file.substr(0, size)).Result.IsOk);
    CHECK(Parse(ParseUsrCheats, file).Result.IsOk);
}

TEST(UsrCheats, anyWrongByteIsSurvived)
{
    std::string file = UsrFile({SampleGame(), SampleGame()});
    for (size_t at = 0; at < file.size(); at++)
    {
        for (char value : {'\0', '\x7f', '\xff'})
        {
            std::string changed = file;
            changed[at] = value;
            Parsed parsed = Parse(ParseUsrCheats, changed);
            CHECK(parsed.Result.IsOk == parsed.Result.Error.empty());
        }
    }
}

TEST(UsrCheats, sizesFromTheFileAreNotTrusted)
{
    // a code of four billion words
    std::string file = UsrFile({{"G", "ASME", 1, {}, {{"C", "", {}}}}});
    file.replace(file.size() - 4, 4, "\xff\xff\xff\xff");
    CHECK(!Parse(ParseUsrCheats, file).Result.IsOk);
    // a game list without an end, and games that are all at the same place
    std::string entry = "ASME" + std::string("\x01\0\0\0", 4) + std::string("\0\x10\0\0", 4) + std::string(4, '\0');
    std::string list = UsrFile({}).substr(0, 0x100);
    for (int i = 0; i < 1000; i++)
        list += entry;
    CHECK(!Parse(ParseUsrCheats, list).Result.IsOk);
    // more of everything than the limits have
    CheatLimits limits;
    limits.Games = 1;
    CHECK(!Parse(ParseUsrCheats, UsrFile({SampleGame(), SampleGame()}), limits).Result.IsOk);
    limits = {};
    limits.Cheats = 2;
    CHECK(Parse(ParseUsrCheats, UsrFile({SampleGame()}), limits).Result.Error == CHEAT_FILE_TOO_LARGE);
    limits = {};
    limits.NameBytes = 6;
    CHECK(Parse(ParseUsrCheats, UsrFile({SampleGame()}), limits).Games[0].Rom.Name == "Sample");
}

TEST(UsrCheats, anotherFileIsRefused)
{
    CHECK(!Parse(ParseUsrCheats, "").Result.IsOk);
    CHECK(!Parse(ParseUsrCheats, std::string(4096, 'x')).Result.IsOk);
}

TEST(XmlCheats, foldersAndLooseCheatsAreRead)
{
    Parsed parsed = Parse(ParseXmlCheats, XML);
    CHECK(parsed.Result.IsOk);
    CHECK(parsed.Result.DatabaseName == "Some list");
    // the game without an id can't match any
    CHECK(parsed.Games.size() == 1);
    const ParsedGame& game = parsed.Games[0];
    CHECK(game.Rom.Name == "Tom & Jerry \xc3\xa9" && game.Rom.GameCode == "ATJE" && game.Rom.Checksum == "0A1B2C3D");
    CHECK(game.Folders.size() == 2 && game.Folders[0].Name == game.Rom.Name && game.Folders[1].Name == "Lives");
    CHECK(game.Folders[1].Cheats.size() == 2);
    CHECK(game.Folders[1].Cheats[0].Description.empty() && game.Folders[1].Cheats[0].Code == "02000000 00000063");
    CHECK(game.Folders[1].Cheats[1].Description == "Only <one>");
}

TEST(XmlCheats, everyCutOffFileIsAnError)
{
    for (size_t size = 0; size < XML.rfind("</codelist>") + 11; size++)
        CHECK(!Parse(ParseXmlCheats, XML.substr(0, size)).Result.IsOk);
}

TEST(XmlCheats, damagedAndHostileFilesAreErrors)
{
    std::string deep;
    for (int i = 0; i < 100000; i++)
        deep += "<a>";
    for (const std::string& file : {std::string(), std::string("text"), std::string("<html></html>"), std::string("<codelist><game></codelist></game>"),
             std::string("<codelist></codelist><codelist></codelist>"), std::string("<codelist>") + deep, std::string("<codelist a=\"></codelist>"),
             std::string("<!DOCTYPE x [ <!ENTITY a \"&a;&a;\"> "), std::string(100000, '<')})
        CHECK(!Parse(ParseXmlCheats, file).Result.IsOk);
    CheatLimits limits;
    limits.Cheats = 2;
    CHECK(Parse(ParseXmlCheats, XML, limits).Result.Error == CHEAT_FILE_TOO_LARGE);
    // at the cheat that's too many, not at its game's end, which this file doesn't have
    CHECK(Parse(ParseXmlCheats, XML.substr(0, XML.find("Loose") + 60), limits).Result.Error == CHEAT_FILE_TOO_LARGE);
}

TEST(XmlCheats, unknownEntitiesStayText)
{
    Parsed parsed = Parse(ParseXmlCheats, "<codelist><name>a &foo; &#0; &#x110000; & b</name></codelist>");
    CHECK(parsed.Result.IsOk && parsed.Result.DatabaseName == "a &foo; &#0; &#x110000; & b");
}

TEST(CheatText, isCutBetweenCharacters)
{
    CheatTextDecoder decoder(CheatEncoding::Utf8);
    CHECK(decoder.Decode("  \r\n ab \t", 10) == "ab");
    CHECK(decoder.Decode("a\xe3\x83\x9d", 3) == "a");
    CHECK(decoder.Decode("a\xe3\x83\x9d", 4) == "a\xe3\x83\x9d");
    CHECK(decoder.Decode("\xed\xa0\x80", 20) == "\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd");
}

}
