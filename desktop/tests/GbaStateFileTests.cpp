// The app's GBA save state file (GbaStateFile): what it writes reads back, and a wrong or broken file is refused
#include <cstdint>
#include <cstring>
#include <vector>

#include "GbaStateFile.h"
#include "Test.h"

using namespace MelonDSAndroid;

namespace Tests
{

// A file with a state of [coreLength] bytes of 0x11 and a save of [saveLength] bytes of 0x22
static std::vector<uint8_t> MakeFile(uint32_t coreLength, uint32_t saveLength)
{
    std::vector<uint8_t> file(GbaStateFile::fileSize(coreLength, saveLength));
    GbaStateFile::writeHeader(file.data(), file.size(), coreLength, saveLength);
    memset(file.data() + GbaStateFile::HEADER_SIZE, 0x11, coreLength);
    memset(file.data() + GbaStateFile::HEADER_SIZE + coreLength, 0x22, saveLength);
    return file;
}

TEST(GbaStateFile, whatIsWrittenReadsBack)
{
    std::vector<uint8_t> file = MakeFile(1000, 300);
    GbaStateFile::Sections sections;

    CHECK(GbaStateFile::read(file.data(), file.size(), sections));
    CHECK(sections.core == file.data() + GbaStateFile::HEADER_SIZE);
    CHECK_EQ(1000, (int) sections.coreLength);
    CHECK(sections.save == sections.core + 1000);
    CHECK_EQ(300, (int) sections.saveLength);
    CHECK_EQ(0x22, (int) sections.save[299]);
}

TEST(GbaStateFile, headerBytesAreFixed)
{
    std::vector<uint8_t> file = MakeFile(0x0102, 0x03);
    const uint8_t expected[] = {
        'M', 'L', 'G', 'B', 1, 0, 2, 0,
        'C', 'O', 'R', 'E', 32, 0, 0, 0, 0x02, 0x01, 0, 0,
        'S', 'A', 'V', 'E', 0x22, 0x01, 0, 0, 0x03, 0, 0, 0,
    };

    CHECK_EQ((int) sizeof(expected), (int) GbaStateFile::HEADER_SIZE);
    CHECK(memcmp(expected, file.data(), sizeof(expected)) == 0);
}

TEST(GbaStateFile, emptySaveReadsAsNone)
{
    std::vector<uint8_t> file = MakeFile(64, 0);
    GbaStateFile::Sections sections;

    CHECK(GbaStateFile::read(file.data(), file.size(), sections));
    CHECK(sections.save == nullptr);
    CHECK_EQ(0, (int) sections.saveLength);
}

TEST(GbaStateFile, writeRefusesASmallBuffer)
{
    std::vector<uint8_t> buffer(GbaStateFile::fileSize(100, 10));

    CHECK(GbaStateFile::writeHeader(buffer.data(), buffer.size(), 100, 10));
    CHECK(!GbaStateFile::writeHeader(buffer.data(), buffer.size() - 1, 100, 10));
    CHECK(!GbaStateFile::writeHeader(buffer.data(), GbaStateFile::HEADER_SIZE - 1, 0, 0));
    CHECK(!GbaStateFile::writeHeader(buffer.data(), buffer.size(), 0xFFFFFFFF, 0xFFFFFFFF));
}

TEST(GbaStateFile, wrongMagicIsRefused)
{
    std::vector<uint8_t> file = MakeFile(64, 8);
    GbaStateFile::Sections sections;

    // A DS state starts with MELN
    memcpy(file.data(), "MELN", 4);
    CHECK(!GbaStateFile::read(file.data(), file.size(), sections));
    CHECK(sections.core == nullptr);
}

TEST(GbaStateFile, otherVersionIsRefused)
{
    std::vector<uint8_t> file = MakeFile(64, 8);
    GbaStateFile::Sections sections;

    file[4] = 2;
    CHECK(!GbaStateFile::read(file.data(), file.size(), sections));
    file[4] = 0;
    CHECK(!GbaStateFile::read(file.data(), file.size(), sections));
}

TEST(GbaStateFile, truncatedFileIsRefused)
{
    std::vector<uint8_t> file = MakeFile(64, 8);
    GbaStateFile::Sections sections;

    for (size_t size : { (size_t) 0, (size_t) 3, (size_t) 8, GbaStateFile::HEADER_SIZE - 1, file.size() - 1 })
        CHECK(!GbaStateFile::read(file.data(), size, sections));
}

TEST(GbaStateFile, sectionOutsideTheFileIsRefused)
{
    std::vector<uint8_t> file = MakeFile(64, 8);
    GbaStateFile::Sections sections;

    // The save's offset pushed to the end of the file, then past the 32-bit range
    file[GbaStateFile::PREFIX_SIZE + GbaStateFile::TABLE_ENTRY_SIZE + 4] = (uint8_t) file.size();
    CHECK(!GbaStateFile::read(file.data(), file.size(), sections));
    memset(file.data() + GbaStateFile::PREFIX_SIZE + GbaStateFile::TABLE_ENTRY_SIZE + 4, 0xFF, 8);
    CHECK(!GbaStateFile::read(file.data(), file.size(), sections));
}

TEST(GbaStateFile, tooManySectionsAreRefused)
{
    std::vector<uint8_t> file(GbaStateFile::PREFIX_SIZE + 17 * GbaStateFile::TABLE_ENTRY_SIZE, 0);
    memcpy(file.data(), "MLGB", 4);
    file[4] = 1;
    file[6] = 17;
    GbaStateFile::Sections sections;

    CHECK(!GbaStateFile::read(file.data(), file.size(), sections));
}

TEST(GbaStateFile, missingStateIsRefused)
{
    std::vector<uint8_t> file = MakeFile(64, 8);
    GbaStateFile::Sections sections;

    // The state's entry renamed to an id this version does not know
    memcpy(file.data() + GbaStateFile::PREFIX_SIZE, "RACH", 4);
    CHECK(!GbaStateFile::read(file.data(), file.size(), sections));
}

TEST(GbaStateFile, unknownSectionIsSkipped)
{
    // A later file: a third section after the two this version writes
    std::vector<uint8_t> file(GbaStateFile::PREFIX_SIZE + 3 * GbaStateFile::TABLE_ENTRY_SIZE + 64 + 8 + 4, 0);
    const uint8_t header[] = {
        'M', 'L', 'G', 'B', 1, 0, 3, 0,
        'C', 'O', 'R', 'E', 44, 0, 0, 0, 64, 0, 0, 0,
        'S', 'A', 'V', 'E', 108, 0, 0, 0, 8, 0, 0, 0,
        'R', 'A', 'C', 'H', 116, 0, 0, 0, 4, 0, 0, 0,
    };
    memcpy(file.data(), header, sizeof(header));
    GbaStateFile::Sections sections;

    CHECK(GbaStateFile::read(file.data(), file.size(), sections));
    CHECK(sections.core == file.data() + 44);
    CHECK_EQ(64, (int) sections.coreLength);
    CHECK(sections.save == file.data() + 108);
    CHECK_EQ(8, (int) sections.saveLength);
}

}
