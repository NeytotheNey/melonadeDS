#ifndef GBASTATEFILE_H
#define GBASTATEFILE_H

#include <cstddef>
#include <cstdint>

namespace MelonDSAndroid::GbaStateFile
{

// Layout (code-notes.md, "GBA core"): magic, version, section count, the section table, then the sections; all numbers little endian
constexpr uint16_t VERSION = 1;
// Magic, version and section count
constexpr size_t PREFIX_SIZE = 8;
// Id, offset from the file start, length
constexpr size_t TABLE_ENTRY_SIZE = 12;
// A file with more is refused, which bounds the table walk
constexpr size_t MAX_SECTIONS = 16;
// The four sections this version writes: the mGBA state, the save memory, the RetroAchievements progress, and an empty one that marks the save as whole
constexpr size_t HEADER_SIZE = PREFIX_SIZE + 4 * TABLE_ENTRY_SIZE;

/** Bytes a file takes with an mGBA state, a save memory and achievement progress of these lengths. */
constexpr size_t fileSize(size_t coreLength, size_t saveLength, size_t progressLength) { return HEADER_SIZE + coreLength + saveLength + progressLength; }

/** Writes the header for a state of [coreLength] bytes at HEADER_SIZE, then a save and progress of these lengths; false if it does not fit [size]. */
bool writeHeader(uint8_t* buffer, size_t size, uint32_t coreLength, uint32_t saveLength, uint32_t progressLength);

struct Sections
{
    const uint8_t* core = nullptr;
    size_t coreLength = 0;
    // Null with length 0 when the file has no save memory
    const uint8_t* save = nullptr;
    size_t saveLength = 0;
    // Null with length 0 when the file has no achievement progress, as a file from before RetroAchievements
    const uint8_t* progress = nullptr;
    size_t progressLength = 0;
    // The save has all the game had. Without it (2.0.0 and before) it can be only the part of a chip mGBA didn't know the size of yet
    bool isSaveWhole = false;
};

/** Finds the sections of a file; false for a wrong magic or version, a missing state, or a table that points outside the file. */
bool read(const uint8_t* data, size_t size, Sections& sections);

}

#endif //GBASTATEFILE_H
