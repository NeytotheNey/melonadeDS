package me.magnum.melonds.domain.model.render

import me.magnum.melonds.domain.model.SCREEN_GAP
import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.camera.WideWindow

// Bits of PresentFrameWrapper.overlayScreens and halvesAt1x; must match presentFrame() in MelonDSAndroidJNI.cpp
const val OVERLAY_SCREEN_TOP = 1
const val OVERLAY_SCREEN_BOTTOM = 2

// PresentFrameWrapper.depthCamera's layout; must match presentFrame() in MelonDSAndroidJNI.cpp.
const val DEPTH_CAMERA_PROJECTION = 0
const val DEPTH_CAMERA_VIEWPORT = 16
const val DEPTH_CAMERA_SIZE = 20

// PresentFrameWrapper.depthFocus when the frame has none; must match NO_DEPTH_FOCUS in FrameQueue.h
const val NO_DEPTH_FOCUS = -1f

data class PresentFrameWrapper(
    var isValidFrame: Boolean = false,
    var textureId: Int = 0,
    // Real size of the frame texture, which grows with the internal resolution scaling of the OpenGL and Compute renderers
    var textureWidth: Int = 0,
    var textureHeight: Int = 0,
    // Top screen width in DS pixels; wider than SCREEN_WIDTH when widescreen is on
    var topScreenWidth: Int = 0,
    // The WideMelon camera's or EXPAND's margin: rows above and below the top screen in DS pixels; 0 is the old layout.
    var topScreenMargin: Int = 0,
    // The sun shadows' guard band in DS pixels, included in both of the above: drawn and filtered, not shown.
    var topScreenGuard: FrameGuard = FrameGuard.NONE,
    // topScreenGuard and what is off center for a camera that looks around, so its middle is the native screens' (FrameGuard.centering)
    var nativeGuard: FrameGuard = FrameGuard.NONE,
    // A one-screen frame's rows (one topScreenWidth wide screen filling the texture, topScreenMargin more rows above and below), 0 for the DS's two screens
    var oneScreenHeight: Int = 0,
    // Lua drawing overlay texture (2x, premultiplied) and the OVERLAY_SCREEN_* bits saying which screens use it
    var overlayTextureId: Int = 0,
    var overlayScreens: Int = 0,
    // comp1x: OVERLAY_SCREEN_* bits of the screens the compositor drew at 1x, and the frame's internal scale.
    var halvesAt1x: Int = 0,
    // GPU::CompSkipHidden: the OVERLAY_SCREEN_* bits of the halves the compositor drew in this frame
    var drawnHalves: Int = OVERLAY_SCREEN_TOP or OVERLAY_SCREEN_BOTTOM,
    var scaleAt1x: Int = 1,
    var halfScaleAt1x: Int = 1,
    // The top screen half's depth for a depth of field (GL_RGBA8, textureWidth by the top half's rows), or 0 for none.
    var depthTextureId: Int = 0,
    // The frame has no depth, but later ones get it, as Vulkan still builds what it needs for it
    var isDepthPending: Boolean = false,
    // The depth camera (DEPTH_CAMERA_* layout), written by presentFrame(); read only while isDepthCameraValid.
    val depthCamera: FloatArray = FloatArray(DEPTH_CAMERA_SIZE),
    var isDepthCameraValid: Boolean = false,
    // The depth of field's focus on the focus textures (0 to 1), or NO_DEPTH_FOCUS.
    var depthFocus: Float = NO_DEPTH_FOCUS,
    // Emulator frame sequence number, 0 when the frame is invalid
    var frameSequence: Long = 0,
    // GPU::SkipScreen: each screen's picture; the same id means the same pixels in the frame texture, 0 means unknown
    var topPictureId: Long = 0,
    var bottomPictureId: Long = 0,
    // The WideMelon camera's window of the top-slot screen for this presentation, or null to draw it without one
    var wideWindow: WideWindow? = null,
) {
    val isOneScreen get() = oneScreenHeight > 0
    // The game's own rows of the top screen
    private val nativeHeight get() = if (isOneScreen) oneScreenHeight else SCREEN_HEIGHT
    // The top screen's half of the frame in DS pixels (its own rows plus the margin on both sides), and the whole frame's
    val topScreenHeight get() = nativeHeight + 2 * topScreenMargin
    val frameHeight get() = if (isOneScreen) topScreenHeight else topScreenHeight + SCREEN_GAP + SCREEN_HEIGHT

    // Made again only when the frame's shape changes, as the presenter reads it every frame; GL thread only
    private var cachedLayout = FrameTextureLayout(0)
    /** The screens' rows in this frame's texture. */
    val layout: FrameTextureLayout get() {
        if (cachedLayout.topScreenMargin != topScreenMargin || cachedLayout.oneScreenHeight != oneScreenHeight) {
            cachedLayout = FrameTextureLayout(topScreenMargin, oneScreenHeight)
        }
        return cachedLayout
    }
    // The top screen's width and margin rows as shown: the guard band left out
    val shownTopScreenWidth get() = topScreenGuard.shownWidth(topScreenWidth)
    val shownTopScreenMargin get() = topScreenGuard.shownMargin(topScreenMargin)
    // What the screens show of the top half, in its columns and rows: the camera's window, or without one the game's own rows in all shown columns
    val shownLeft get() = topScreenGuard.left + (wideWindow?.x ?: 0f)
    val shownRight get() = shownLeft + (wideWindow?.width ?: shownTopScreenWidth.toFloat())
    val shownTop get() = topScreenGuard.top + (wideWindow?.y ?: shownTopScreenMargin.toFloat())
    val shownBottom get() = shownTop + (wideWindow?.height ?: nativeHeight.toFloat())
    // The frame's columns left of the native screens and the top screen half's rows above DS line 0, in DS pixels
    val nativeLeft get() = nativeGuard.nativeLeft(topScreenWidth)
    val nativeTop get() = nativeGuard.nativeTop(topScreenMargin)
}
