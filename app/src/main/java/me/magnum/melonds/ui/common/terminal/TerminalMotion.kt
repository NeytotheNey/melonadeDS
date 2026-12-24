package me.magnum.melonds.ui.common.terminal

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.CubicBezierEasing
import androidx.compose.animation.core.Easing
import androidx.compose.animation.core.tween
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Modifier
import androidx.compose.ui.MotionDurationScale
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.graphics.drawscope.clipRect
import me.magnum.melonds.domain.model.TerminalEffects
import kotlin.math.floor

/** The motion that is allowed right now: the player's choice, or none while the system's animations are off. */
@Immutable
data class TerminalMotion(val effects: TerminalEffects) {
    /** The art that splits into the two screens when a game starts. */
    val splits get() = effects == TerminalEffects.FULL

    /** The title and the frozen frame that slip out of line. */
    val shears get() = effects == TerminalEffects.FULL

    /** The picture of a new save that appears row by row. */
    val prints get() = effects == TerminalEffects.FULL

    /** The name that moves down beside a game's picture, without an end. */
    val scrolls get() = effects == TerminalEffects.FULL

    /** The art of another game that wipes across. */
    val wipes get() = effects != TerminalEffects.OFF

    companion object {
        const val SPLIT_MS = 900
        const val SHEAR_MS = 180
        const val WIPE_MS = 200
        const val PRINT_MS = 400
    }
}

/** [effects] after the system's animator scale, where 0 counts as off; Views pass the scale they read themselves. */
fun terminalMotion(effects: TerminalEffects, animatorScale: Float) = TerminalMotion(if (animatorScale > 0f) effects else TerminalEffects.OFF)

/** The motion allowed here, kept current when the system's animator scale changes; Compose applies the scale to durations itself. */
@Composable
fun rememberTerminalMotion(): TerminalMotion {
    val effects = TerminalTheme.style.effects
    val scale = rememberCoroutineScope().coroutineContext[MotionDurationScale]?.scaleFactor ?: 1f
    return remember(effects, scale) { terminalMotion(effects, scale) }
}

/** Easing in [steps] equal jumps, the last one landing on the end. */
fun terminalSteps(steps: Int): Easing = Easing { floor(it * steps) / steps }

/** The ways a picture can appear. */
enum class TerminalReveal {
    /** Row by row from the top, only with full effects. */
    PRINT,

    /** Across from the left, with full and low effects. */
    WIPE,
}

private const val PRINT_STEPS = 12
private val PrintEasing = terminalSteps(PRINT_STEPS)
private val WipeEasing = CubicBezierEasing(0.3f, 0.6f, 0.2f, 1f)

/** Reveals this content once each time [key] changes, not when it first shows; what should be seen under it is the caller's. */
@Composable
fun Modifier.terminalReveal(reveal: TerminalReveal, key: Any?): Modifier {
    val motion = rememberTerminalMotion()
    val allowed = if (reveal == TerminalReveal.PRINT) motion.prints else motion.wipes
    val lastKey = remember { arrayOf(key) }
    val progress = remember(key) {
        val changed = lastKey[0] != key
        lastKey[0] = key
        Animatable(if (changed && allowed) 0f else 1f)
    }
    LaunchedEffect(progress, allowed) {
        if (allowed) {
            progress.animateTo(1f, if (reveal == TerminalReveal.PRINT) tween(TerminalMotion.PRINT_MS, easing = PrintEasing) else tween(TerminalMotion.WIPE_MS, easing = WipeEasing))
        } else {
            progress.snapTo(1f)
        }
    }
    return drawWithContent {
        val part = progress.value
        when {
            part >= 1f -> drawContent()
            reveal == TerminalReveal.PRINT -> clipRect(bottom = size.height * part) { this@drawWithContent.drawContent() }
            else -> clipRect(right = size.width * part) { this@drawWithContent.drawContent() }
        }
    }
}
