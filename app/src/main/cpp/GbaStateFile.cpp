#include "GbaStateFile.h"

namespace MelonDSAndroid::GbaStateFile
{

static constexpr uint8_t MAGIC[4] = { 'M', 'L', 'G', 'B' };
static constexpr uint8_t CORE_ID[4] = { 'C', 'O', 'R', 'E' };
static constexpr uint8_t SAVE_ID[4] = { 'S', 'A', 'V', 'E' };
static constexpr uint8_t PROGRESS_ID[4] = { 'R', 'C', 'H', 'V' };
static constexpr uint8_t WHOLE_ID[4] = { 'W', 'H', 'O', 'L' };

static void putId(uint8_t* out, const uint8_t (&id)[4])
{
    for (int i = 0; i < 4; i++)
        out[i] = id[i];
}

static bool isId(const uint8_t* in, const uint8_t (&id)[4])
{
    return in[0] == id[0] && in[1] == id[1] && in[2] == id[2] && in[3] == id[3];
}

static void put16(uint8_t* out, uint16_t value)
{
    out[0] = (uint8_t) value;
    out[1] = (uint8_t) (value >> 8);
}

static void put32(uint8_t* out, uint32_t value)
{
    for (int i = 0; i < 4; i++)
        out[i] = (uint8_t) (value >> (i * 8));
}

static uint16_t get16(const uint8_t* in)
{
    return (uint16_t) (in[0] | (in[1] << 8));
}

static uint32_t get32(const uint8_t* in)
{
    return (uint32_t) in[0] | ((uint32_t) in[1] << 8) | ((uint32_t) in[2] << 16) | ((uint32_t) in[3] << 24);
}

bool writeHeader(uint8_t* buffer, size_t size, uint32_t coreLength, uint32_t saveLength, uint32_t progressLength)
{
    if (size < HEADER_SIZE || size - HEADER_SIZE < coreLength || size - HEADER_SIZE - coreLength < saveLength
        || size - HEADER_SIZE - coreLength - saveLength < progressLength)
        return false;

    putId(buffer, MAGIC);
    put16(buffer + 4, VERSION);
    put16(buffer + 6, 4);

    uint8_t* entry = buffer + PREFIX_SIZE;
    putId(entry, CORE_ID);
    put32(entry + 4, (uint32_t) HEADER_SIZE);
    put32(entry + 8, coreLength);

    entry += TABLE_ENTRY_SIZE;
    putId(entry, SAVE_ID);
    put32(entry + 4, (uint32_t) HEADER_SIZE + coreLength);
    put32(entry + 8, saveLength);

    entry += TABLE_ENTRY_SIZE;
    putId(entry, PROGRESS_ID);
    put32(entry + 4, (uint32_t) HEADER_SIZE + coreLength + saveLength);
    put32(entry + 8, progressLength);

    entry += TABLE_ENTRY_SIZE;
    putId(entry, WHOLE_ID);
    put32(entry + 4, (uint32_t) HEADER_SIZE);
    put32(entry + 8, 0);
    return true;
}

bool read(const uint8_t* data, size_t size, Sections& sections)
{
    sections = {};
    if (size < PREFIX_SIZE || !isId(data, MAGIC) || get16(data + 4) != VERSION)
        return false;

    size_t count = get16(data + 6);
    if (count > MAX_SECTIONS || size - PREFIX_SIZE < count * TABLE_ENTRY_SIZE)
        return false;

    for (size_t i = 0; i < count; i++)
    {
        const uint8_t* entry = data + PREFIX_SIZE + i * TABLE_ENTRY_SIZE;
        size_t offset = get32(entry + 4);
        size_t length = get32(entry + 8);
        if (offset > size || length > size - offset)
            return false;

        // Sections this version does not know are skipped, so a later one can add its own
        if (isId(entry, CORE_ID))
        {
            sections.core = data + offset;
            sections.coreLength = length;
        }
        else if (isId(entry, SAVE_ID) && length > 0)
        {
            sections.save = data + offset;
            sections.saveLength = length;
        }
        else if (isId(entry, PROGRESS_ID) && length > 0)
        {
            sections.progress = data + offset;
            sections.progressLength = length;
        }
        else if (isId(entry, WHOLE_ID))
        {
            sections.isSaveWhole = true;
        }
    }
    return sections.core != nullptr && sections.coreLength > 0;
}

}
