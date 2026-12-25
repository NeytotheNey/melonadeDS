package me.magnum.melonds.ui.emulator.render

import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_BOTTOM
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_TOP
import me.magnum.melonds.domain.model.render.PresentFrameWrapper

/** debug.melonade.skipscreen: what a surface's last draw showed of its frame, to tell whether a new frame would draw the same; GL thread only. */
class DrawnPictures {
    // Whether the last draw is one that a later frame can repeat: a valid frame with no Lua effect and no Lua drawings on a shown screen
    private var isRepeatable = false
    private var topPictureId = 0L
    private var bottomPictureId = 0L
    private var textureWidth = 0
    private var textureHeight = 0
    private var halvesAt1x = 0
    private var scaleAt1x = 1
    private var halfScaleAt1x = 1

    /** For a draw that no later frame may be compared with. */
    fun forget() {
        isRepeatable = false
    }

    /** Notes a draw of [frame] that showed [shownScreens] (OVERLAY_SCREEN_* bits). */
    fun remember(frame: PresentFrameWrapper, shownScreens: Int, hasLuaEffect: Boolean) {
        isRepeatable = frame.isValidFrame && !hasLuaEffect && !hasOverlay(frame, shownScreens)
        topPictureId = frame.topPictureId
        bottomPictureId = frame.bottomPictureId
        textureWidth = frame.textureWidth
        textureHeight = frame.textureHeight
        halvesAt1x = frame.halvesAt1x
        scaleAt1x = frame.scaleAt1x
        halfScaleAt1x = frame.halfScaleAt1x
    }

    /** Whether [frame] shows the last draw's pictures; the caller checks that the layout, the settings and the background are unchanged. */
    fun areShownBy(frame: PresentFrameWrapper, shownScreens: Int, hasLuaEffect: Boolean): Boolean {
        return isRepeatable && frame.isValidFrame && !hasLuaEffect && !hasOverlay(frame, shownScreens) &&
            frame.textureWidth == textureWidth && frame.textureHeight == textureHeight &&
            frame.halvesAt1x == halvesAt1x && frame.scaleAt1x == scaleAt1x && frame.halfScaleAt1x == halfScaleAt1x &&
            (shownScreens and OVERLAY_SCREEN_TOP == 0 || isSamePicture(frame.topPictureId, topPictureId)) &&
            (shownScreens and OVERLAY_SCREEN_BOTTOM == 0 || isSamePicture(frame.bottomPictureId, bottomPictureId))
    }

    // 0 is an unknown picture, which can be any
    private fun isSamePicture(id: Long, drawnId: Long): Boolean = id != 0L && id == drawnId

    private fun hasOverlay(frame: PresentFrameWrapper, shownScreens: Int): Boolean {
        return frame.overlayTextureId != 0 && frame.overlayScreens and shownScreens != 0
    }
}
