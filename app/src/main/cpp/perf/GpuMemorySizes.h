#ifndef GPUMEMORYSIZES_H
#define GPUMEMORYSIZES_H

#include <cstdint>
#include <GLES3/gl32.h>

namespace GpuMemorySizes
{

/** Bytes per texel of [internalFormat], or 0 if unknown; an unsized one (GL_RGBA and the like) is sized from [format] and [type]. */
int64_t bytesPerTexel(GLenum internalFormat, GLenum format, GLenum type);

/** Bytes of [levels] mip levels of a width x height x depth image, each level halving (depth too if [depthHalves]); 0 for a size of 0 or less. */
int64_t textureBytes(int64_t bytesPerTexel, int64_t width, int64_t height, int64_t depth, int levels, bool depthHalves);

}

#endif //GPUMEMORYSIZES_H
