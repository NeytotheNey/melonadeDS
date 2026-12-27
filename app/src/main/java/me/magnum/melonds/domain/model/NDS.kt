package me.magnum.melonds.domain.model

const val SCREEN_WIDTH = 256
const val SCREEN_HEIGHT = 192
// Empty lines between the stacked screens in the frame texture; must match MelonInstance.cpp
const val SCREEN_GAP = 2
// Frame texture height in DS pixels before upscaling
const val FRAME_TEXTURE_HEIGHT = SCREEN_HEIGHT * 2 + SCREEN_GAP

const val GBA_SCREEN_WIDTH = 240
const val GBA_SCREEN_HEIGHT = 160
const val GBA_ASPECT_RATIO = GBA_SCREEN_WIDTH.toFloat() / GBA_SCREEN_HEIGHT

// EXPAND's largest view of a GBA game, the screen included; must match GbaWideView.h
const val MAX_EXPAND_WIDTH = 768
const val MAX_EXPAND_HEIGHT = 640
// The most drawn around the view while its camera moves: 4 frames, from asking for one to showing it, of 5 pixels at WideCamera.PAN_SPEED, and 2 for parts of pixels
const val MAX_EXPAND_BORDER = 22

// Base emulator frame rate; must match EMULATOR_TARGET_FPS in Configuration.h
const val EMULATOR_TARGET_FPS = 60

// The even widths of the top screen's 3D view that the core takes; must match the range in Configuration.h
const val MIN_WIDE_VIEW_WIDTH = SCREEN_WIDTH
const val MAX_WIDE_VIEW_WIDTH = 768
// The most 3D rows the WideMelon camera renders above and below the top screen (its margin); must match the core's cap
const val MAX_WIDE_VIEW_MARGIN = 128

val consoleAspectRatio: Float get() {
    return SCREEN_WIDTH.toFloat() / SCREEN_HEIGHT
}