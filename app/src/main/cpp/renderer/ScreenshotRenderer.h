#ifndef SCREENSHOTRENDERER_H
#define SCREENSHOTRENDERER_H

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <GLES3/gl3.h>
#include "GPU.h"
#include "FrameQueue.h"
#include "types.h"
#include "renderer/Renderer.h"
#include "scripting/LuaDraw.h"

namespace MelonDSAndroid
{

class ScreenshotRenderer {
private:
    static const int SCREENSHOT_WIDTH = 256;
    static const int SCREENSHOT_HEIGHT = 192 * 2;

    u32* screenshotBuffer;
    GLuint frameBuffer;
    GLuint bufferTexture;
    GLuint vao;
    GLuint vbo;
    GLuint screenshotRenderVertexShader;
    GLuint screenshotRenderFragmentShader;
    GLuint screenshotRenderShader;
    GLuint textureUniformLocation;
    GLuint posAttribLocation;
    GLuint texCoordAttribLocation;
    // Draws the Lua overlay over the screenshot (see renderOverlay()), or 0 if it couldn't be built
    GLuint overlayRenderShader = 0;
    GLuint overlayTextureUniformLocation;
    // Frame::topScreenWidth, topScreenMargin, nativeLeft() and nativeTop() that the vertex buffer's UVs crop for
    int vertexBufferTopScreenWidth = 256;
    int vertexBufferTopScreenMargin = 0;
    int vertexBufferNativeLeft = 0;
    int vertexBufferNativeTop = 0;
    bool vertexBufferIsOneScreen = false;
    // Size of the last requested screenshot, which a one-screen frame makes its own; guarded by screenshotMutex
    int screenshotWidth = SCREENSHOT_WIDTH;
    int screenshotHeight = SCREENSHOT_HEIGHT;
    // Where startScreenshotReadback() reads the image to, and the fence that signals once it's there (null while none is pending)
    GLuint pixelPackBuffer = 0;
    GLsync readbackFence = nullptr;
    // The pending readback's size in pixels, which a one-screen frame makes its own
    int readbackWidth = SCREENSHOT_WIDTH;
    int readbackHeight = SCREENSHOT_HEIGHT;
    bool screenshotRequested;
    bool stopped;

    void setupFrameBuffer();
    // False if the screenshot shader couldn't be built
    bool setupShaders();
    void setupVertexBuffers();
    // Fills the vertex buffer with quads for a frame with this top screen width and margin, native screens at nativeLeft/nativeTop.
    void fillVertexBuffer(int topScreenWidth, int topScreenMargin, int nativeLeft, int nativeTop);
    // Fills the vertex buffer with one quad showing all of a one-screen frame.
    void fillOneScreenVertexBuffer();
    void setupOverlayShader();
    // Renders the screenshot into screenshotBuffer, or queues it into pixelPackBuffer if [intoPixelBuffer].
    void drawScreenshot(GPU* gpu, Renderer renderer, Frame* renderFrame, const LuaOverlay* overlay, bool intoPixelBuffer);
    // GPU::Comp1x: copies the screens the compositor drew at 1x (Frame::halvesAt1x) into the screenshot, over what the quads drew there
    void copyHalvesAt1x(Frame* renderFrame);
    // Reads a frame's texture for copyHalvesAt1x(), made the first time it's needed
    GLuint frameReadBuffer = 0;
    void renderOverlay(GLuint overlayTexture);
    void blendOverlay(const LuaOverlay& overlay);
    void notifyScreenshotReady(int width, int height);

    std::mutex screenshotMutex;
    std::condition_variable screenshotCondition;

public:
    ScreenshotRenderer(u32* screenshotBuffer);
    void init();
    /** Renders [renderFrame] into the screenshot buffer with Lua drawings from [overlay] over it, scaled to DS resolution. */
    void renderScreenshot(GPU* gpu, Renderer renderer, Frame* renderFrame, const LuaOverlay* overlay);
    /** Like renderScreenshot() without waiting for the GPU; the GL image is collected later by finishScreenshotReadback(). */
    void startScreenshotReadback(GPU* gpu, Renderer renderer, Frame* renderFrame, const LuaOverlay* overlay);
    /** Copies the pending readback into [destination] of 256x384 pixels (null drops it); false only if, without [wait], the GPU is not done. */
    bool finishScreenshotReadback(u8* destination, bool wait);
    bool isScreenshotReadbackPending() { return readbackFence != nullptr; }
    u32* getScreenshot();

    /** Waits for the next frame's screenshot and gives its size in pixels; false if the renderer stopped. */
    bool takeScreenshot(int& width, int& height);
    bool isScreenshotPending();

    void cleanup();
};

}

#endif //SCREENSHOTRENDERER_H
