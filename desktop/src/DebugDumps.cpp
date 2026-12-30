#include "DebugDumps.h"

#include "OpenGLSupport.h"

#include "renderer/FrameQueue.h"

#include "ImageFile.h"
#include "Settings.h"

using namespace melonDS;

// Writes a frame's depth camera as JSON members for --camera-shown and --depth-raw.
void PrintDepthCamera(FILE* file, bool hasDepth, bool valid, const std::array<float, 16>& proj, const std::array<float, 4>& viewport)
{
    fprintf(file, "\"depth\":%d,\"valid\":%d,\"proj\":[", hasDepth ? 1 : 0, valid ? 1 : 0);
    for (int i = 0; i < 16; i++)
        fprintf(file, "%s%.9g", i ? "," : "", proj[i]);
    fprintf(file, "],\"vp\":[%.9g,%.9g,%.9g,%.9g]", viewport[0], viewport[1], viewport[2], viewport[3]);
}

// --depth-shot: writes the top screen depth as a grayscale PNG at [path]; [rawPath] adds raw output.
void DepthShot(const Frame& frame, const std::string& path, const std::string& rawPath)
{
    if (!frame.hasDepth || !frame.depthTexture)
    {
        fprintf(stderr, "--depth-shot: the frame has no depth (OpenGL and Vulkan only, and not on its first frame)\n");
        return;
    }
    const int width = (int) frame.depthWidth, height = (int) frame.depthHeight;
    std::vector<u8> texels((size_t) width * height * 4);
    GLuint framebuffer = 0;
    GLint previous = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, frame.depthTexture, 0);
    // into client memory, at the alignment the other readbacks set for themselves (RGBA rows are 4-aligned anyway)
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) previous);
    glDeleteFramebuffers(1, &framebuffer);

    if (!rawPath.empty())
    {
        const bool rawWritten = Frontend::WritePng(Frontend::PathFromUtf8(rawPath), texels, width, height);
        printf("depth raw: %s%s, %dx%d\n", rawPath.c_str(), rawWritten ? "" : " (not written)", width, height);
        // the camera this depth came with, for rebuilding positions from it
        printf("depth camera: {");
        PrintDepthCamera(stdout, frame.hasDepth, frame.depthCameraValid, frame.depthProjection, frame.depthViewport);
        printf("}\n");
    }
    if (path.empty())
        return;

    std::vector<u32> depths;
    u32 count2D = 0, countBehind = 0, countW = 0, countOther = 0, countSun = 0, countLight = 0, countUi = 0, nearest = 0xFFFFFF, farthest = 0;
    for (size_t i = 0; i < texels.size(); i += 4)
    {
        const u8 flags = texels[i + 3];
        const u32 depth = (u32) texels[i] << 16 | (u32) texels[i + 1] << 8 | texels[i + 2];
        if (flags & 4)
            countW++;
        if (flags & 8)
            countOther++;
        if (flags & 16)
            countSun++;
        if (flags & 32)
            countLight++;
        if (flags & 64)
            countUi++;
        if (flags & 1)
            count2D++;
        else if (flags & 2)
            countBehind++;
        else
        {
            depths.push_back(depth);
            nearest = std::min(nearest, depth);
            farthest = std::max(farthest, depth);
        }
    }

    // the PNG, top row first, as the texture's rows are (the compositor draws its top line into row 0)
    std::vector<u8> rgba((size_t) width * height * 4);
    const double span = farthest > nearest ? (double) (farthest - nearest) : 1.0;
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            const u8* texel = &texels[((size_t) y * width + x) * 4];
            u8* pixel = &rgba[((size_t) y * width + x) * 4];
            const u32 depth = (u32) texel[0] << 16 | (u32) texel[1] << 8 | texel[2];
            u8 gray = 0;
            if (texel[3] & 1)
                gray = 0;
            else if (texel[3] & 2)
                gray = 255;
            else
                gray = (u8) (16 + 223 * ((double) (depth - nearest) / span));
            pixel[0] = pixel[1] = pixel[2] = gray;
            pixel[3] = 255;
        }
    }
    const bool written = Frontend::WritePng(Frontend::PathFromUtf8(path), rgba, width, height);

    std::sort(depths.begin(), depths.end());
    const size_t pixels3D = depths.size();
    depths.erase(std::unique(depths.begin(), depths.end()), depths.end());
    size_t distinct16 = 0;
    for (size_t i = 0; i < depths.size(); i++)
    {
        if (i == 0 || depths[i] >> 8 != depths[i - 1] >> 8)
            distinct16++;
    }
    printf("depth shot: %s%s, %dx%d; 3D %zu px, depth 0x%06X..0x%06X, %zu distinct values (%zu at 16 bits); 2D %u px, "
           "transparent 3D %u px, W-buffered %u px, other camera %u px, in its sun shadow %u px, light %u px, UI %u px\n",
           path.c_str(), written ? "" : " (not written)", width, height, pixels3D, pixels3D ? nearest : 0, farthest, depths.size(),
           distinct16, count2D, countBehind, countW, countOther, countSun, countLight, countUi);
}

// --camera-dump: writes the latched 3D scene (GPU3D::CameraLog) as a JSON line per swap.
void DumpCameraScene(FILE* file, u32 frame, const GPU3D::CameraLog& log)
{
    const int pick = log.Pick.Index == GPU3D::NoSceneCamera ? -1 : (int) log.Pick.Index;
    fprintf(file, "{\"frame\":%u,\"swap\":%u,\"polys\":%u,\"other\":%u,\"pick\":%d,\"valid\":%d,\"uses\":[", frame, log.Swaps,
            log.Polygons, log.Other, pick, log.Pick.Valid ? 1 : 0);
    for (u32 i = 0; i < log.NumCameras; i++)
    {
        const GPU3D::CameraCount& use = log.Cameras[i];
        fprintf(file, "%s{\"polys\":%u,\"vp\":[%u,%u,%u,%u,%u,%u],\"proj\":[", i ? "," : "", use.Polygons, use.Viewport[0],
                use.Viewport[1], use.Viewport[2], use.Viewport[3], use.Viewport[4], use.Viewport[5]);
        for (int j = 0; j < 16; j++)
            fprintf(file, "%s%d", j ? "," : "", use.Proj[j]);
        fprintf(file, "]}");
    }
    fprintf(file, "]}\n");
}

// --list-textures: one line per texture of the last OpenGL or Vulkan frame (see the code for fields).
void ListTextures(FILE* file, u32 frame, const TextureList& list)
{
    for (const TextureListEntry& e : list.Entries)
    {
        fprintf(file, "frame %u hash %08X param %08X pal %04X format %u size %ux%u polys %u translucent %u alpha %u id %u box %d,%d..%d,%d%s%s%s%s\n",
                frame, e.Hash, e.TexParam, e.TexPalette, (e.TexParam >> 26) & 7, 8u << ((e.TexParam >> 20) & 7),
                8u << ((e.TexParam >> 23) & 7), e.Polygons, e.Translucent, e.Alpha, e.PolygonId, e.Box[0], e.Box[1], e.Box[2], e.Box[3],
                e.Hidden ? " hidden" : "", e.Light ? " light" : "", e.Ui ? " ui" : "", e.Focus ? " focus" : "");
    }
}
