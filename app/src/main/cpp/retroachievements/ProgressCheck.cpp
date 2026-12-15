#include "ProgressCheck.h"

#include <cstring>
#include "rcheevos/src/rhash/md5.h"

namespace MelonDSAndroid
{
namespace RetroAchievements
{

// rcheevos' progress format (runtime_progress.c): a marker, then chunks of id, length and data, each 4-byte aligned, the last one DONE
static constexpr uint32_t MARKER = 0x0A504152;
static constexpr uint32_t CHUNK_MEMREFS = 0x4645524D;
static constexpr uint32_t CHUNK_VARIABLES = 0x53524156;
static constexpr uint32_t CHUNK_ACHIEVEMENT = 0x56484341;
static constexpr uint32_t CHUNK_LEADERBOARD = 0x4452424C;
static constexpr uint32_t CHUNK_RICHPRESENCE = 0x48434952;
static constexpr uint32_t CHUNK_DONE = 0x454E4F44;
static constexpr size_t CHUNK_HEADER = 8;
static constexpr size_t MD5_SIZE = 16;
static constexpr size_t MEMREF_SIZE = 16;
// A variable's djb2, flags, value and prior, before any condition data
static constexpr size_t MIN_VARIABLE_SIZE = 16;
// rcheevos takes an unknown chunk of 64 KiB or more as damage
static constexpr size_t MAX_UNKNOWN_CHUNK = 0x10000;
// md5_append takes an int length
static constexpr size_t MAX_PROGRESS_SIZE = 0x7FFFFFFF;

static uint32_t get32(const uint8_t* in)
{
    return (uint32_t) in[0] | ((uint32_t) in[1] << 8) | ((uint32_t) in[2] << 16) | ((uint32_t) in[3] << 24);
}

// The least each chunk's reader takes before it follows the loaded set, so its fixed parts stay inside the chunk
static bool isChunkLengthValid(uint32_t id, const uint8_t* chunk, size_t length)
{
    switch (id)
    {
    case CHUNK_MEMREFS:
        // The reader takes the count from the length
        return length % MEMREF_SIZE == 0;
    case CHUNK_VARIABLES:
        // The reader loops over the stored count, so it must fit the chunk
        return length >= 4 && get32(chunk) <= (length - 4) / MIN_VARIABLE_SIZE;
    case CHUNK_ACHIEVEMENT:
        return length >= 4 + MD5_SIZE;
    case CHUNK_LEADERBOARD:
        return length >= 4 + MD5_SIZE + 4;
    case CHUNK_RICHPRESENCE:
        return length >= MD5_SIZE;
    case CHUNK_DONE:
        return length == MD5_SIZE;
    default:
        return length < MAX_UNKNOWN_CHUNK;
    }
}

bool isProgressWellFormed(const uint8_t* data, size_t size)
{
    if (!data || size < 4 + CHUNK_HEADER + MD5_SIZE || size > MAX_PROGRESS_SIZE || get32(data) != MARKER)
        return false;

    // The same header test as rcheevos' reader; every step moves on by at least a header, so the walk ends
    size_t offset = 4;
    while (offset + CHUNK_HEADER < size)
    {
        uint32_t id = get32(data + offset);
        size_t length = get32(data + offset + 4);
        size_t start = offset + CHUNK_HEADER;
        if (length % 4 != 0 || length > size - start || !isChunkLengthValid(id, data + start, length))
            return false;

        if (id == CHUNK_DONE)
        {
            // Over everything before the hash, the DONE header included, as rcheevos writes and checks it
            md5_state_t state;
            uint8_t md5[MD5_SIZE];
            md5_init(&state);
            md5_append(&state, data, (int) start);
            md5_finish(&state, md5);
            return memcmp(md5, data + start, MD5_SIZE) == 0;
        }
        offset = start + length;
    }
    return false;
}

}
}
