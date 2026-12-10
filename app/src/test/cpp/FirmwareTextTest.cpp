// Host test for cleanFirmwareText in Configuration.h; it is not part of the Gradle build and exits 1 if a check fails.

#include <cstdio>
#include <string>
#include "Configuration.h"

using namespace MelonDSAndroid;

static int failures = 0;

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

static std::u16string clean(std::u16string text, size_t maxLength)
{
    text.resize(cleanFirmwareText(text.data(), text.size(), maxLength));
    return text;
}

static size_t cut(const std::u16string& text, size_t maxLength)
{
    return clean(text, maxLength).size();
}

static void testLimits()
{
    CHECK(cut(u"", FIRMWARE_NICKNAME_LENGTH) == 0);
    CHECK(cut(u"Ney", FIRMWARE_NICKNAME_LENGTH) == 3);
    CHECK(cut(u"0123456789", FIRMWARE_NICKNAME_LENGTH) == 10);
    CHECK(cut(u"0123456789ABC", FIRMWARE_NICKNAME_LENGTH) == 10);
    // Ten Japanese characters are ten code units, not the 30 bytes UTF-8 needs
    CHECK(cut(u"ねいとてねいとてねい", FIRMWARE_NICKNAME_LENGTH) == 10);
    CHECK(cut(u"ねいとてねいとてねいと", FIRMWARE_NICKNAME_LENGTH) == 10);
    CHECK(cut(u"abcdefghijklmnopqrstuvwxyz0123", FIRMWARE_MESSAGE_LENGTH) == 26);
}

static void testSurrogatePairs()
{
    // U+1F600 is the pair D83D DE00
    std::u16string emoji = u"\U0001F600";
    CHECK(emoji.size() == 2);

    // The pair at units 9 and 10 doesn't fit: its high half is dropped
    CHECK(cut(u"012345678" + emoji, FIRMWARE_NICKNAME_LENGTH) == 9);
    // The pair at units 8 and 9 fits whole
    CHECK(cut(u"01234567" + emoji, FIRMWARE_NICKNAME_LENGTH) == 10);
    CHECK(cut(u"01234567" + emoji + u"x", FIRMWARE_NICKNAME_LENGTH) == 10);
    // Five pairs fill ten units; a sixth is cut off whole
    CHECK(cut(emoji + emoji + emoji + emoji + emoji, FIRMWARE_NICKNAME_LENGTH) == 10);
    CHECK(cut(emoji + emoji + emoji + emoji + emoji + emoji, FIRMWARE_NICKNAME_LENGTH) == 10);
    CHECK(cut(u"0" + emoji + emoji + emoji + emoji + emoji, FIRMWARE_NICKNAME_LENGTH) == 9);
    // A lone high surrogate is dropped even without a cut
    CHECK(cut(u"a" + std::u16string(1, u'\xD83D'), FIRMWARE_NICKNAME_LENGTH) == 1);
    CHECK(cut(std::u16string(1, u'\xD83D'), FIRMWARE_NICKNAME_LENGTH) == 0);
}

static void testInvalidUnits()
{
    std::u16string high(1, u'\xD83D');
    std::u16string low(1, u'\xDE00');
    // Two lone high surrogates in a row: neither is kept
    CHECK(clean(u"a" + high + high, FIRMWARE_NICKNAME_LENGTH) == u"a");
    CHECK(clean(u"a" + high + high + u"b", FIRMWARE_NICKNAME_LENGTH) == u"ab");
    // A high surrogate before a full pair is dropped, the pair kept
    CHECK(clean(high + high + low, FIRMWARE_NICKNAME_LENGTH) == high + low);
    // Lone low surrogates, first or after a pair
    CHECK(clean(low + u"a", FIRMWARE_NICKNAME_LENGTH) == u"a");
    CHECK(clean(high + low + low, FIRMWARE_NICKNAME_LENGTH) == high + low);
    // Embedded and trailing U+0000 are dropped
    CHECK(clean(std::u16string(u"ab\0cd", 5), FIRMWARE_NICKNAME_LENGTH) == u"abcd");
    CHECK(clean(std::u16string(u"\0\0", 2), FIRMWARE_NICKNAME_LENGTH) == u"");
    // Units past the limit don't move in after a drop
    CHECK(clean(std::u16string(u"\0" u"0123456789", 11), FIRMWARE_NICKNAME_LENGTH) == u"012345678");
}

int main()
{
    testLimits();
    testSurrogatePairs();
    testInvalidUnits();

    if (failures == 0)
        std::printf("All firmware text tests passed\n");
    return failures == 0 ? 0 : 1;
}
