// Host test for perf/GpuMemorySizes.cpp; it is not part of the Gradle build and exits 1 if a check fails.

#include <cstdio>
#include "perf/GpuMemorySizes.h"

using namespace GpuMemorySizes;

static int failures = 0;

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

static void testSizedFormats()
{
    CHECK(bytesPerTexel(GL_R8UI, GL_NONE, GL_NONE) == 1);
    CHECK(bytesPerTexel(GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1) == 2);
    CHECK(bytesPerTexel(GL_DEPTH_COMPONENT16, GL_NONE, GL_NONE) == 2);
    CHECK(bytesPerTexel(GL_RGB8, GL_NONE, GL_NONE) == 3);
    CHECK(bytesPerTexel(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE) == 4);
    CHECK(bytesPerTexel(GL_RGBA8UI, GL_NONE, GL_NONE) == 4);
    CHECK(bytesPerTexel(GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT) == 4);
    CHECK(bytesPerTexel(GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8) == 4);
    CHECK(bytesPerTexel(GL_RG32UI, GL_NONE, GL_NONE) == 8);
    CHECK(bytesPerTexel(GL_RGBA32F, GL_RGBA, GL_FLOAT) == 16);
}

// GL_RGBA and the like take their size from the upload's format and type
static void testUnsizedFormats()
{
    CHECK(bytesPerTexel(GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE) == 4);
    CHECK(bytesPerTexel(GL_RGB, GL_RGB, GL_UNSIGNED_BYTE) == 3);
    CHECK(bytesPerTexel(GL_RGBA, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4) == 2);
    CHECK(bytesPerTexel(GL_LUMINANCE, GL_LUMINANCE, GL_UNSIGNED_BYTE) == 1);
    CHECK(bytesPerTexel(GL_RGBA, GL_RGBA, GL_FLOAT) == 16);
    CHECK(bytesPerTexel(GL_DEPTH_STENCIL, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8) == 4);
}

static void testUnknownFormats()
{
    // A compressed format, which the tracker doesn't size
    CHECK(bytesPerTexel(GL_COMPRESSED_RGBA8_ETC2_EAC, GL_NONE, GL_NONE) == 0);
    CHECK(bytesPerTexel(GL_RGBA, GL_RGBA, GL_NONE) == 0);
}

static void testTextureBytes()
{
    // The OpenGL renderer's 256 x 192 RGBA target, and a 4x one
    CHECK(textureBytes(4, 256, 192, 1, 1, false) == 196608);
    CHECK(textureBytes(4, 1024, 768, 1, 1, false) == 3145728);
    // A full mip chain of 8 x 4: 8x4 + 4x2 + 2x1 + 1x1 texels
    CHECK(textureBytes(1, 8, 4, 1, 4, false) == 32 + 8 + 2 + 1);
    // Array layers stay at every level, a 3D texture's depth halves
    CHECK(textureBytes(1, 4, 4, 3, 2, false) == 16 * 3 + 4 * 3);
    CHECK(textureBytes(1, 4, 4, 4, 2, true) == 64 + 8);
    // More levels than the size has keep counting 1 x 1 levels, as GL would reject them anyway
    CHECK(textureBytes(4, 1, 1, 1, 3, false) == 12);
    CHECK(textureBytes(4, 0, 192, 1, 1, false) == 0);
    CHECK(textureBytes(4, 256, -1, 1, 1, false) == 0);
    CHECK(textureBytes(0, 256, 192, 1, 1, false) == 0);
    CHECK(textureBytes(4, 256, 192, 1, 0, false) == 0);
    // Levels are capped, so a bad count can't loop for long
    CHECK(textureBytes(1, 1, 1, 1, 1000000, false) == 32);
}

int main()
{
    testSizedFormats();
    testUnsizedFormats();
    testUnknownFormats();
    testTextureBytes();
    if (failures == 0)
        std::printf("GpuMemorySizesTest: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
