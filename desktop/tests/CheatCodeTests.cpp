// Action Replay codes: their shape in the form, which ones the core may get, and the key that matches a ROM
#include "Test.h"

#include <string>

#include "cheats/CheatCode.h"

using namespace Frontend;

TEST(CheatCode, theFormGroupsWhatIsTyped)
{
    CHECK(FormatCheatCode("") == "");
    CHECK(FormatCheatCode("0200abcd00000063") == "0200ABCD 00000063");
    CHECK(FormatCheatCode("0200ABCD 00000063\n12345678") == "0200ABCD 00000063\n12345678");
    // a pasted code without its line breaks, and with other characters in it
    CHECK(FormatCheatCode("0200ABCD 000000630200ABCE:00000001") == "0200ABCD 00000063\n0200ABCE 00000001");
    CHECK(FormatCheatCode("xyz 12-34") == "1234");
}

TEST(CheatCode, wordsAreReadInPairs)
{
    auto words = ParseCheatCode("0200ABCD 00000063\r\n  e2000000 00000000 ");
    CHECK(words.has_value());
    CHECK(words->size() == 4 && (*words)[0] == 0x0200ABCD && (*words)[1] == 0x63 && (*words)[2] == 0xE2000000);
}

TEST(CheatCode, whatIsNotACodeIsRefused)
{
    for (const char* text : {"", "  \n", "0200ABCD", "0200ABCD 00000063 12345678", "0200ABCD 63", "0200ABCD 000000631", "0200ABCG 00000063", "0x00ABCD 00000063"})
        CHECK(!ParseCheatCode(text).has_value());
}

TEST(CheatCode, dataPastTheEndIsRefused)
{
    // an E code copies as many bytes of the code as it says, eight to a pair
    CHECK(ParseCheatCode("E2000000 00000008 11111111 22222222").has_value());
    CHECK(ParseCheatCode("E2000000 00000009 11111111 22222222 33333333 44444444 02000000 00000001").has_value());
    CHECK(!ParseCheatCode("E2000000 00000009 11111111 22222222").has_value());
    CHECK(!ParseCheatCode("E2000000 FFFFFFFF 11111111 22222222").has_value());
    // the data isn't codes itself, whatever it looks like
    CHECK(ParseCheatCode("E2000000 00000008 E2000000 FFFFFFFF").has_value());
}

TEST(CheatCode, theFormSaysWhatIsWrong)
{
    std::string empty = CheatCodeProblem(""), shape = CheatCodeProblem("0200ABCD"), data = CheatCodeProblem("E2000000 00000009 11111111 22222222");
    CHECK(empty != shape && shape != data && data != empty);
    CHECK(shape.find("pairs of 8 digits") != std::string::npos && data.find("data") != std::string::npos);
    CHECK(CheatCodeProblem("0200ABCD 00000063") == nullptr);
}

TEST(CheatCode, aRomIsKnownByItsHeader)
{
    std::string header(ROM_HEADER_SIZE, '\0');
    header.replace(0x0C, 4, "ASME");
    auto rom = CheatRomFromHeader(header + "more", "Name");
    CHECK(rom.has_value());
    CHECK(rom->Name == "Name" && rom->GameCode == "ASME");
    // zlib's CRC32 of these bytes is 0x2BE6CE51; cheat databases have it inverted
    CHECK(rom->Checksum == "D41931AE");
    CHECK(!CheatRomFromHeader(header.substr(1), "Name").has_value());
}
