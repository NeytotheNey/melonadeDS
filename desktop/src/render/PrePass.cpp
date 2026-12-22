#include "render/PrePass.h"

#include <cstdio>

namespace Frontend
{

namespace
{

const GLenum COLOR_ATTACHMENTS[] = {GL_COLOR_ATTACHMENT0};

}

bool PrePass::PrepareTarget(int width, int height)
{
    if (Texture && width == Width && height == Height)
        return IsFramebufferComplete;

    DeleteTarget();
    Width = width;
    Height = height;

    glGenTextures(1, &Texture);
    glBindTexture(GL_TEXTURE_2D, Texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glGenFramebuffers(1, &Framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, Framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, Texture, 0);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    IsFramebufferComplete = status == GL_FRAMEBUFFER_COMPLETE;
    if (!IsFramebufferComplete)
        fprintf(stderr, "pre-pass framebuffer incomplete (%dx%d): status 0x%x\n", width, height, status);
    return IsFramebufferComplete;
}

const Shader& PrePass::BeginRender(GLuint inputTexture, int inputWidth, int inputHeight, int topScreenWidth, const PassFrame& frame,
    bool isBottomScreenWide)
{
    glBindFramebuffer(GL_FRAMEBUFFER, Framebuffer);
    // The quad covers every texel, so the old contents never have to be loaded
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, COLOR_ATTACHMENTS);

    Program->Use();
    glBindTexture(GL_TEXTURE_2D, inputTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, Program->TextureFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, Program->TextureFilter);
    if (Program->AttribPos >= 0)
        glVertexAttribPointer(Program->AttribPos, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    if (Program->AttribUv >= 0)
        glVertexAttribPointer(Program->AttribUv, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glUniform1i(Program->UniformTex, 0);
    Program->SetTextureSize(inputWidth, inputHeight);
    Program->SetTopScreenWidth(topScreenWidth);
    Program->SetTopScreenHeight(frame.TopScreenHeight);
    Program->SetTopScreenGuard(frame.Guard);
    Program->SetBottomScreenWide(isBottomScreenWide);
    return *Program;
}

void PrePass::Clear(float red, float green, float blue, float alpha)
{
    const GLfloat color[] = {red, green, blue, alpha};
    glBindFramebuffer(GL_FRAMEBUFFER, Framebuffer);
    glClearBufferfv(GL_COLOR, 0, color);
}

void PrePass::DeleteTarget()
{
    if (Framebuffer)
    {
        glDeleteFramebuffers(1, &Framebuffer);
        Framebuffer = 0;
    }
    if (Texture)
    {
        glDeleteTextures(1, &Texture);
        Texture = 0;
    }
    IsFramebufferComplete = false;
}

}
