package me.magnum.melonds.common.opengl

import me.magnum.melonds.domain.model.VideoFiltering
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.Shade
import me.magnum.melonds.domain.model.render.Sun
import me.magnum.melonds.domain.model.render.TiltShift

/** What a renderer's pre-pass output depends on besides the frame: renderers with equal inputs make the same output; reused, GL thread only. */
data class PrePassInputs(
    var filtering: VideoFiltering? = null,
    var screenColors: ScreenColors = ScreenColors.NONE,
    var deband: Boolean = false,
    var isBottomScreenWide: Boolean = false,
    var foldDeband: Boolean = false,
    var tiltShift: TiltShift? = null,
    var bloom: Bloom? = null,
    var depthOfField: DepthOfField? = null,
    var shade: Shade? = null,
    var sun: Sun? = null,
)

/** The first complete pre-pass output of one present, which a later surface with equal [PrePassInputs] draws instead of running its own passes; render thread only. */
class SharedPrePassOutput {
    private var inputs: PrePassInputs? = null
    private var output: FilterOutput? = null

    /** Forgets the output before a new present, as its pipeline may be rebuilt or deleted between presents. */
    fun clear() {
        inputs = null
        output = null
    }

    /** Keeps [output] unless another renderer's is kept already; neither object may change until [clear]. */
    fun offer(inputs: PrePassInputs, output: FilterOutput) {
        if (this.output == null) {
            this.inputs = inputs
            this.output = output
        }
    }

    /** The kept output if it was made from inputs equal to [inputs], else null. */
    fun find(inputs: PrePassInputs): FilterOutput? = if (this.inputs == inputs) output else null
}
