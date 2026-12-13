package me.magnum.melonds.domain.model

/** How the performance overlay is drawn over a game, and which values it shows. */
data class PerformanceOverlaySettings(
    val isEnabled: Boolean,
    val screen: Screen,
    val corner: Corner,
    val look: Look,
    val layout: Layout,
    val textSize: TextSize,
    val opacityPercent: Int,
    val monitors: Set<PerformanceMonitor>,
) {
    /** The DS screen the overlay sits on when the layout shows it on the main display. */
    enum class Screen {
        TOP,
        BOTTOM,
    }

    enum class Corner(val isLeft: Boolean, val isTop: Boolean) {
        TOP_LEFT(isLeft = true, isTop = true),
        TOP_RIGHT(isLeft = false, isTop = true),
        BOTTOM_LEFT(isLeft = true, isTop = false),
        BOTTOM_RIGHT(isLeft = false, isTop = false),
    }

    /** How much each monitor shows: [FULL] adds the CPU and GPU clocks, a temperature per unit and the system's memory. */
    enum class Look {
        MINIMAL,
        FULL,
    }

    enum class Layout {
        SINGLE_LINE,
        STACKED,
    }

    enum class TextSize(val sp: Float) {
        SMALL(11f),
        MEDIUM(13f),
        LARGE(16f),
    }
}

/** The values the performance overlay can show, in the order they're shown. */
enum class PerformanceMonitor {
    FPS,
    ONE_PERCENT_LOW,
    CPU,
    GPU,
    RAM,
    GPU_MEMORY,
    TEMPERATURE,
    // Drawn under the text, with the Full look and the stacked layout only
    FRAME_TIME_GRAPH,
}
