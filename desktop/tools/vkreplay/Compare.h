// How far two images of the same size are apart
#pragma once

#include <cstddef>
#include <cstdint>

struct ImageDifference
{
    size_t Pixels = 0;   // that differ at all
    int MaxChannel = 0;  // the largest difference of a byte
};

ImageDifference CompareImages(const uint32_t* a, const uint32_t* b, size_t pixels);
