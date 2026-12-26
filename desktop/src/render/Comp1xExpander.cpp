#include "render/Comp1xExpander.h"

#include <algorithm>
#include <cstdio>

namespace Frontend
{

Comp1xExpander::Comp1xExpander(bool colorCorrection)
    : ColorCorrection(colorCorrection),
      HalvesAt1xShader([this] { return BuildHalvesAt1xShader(); }),
      ExpandPass([this] { return BuildExpandPass(); })
{
}

Comp1xExpander::~Comp1xExpander()
{
    if (CoordinateTextures[0])
        glDeleteTextures(2, CoordinateTextures);
}

void Comp1xExpander::BindHalvesAt1xCoordinates(int width, int height)
{
    if (!CoordinateTextures[0])
        glGenTextures(2, CoordinateTextures);
    bool isResized = width != CoordinatesWidth || height != CoordinatesHeight;
    GLint savedAlignment = 4;
    if (isResized)
    {
        size_t count = (size_t)std::max({width, height, 1});
        if (Coordinates.size() < count)
        {
            Coordinates.resize(count);
            for (size_t i = 0; i < count; i++)
                Coordinates[i] = (melonDS::u16)i;
        }
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &savedAlignment);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    }
    for (int axis = 0; axis < 2; axis++)
    {
        glActiveTexture(GL_TEXTURE1 + axis);
        glBindTexture(GL_TEXTURE_2D, CoordinateTextures[axis]);
        if (isResized)
        {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, axis == 0 ? width : 1, axis == 0 ? 1 : height, 0, GL_RED_INTEGER, GL_UNSIGNED_SHORT,
                Coordinates.data());
        }
    }
    if (isResized)
    {
        glPixelStorei(GL_UNPACK_ALIGNMENT, savedAlignment);
        CoordinatesWidth = width;
        CoordinatesHeight = height;
    }
    glActiveTexture(GL_TEXTURE0);
}

std::unique_ptr<Shader> Comp1xExpander::BuildHalvesAt1xShader()
{
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("NoFilterHalvesAt1xShader"), ColorCorrection);
    if (!shader)
        fprintf(stderr, "the 1x screen shader failed to build\n");
    return shader;
}

std::unique_ptr<PrePass> Comp1xExpander::BuildExpandPass()
{
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("ExpandHalvesAt1xPrePassShader"));
    if (!shader)
    {
        fprintf(stderr, "the 1x expand shader failed to build\n");
        return nullptr;
    }
    return std::make_unique<PrePass>(std::move(shader), 1, false);
}

GLuint Comp1xExpander::Expand(PassChain& chain, const FrameView& frame)
{
    int width = frame.Width;
    int height = frame.Height;
    PrePass* pass = ExpandPass.Get();
    if (!pass || width <= 0 || height <= 0)
        return frame.Texture;

    bool isExpanded = frame.Sequence != 0 && frame.Sequence == ExpandedFrameSequence && frame.Texture == ExpandedFrameTextureId
        && frame.HalvesAt1x == ExpandedHalvesAt1x && frame.HalfScale == ExpandedHalfScaleAt1x && width == ExpandedWidth && height == ExpandedHeight;
    if (isExpanded)
        return pass->Texture();

    chain.SaveState();
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
    chain.BindQuad();
    bool isReady = pass->PrepareTarget(width, height);
    if (isReady)
    {
        glViewport(0, 0, width, height);
        pass->Render(frame.Texture, width, height, frame.TopWidth, PassFrame {frame.TopScreenHeight(), frame.FrameHeight(), frame.TopGuard}, false,
            [&](const Shader& shader) { shader.SetHalvesAt1x(frame.HalvesAt1x, frame.Scale, frame.HalfScale); });
    }
    chain.RestoreState();

    if (!isReady)
    {
        ExpandedFrameSequence = 0;
        return frame.Texture;
    }
    ExpandedFrameTextureId = frame.Texture;
    ExpandedFrameSequence = frame.Sequence;
    ExpandedHalvesAt1x = frame.HalvesAt1x;
    ExpandedHalfScaleAt1x = frame.HalfScale;
    ExpandedWidth = width;
    ExpandedHeight = height;
    return pass->Texture();
}

}
