#include "GpuMemorySizes.h"

namespace GpuMemorySizes
{

// Mip chains can't be longer than this for any size GLES allows
static const int MAX_LEVELS = 32;

static int64_t componentCount(GLenum format)
{
    switch (format)
    {
        case GL_RED:
        case GL_RED_INTEGER:
        case GL_ALPHA:
        case GL_LUMINANCE:
        case GL_DEPTH_COMPONENT:
            return 1;
        case GL_RG:
        case GL_RG_INTEGER:
        case GL_LUMINANCE_ALPHA:
            return 2;
        case GL_RGB:
        case GL_RGB_INTEGER:
            return 3;
        case GL_RGBA:
        case GL_RGBA_INTEGER:
            return 4;
        default:
            return 0;
    }
}

/** Bytes per texel of an unsized internal format, from the upload's format and type. */
static int64_t unsizedBytesPerTexel(GLenum format, GLenum type)
{
    switch (type)
    {
        case GL_UNSIGNED_SHORT_5_6_5:
        case GL_UNSIGNED_SHORT_4_4_4_4:
        case GL_UNSIGNED_SHORT_5_5_5_1:
            return 2;
        case GL_UNSIGNED_INT_24_8:
        case GL_UNSIGNED_INT_2_10_10_10_REV:
        case GL_UNSIGNED_INT_10F_11F_11F_REV:
        case GL_UNSIGNED_INT_5_9_9_9_REV:
            return 4;
        case GL_FLOAT_32_UNSIGNED_INT_24_8_REV:
            return 8;
        case GL_UNSIGNED_BYTE:
        case GL_BYTE:
            return componentCount(format);
        case GL_UNSIGNED_SHORT:
        case GL_SHORT:
        case GL_HALF_FLOAT:
            return componentCount(format) * 2;
        case GL_UNSIGNED_INT:
        case GL_INT:
        case GL_FLOAT:
            return componentCount(format) * 4;
        default:
            return 0;
    }
}

int64_t bytesPerTexel(GLenum internalFormat, GLenum format, GLenum type)
{
    switch (internalFormat)
    {
        case GL_R8:
        case GL_R8_SNORM:
        case GL_R8UI:
        case GL_R8I:
        case GL_STENCIL_INDEX8:
            return 1;
        case GL_RG8:
        case GL_RG8_SNORM:
        case GL_RG8UI:
        case GL_RG8I:
        case GL_R16F:
        case GL_R16UI:
        case GL_R16I:
        case GL_RGB565:
        case GL_RGB5_A1:
        case GL_RGBA4:
        case GL_DEPTH_COMPONENT16:
            return 2;
        case GL_RGB8:
        case GL_RGB8_SNORM:
        case GL_SRGB8:
        case GL_RGB8UI:
        case GL_RGB8I:
            return 3;
        case GL_RGBA8:
        case GL_RGBA8_SNORM:
        case GL_SRGB8_ALPHA8:
        case GL_RGBA8UI:
        case GL_RGBA8I:
        case GL_RGB10_A2:
        case GL_RGB10_A2UI:
        case GL_R11F_G11F_B10F:
        case GL_RGB9_E5:
        case GL_RG16F:
        case GL_RG16UI:
        case GL_RG16I:
        case GL_R32F:
        case GL_R32UI:
        case GL_R32I:
        // Drivers keep 24-bit depth in 32 bits
        case GL_DEPTH_COMPONENT24:
        case GL_DEPTH24_STENCIL8:
        case GL_DEPTH_COMPONENT32F:
            return 4;
        case GL_RGB16F:
        case GL_RGB16UI:
        case GL_RGB16I:
            return 6;
        case GL_RG32F:
        case GL_RG32UI:
        case GL_RG32I:
        case GL_RGBA16F:
        case GL_RGBA16UI:
        case GL_RGBA16I:
        // Stencil after 32-bit float depth is padded to 8 bytes
        case GL_DEPTH32F_STENCIL8:
            return 8;
        case GL_RGB32F:
        case GL_RGB32UI:
        case GL_RGB32I:
            return 12;
        case GL_RGBA32F:
        case GL_RGBA32UI:
        case GL_RGBA32I:
            return 16;
        case GL_RGBA:
        case GL_RGB:
        case GL_LUMINANCE_ALPHA:
        case GL_LUMINANCE:
        case GL_ALPHA:
        case GL_DEPTH_COMPONENT:
        case GL_DEPTH_STENCIL:
            return unsizedBytesPerTexel(format, type);
        default:
            return 0;
    }
}

int64_t textureBytes(int64_t bytesPerTexel, int64_t width, int64_t height, int64_t depth, int levels, bool depthHalves)
{
    if (bytesPerTexel <= 0 || width <= 0 || height <= 0 || depth <= 0 || levels <= 0)
        return 0;

    int64_t total = 0;
    for (int level = 0; level < levels && level < MAX_LEVELS; level++)
    {
        total += width * height * depth * bytesPerTexel;
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
        if (depthHalves)
            depth = depth > 1 ? depth / 2 : 1;
    }
    return total;
}

}
