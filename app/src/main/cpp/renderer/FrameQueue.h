#ifndef FRAMEQUEUE_H
#define FRAMEQUEUE_H

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <queue>
#include <GLES3/gl3.h>
#ifdef __ANDROID__
#include "OpenGLContext.h"
#endif
#include "GpuFence.h"
#include "SunGuard.h"
#include "types.h"

using namespace melonDS;

// 9 frames allow 8x speed: 8 ready to present plus one being rendered; textures are created on first render.
constexpr std::size_t FRAME_QUEUE_SIZE = 9;
// Frame::depthFocus when the frame has none
constexpr float NO_DEPTH_FOCUS = -1.0f;

// Rows [start, end) of a texture, empty when start >= end
struct TextureRows {
    int start{};
    int end{};

    bool isEmpty() const { return start >= end; }
};

struct Frame {
    GLuint frameTexture{};
    u32 width{};
    u32 height{};
    // Top screen width in DS pixels: 256, or wider with WideMelon (GL only), the bottom screen centered between black bars.
    u32 topScreenWidth = 256;
    // WideMelon margin rows above and below the top screen's 192, so the top half is 192 + 2 * margin rows; 0 is the old layout.
    u32 topScreenMargin = 0;
    // Sun guard band in DS pixels inside the width and margin: drawn and filtered but not shown; none on Compute and Software.
    MelonDSAndroid::FrameGuard topScreenGuard{};
    // Rows of a one-screen frame's own screen, 0 for the DS's two stacked screens; one screen of topScreenWidth by these rows and both margins fills the texture.
    u32 oneScreenHeight = 0;
    // How far the shown top screen's middle is right of and below the game's own screen's, in game pixels: where the camera was when it was drawn.
    int viewOffsetX = 0;
    int viewOffsetY = 0;
    // Lua drawings at 2x premultiplied in the frame texture's layout, created once a frame has drawings.
    GLuint overlayTexture{};
    // Rows of the overlay texture with drawings, for the top and the bottom screen (no rows means no drawings on that screen this frame)
    TextureRows overlayRows[2]{};
    // GPU::Comp1x bits: screens the compositor drew at 1x, shown nearest-upscaled; halfScaleAt1x is the scale they were drawn at.
    int halvesAt1x = 0;
    // GPU::CompSkipHidden (melonDS::OutputLayout::DrawnHalves): bit 0 top, bit 1 bottom — which halves the compositor drew in this frame
    int drawnHalves = 3;
    // GPU::SkipScreen (melonDS::OutputLayout::PictureIds), top and bottom: the same id means the same pixels, 0 means unknown.
    std::array<u64, 2> pictureIds{};
    int scaleAt1x = 1;
    int halfScaleAt1x = 1;
    // The WideMelon camera's per-frame data (melonDS::OutputLayout): the top screen's lines with 3D wings, held ones included, or all with a map in the wings.
    int topWingLines = 0;
    // Depth of field's top half depth texture (GL_RGBA8), made only on request; hasDepth says whether the last draw wrote it.
    GLuint depthTexture{};
    u32 depthWidth{};
    u32 depthHeight{};
    bool hasDepth = false;
    // melonDS::OutputLayout::DepthPending: no depth in this frame, but the renderer gives it soon
    bool isDepthPending = false;
    // The camera the depth was drawn with: projection (column-major mat4) and viewport in DS pixels; valid only while depthCameraValid.
    std::array<float, 16> depthProjection{};
    std::array<float, 4> depthViewport{};
    bool depthCameraValid = false;
    // Depth of field focus on the focus textures, eased per scene in view distance, or NO_DEPTH_FOCUS.
    float depthFocus = NO_DEPTH_FOCUS;
    GpuFence renderFence{};
    GpuFence presentFence{};
    // Increases on every pushed frame, so the presenter can tell new frames from repeated ones and detect skipped frames.
    u64 sequence{};
    // Vsync (CLOCK_MONOTONIC ns) to present on when paced, or 0 for ASAP; accessed only under the queue lock.
    int64_t presentDueTimeNs{};
    // Frames handed out when this one last became free, to tell how long its textures went unused; under the queue lock.
    u64 freeSinceRenderCount{};

    // Shown top screen width and margin rows without the guard band, and the columns and rows before native column 0 and line 0.
    int shownTopScreenWidth() const { return (int) topScreenWidth - topScreenGuard.left - topScreenGuard.right; }
    int shownTopScreenMargin() const { return (int) topScreenMargin - (topScreenGuard.top + topScreenGuard.bottom) / 2; }
    int nativeLeft() const { return topScreenGuard.left + (shownTopScreenWidth() - 256) / 2 - viewOffsetX; }
    int nativeTop() const { return topScreenGuard.top + shownTopScreenMargin() - viewOffsetY; }
    bool isOneScreen() const { return oneScreenHeight != 0; }
    // A frame uploaded whole without the compositor: both halves drawn at full scale, no wings, no depth.
    void setFlat()
    {
        halvesAt1x = 0;
        drawnHalves = 3;
        topWingLines = 0;
        hasDepth = false;
        isDepthPending = false;
        depthCameraValid = false;
        depthFocus = NO_DEPTH_FOCUS;
    }
};

class FrameQueue
{
public:
    FrameQueue();
    /** The next frame to render to, [width] by [height] with [depthRows] of depth (0 for none), once its last present is done; emulator thread, GL context current. */
    Frame* beginRenderFrame(int width, int height, int depthRows);
    /** Puts [frame]'s render fence in, flushes and queues it for the vsync at [presentDueTimeNs]; emulator thread, GL context current. */
    void finishRenderFrame(Frame* frame, int64_t presentDueTimeNs);
    /** Returns the newest frame due at [vsyncTimeNs] or the previous one again; waits until [deadline] only if none is queued. */
    Frame* getPresentFrame(std::optional<std::chrono::time_point<std::chrono::steady_clock>> deadline, int64_t vsyncTimeNs, int64_t dueToleranceNs, int64_t upcomingFrameDueNs);
    /** Uploads this frame's Lua drawings, only rows that have or had any; emulator thread, before the render fence. */
    void updateOverlay(Frame* frame, const u32* pixels, int width, int height, const TextureRows rows[2]);
    void discardRenderedFrame(Frame* frame);
    /** Says that the next frame to push is only waiting for its GL work, so getPresentFrame() waits for it too if it's due; emulator thread. */
    void announceFrame(int64_t presentDueTimeNs);
    /** Wakes and stops a waiting presenter before the queue is destroyed, so it does not block the destroying thread. */
    void abortPresentWait();
    /** The sequence of the newest frame pushed, 0 for none; any thread. */
    u64 getNewestFrameSequence();
    void clear();

private:
    /** Returns the next frame to render to; emulator thread with GL context current, as it deletes textures long unused or of another size. */
    Frame* getRenderFrame(int requiredWidth, int requiredHeight);
    void validateRenderFrame(Frame* frame, int requiredWidth, int requiredHeight);
    /** Gives [frame] a depth texture of its width by [rows] (0 deletes it); emulator thread, after validateRenderFrame. */
    void validateDepthTexture(Frame* frame, int rows);
    void pushRenderedFrame(Frame* frame, int64_t presentDueTimeNs);
    static bool isDue(int64_t presentDueTimeNs, int64_t vsyncTimeNs, int64_t dueToleranceNs);
    int findDueFrameIndex(int64_t vsyncTimeNs, int64_t dueToleranceNs);
    void addFreeFrame(Frame* frame);
    Frame* takeFreeFrame();
    bool isPresentFinished(const Frame& frame) const;
    void releaseIdleFrame(int requiredWidth, int requiredHeight);
    void releaseFrameResources(Frame& frame);
#ifdef MELONADE_DEBUG_TOOLS
    void logTextureCount(const char* reason, u32 width, u32 height);
#endif

    std::mutex frameLock;
    std::condition_variable presentFrameReadyCondition;
    std::array<Frame, FRAME_QUEUE_SIZE> frames{};
    // Ordered from the frame released longest ago (front) to the one released last (back)
    std::deque<Frame*> freeFrames{};
    // Ordered from newest (front) to oldest (back)
    std::deque<Frame*> presentQueue{};
    // Due time of the frame announceFrame() told about, until it's pushed or discarded
    std::optional<int64_t> announcedFrameDueNs;
    Frame* previousFrame = nullptr;
    u64 lastFrameSequence = 0;
    // Frames handed out for rendering so far
    u64 renderFrameCount = 0;
    bool isPresentWaitAborted = false;
    // Display the frame textures and fences were created on, kept so clear() can destroy the fences on any thread
    GpuFenceDisplay display = GPU_FENCE_NO_DISPLAY;
};

#endif //FRAMEQUEUE_H
