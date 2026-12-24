// What the library says about its games (the app's SidewaysNameTest, RomLibraryPresentationTest and RomSheetContentTest)
#include "Test.h"

#include "ui/LibraryText.h"

using namespace Ui;

namespace
{

// a line holds [width] bytes
WrappedTitle Wrap(const std::string& text, int lines, size_t width)
{
    return WrapTitle(text, lines, [width](const std::string& line) { return line.size() <= width; });
}

}

TEST(LibraryText, aSidewaysNameIsOneLineWithoutAccents)
{
    CHECK(SidewaysName("The Legend of Zelda: Phantom Hourglass") == "The Legend of Zelda: Phantom Hourglass");
    // a line break, a full-width space and a no-break space
    CHECK(SidewaysName(" Mario\n Kart\u3000DS\u00A0") == "Mario Kart DS");
    CHECK(SidewaysName(" ") == "");
    CHECK(SidewaysName("Pok\u00E9mon White") == "Pokemon White");
    CHECK(SidewaysName("Poke\u0301mon White") == "Pokemon White");
    CHECK(SidewaysName("\u0141\u00F3d\u017A \u00C6") == "\u0141odz \u00C6");
    CHECK(SidewaysName("\u30DD\u30B1\u30C3\u30C8\u3000\u30D6\u30E9\u30C3\u30AF") == "\u30DD\u30B1\u30C3\u30C8 \u30D6\u30E9\u30C3\u30AF");
    CHECK_EQ(200, (int)SidewaysName(std::string(5000, 'a')).size());
    // cut in the middle of a character
    CHECK(SidewaysName("ab\xE3\x83") == "ab\xE3\x83");
}

TEST(LibraryText, aGameWithoutAnIconGetsTheFirstLettersOfItsTitle)
{
    CHECK(TitleInitials("Comet Courier") == "CC");
    CHECK(TitleInitials("Starfall") == "St");
    CHECK(TitleInitials("  Leaf & the Tide") == "Lt");
    CHECK(TitleInitials("7") == "7");
    CHECK(TitleInitials("\U00020BB7\u5CF6\u7269\u8A9E") == "\U00020BB7\u5CF6");
    CHECK(TitleInitials(" !? ") == "!");
    CHECK(TitleInitials("") == "");
}

TEST(LibraryText, anAgeIsRoughlyWorded)
{
    constexpr int64_t HOUR = 60 * 60 * 1000, DAY = 24 * HOUR, NOW = 2000 * DAY;
    CHECK(RelativeAge(NOW, NOW) == "Just now");
    CHECK(RelativeAge(NOW + DAY, NOW) == "Just now");
    CHECK(RelativeAge(NOW - 23 * HOUR, NOW) == "23 h ago");
    CHECK(RelativeAge(NOW - DAY, NOW) == "Yesterday");
    CHECK(RelativeAge(NOW - 2 * DAY, NOW) == "2 days ago");
    CHECK(RelativeAge(NOW - 7 * DAY, NOW) == "Last week");
    CHECK(RelativeAge(NOW - 14 * DAY, NOW) == "2 weeks ago");
    CHECK(RelativeAge(NOW - 30 * DAY, NOW) == "Last month");
    CHECK(RelativeAge(NOW - 60 * DAY, NOW) == "2 months ago");
    CHECK(RelativeAge(NOW - 365 * DAY, NOW) == "Last year");
    CHECK(RelativeAge(NOW - 730 * DAY, NOW) == "2 years ago");
    CHECK(LastPlayedText(0) == "Not played");
}

TEST(LibraryText, playTimeIsInHoursAndMinutes)
{
    constexpr int64_t kMinute = 60 * 1000;
    CHECK(PlayTimeText(1) == "Under 1 min");
    CHECK(PlayTimeText(kMinute - 1) == "Under 1 min");
    CHECK(PlayTimeText(kMinute) == "1 min");
    CHECK(PlayTimeText(60 * kMinute - 1) == "59 min");
    CHECK(PlayTimeText(60 * kMinute) == "1 h 0 min");
    CHECK(PlayTimeText(1234 * 60 * kMinute + 5 * kMinute) == "1234 h 5 min");
}

TEST(LibraryText, aTitleBreaksAtSpaces)
{
    WrappedTitle title = Wrap("Advance Wars Dual Strike", 3, 12);
    CHECK(title.IsWhole);
    CHECK((title.Lines == std::vector<std::string> {"Advance Wars", "Dual Strike"}));
    CHECK((Wrap("", 2, 5).Lines == std::vector<std::string> {""}));
}

TEST(LibraryText, aTitleThatDoesNotFitEndsInAnEllipsis)
{
    WrappedTitle tooLong = Wrap("Advance Wars Dual Strike", 1, 12);
    CHECK(!tooLong.IsWhole);
    CHECK((tooLong.Lines == std::vector<std::string> {"Advance W\u2026"}));
    // a word is never broken
    WrappedTitle wide = Wrap("Pok\u00E9monasium", 3, 7);
    CHECK(!wide.IsWhole);
    CHECK((wide.Lines == std::vector<std::string> {"Pok\u2026"}));
    // not even the ellipsis fits
    CHECK((Wrap("abc", 1, 1).Lines == std::vector<std::string> {"\u2026"}));
}

TEST(LibraryText, japaneseBreaksBetweenItsLetters)
{
    WrappedTitle title = Wrap("\u592A\u9F13\u306E\u9054\u4EBADS", 3, 9);
    CHECK(title.IsWhole);
    CHECK((title.Lines == std::vector<std::string> {"\u592A\u9F13\u306E", "\u9054\u4EBADS"}));
}
