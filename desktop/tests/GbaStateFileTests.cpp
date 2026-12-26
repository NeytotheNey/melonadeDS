// The app's GBA save state file (GbaStateFile): what it writes reads back, and a wrong or broken file is refused
#include <cstdint>
#include <cstring>
#include <vector>

#include "GbaStateFile.h"
#include "Test.h"

using namespace MelonDSAndroid;

namespace Tests
{

// A file with a state of [coreLength] bytes of 0x11, a save of [saveLength] bytes of 0x22 and progress of [progressLength] bytes of 0x33
static std::vector<uint8_t> MakeFile(uint32_t coreLength, uint32_t saveLength, uint32_t progressLength = 0)
{
    std::vector<uint8_t> file(GbaStateFile::fileSize(coreLength, saveLength, progressLength));
    GbaStateFile::writeHeader(file.data(), file.size(), coreLength, saveLength, progressLength);
    memset(file.data() + GbaStateFile::HEADER_SIZE, 0x11, coreLength);
    memset(file.data() + GbaStateFile::HEADER_SIZE + coreLength, 0x22, saveLength);
    memset(file.data() + GbaStateFile::HEADER_SIZE + coreLength + saveLength, 0x33, progressLength);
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

TEST(GbaStateFile, onlyANewFileHasAWholeSave)
{
    std::vector<uint8_t> file = MakeFile(64, 8);
    GbaStateFile::Sections sections;

    CHECK(GbaStateFile::read(file.data(), file.size(), sections));
    CHECK(sections.isSaveWhole);
    // 2.0.0 writes no fourth section
    file[6] = 3;
    CHECK(GbaStateFile::read(file.data(), file.size(), sections));
    CHECK(!sections.isSaveWhole);
    CHECK_EQ(8, (int) sections.saveLength);
}

TEST(GbaStateFile, threeSectionsReadBack)
{
    std::vector<uint8_t> file = MakeFile(1000, 300, 50);
    GbaStateFile::Sections sections;

    CHECK(GbaStateFile::read(file.data(), file.size(), sections));
    CHECK_EQ(1000, (int) sections.coreLength);
    CHECK(sections.save == sections.core + 1000);
    CHECK_EQ(300, (int) sections.saveLength);
    CHECK(sections.progress == sections.save + 300);
    CHECK_EQ(50, (int) sections.progressLength);
    CHECK_EQ(0x33, (int) sections.progress[49]);
}

TEST(GbaStateFile, headerBytesAreFixed)
{
    std::vector<uint8_t> file = MakeFile(0x0102, 0x03, 0x04);
    const uint8_t expected[] = {
        'M', 'L', 'G', 'B', 1, 0, 4, 0,
        'C', 'O', 'R', 'E', 56, 0, 0, 0, 0x02, 0x01, 0, 0,
        'S', 'A', 'V', 'E', 0x3A, 0x01, 0, 0, 0x03, 0, 0, 0,
        'R', 'C', 'H', 'V', 0x3D, 0x01, 0, 0, 0x04, 0, 0, 0,
        'W', 'H', 'O', 'L', 56, 0, 0, 0, 0, 0, 0, 0,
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

TEST(GbaStateFile, emptyProgressReadsAsNone)
{
    std::vector<uint8_t> file = MakeFile(64, 8, 0);
    GbaStateFile::Sections sections;

    CHECK(GbaStateFile::read(file.data(), file.size(), sections));
    CHECK(sections.progress == nullptr);
    CHECK_EQ(0, (int) sections.progressLength);
}

TEST(GbaStateFile, oldTwoSectionFileReadsWithoutProgress)
{
    // A version 1 file from before RetroAchievements: CORE at 32, then SAVE
    std::vector<uint8_t> file(GbaStateFile::PREFIX_SIZE + 2 * GbaStateFile::TABLE_ENTRY_SIZE + 64 + 8, 0x11);
    const uint8_t header[] = {
        'M', 'L', 'G', 'B', 1, 0, 2, 0,
        'C', 'O', 'R', 'E', 32, 0, 0, 0, 64, 0, 0, 0,
        'S', 'A', 'V', 'E', 96, 0, 0, 0, 8, 0, 0, 0,
    };
    memcpy(file.data(), header, sizeof(header));
    GbaStateFile::Sections sections;

    CHECK(GbaStateFile::read(file.data(), file.size(), sections));
    CHECK(sections.core == file.data() + 32);
    CHECK_EQ(64, (int) sections.coreLength);
    CHECK(sections.save == file.data() + 96);
    CHECK_EQ(8, (int) sections.saveLength);
    CHECK(sections.progress == nullptr);
    CHECK_EQ(0, (int) sections.progressLength);
}

TEST(GbaStateFile, writeRefusesASmallBuffer)
{
    std::vector<uint8_t> buffer(GbaStateFile::fileSize(100, 10, 5));

    CHECK(GbaStateFile::writeHeader(buffer.data(), buffer.size(), 100, 10, 5));
    CHECK(!GbaStateFile::writeHeader(buffer.data(), buffer.size() - 1, 100, 10, 5));
    CHECK(!GbaStateFile::writeHeader(buffer.data(), GbaStateFile::HEADER_SIZE - 1, 0, 0, 0));
    CHECK(!GbaStateFile::writeHeader(buffer.data(), buffer.size(), 0xFFFFFFFF, 0xFFFFFFFF, 0));
    CHECK(!GbaStateFile::writeHeader(buffer.data(), buffer.size(), 100, 10, 0xFFFFFFFF));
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

TEST(GbaStateFile, progressOutsideTheFileIsRefused)
{
    std::vector<uint8_t> file = MakeFile(64, 8, 16);
    GbaStateFile::Sections sections;
    uint8_t* progressLength = file.data() + GbaStateFile::PREFIX_SIZE + 2 * GbaStateFile::TABLE_ENTRY_SIZE + 8;

    // One byte more than the file holds, then past the 32-bit range
    progressLength[0] = 17;
    CHECK(!GbaStateFile::read(file.data(), file.size(), sections));
    memset(progressLength, 0xFF, 4);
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
