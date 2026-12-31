package me.magnum.melonds.common.opengl

/** A script's tilt-shift blur and color boost, one of [VideoFilterPipeline]'s effects, drawn by [PassChain.renderPass] through the passes of [pickTiltShiftPasses]; GL thread only. */
internal class TiltShiftEffect(programs: EffectPrograms, gpuMemory: KotlinGpuMemory) {
    private val tiltShiftPasses = EffectPasses(programs, ProgramSet.TILT_SHIFT_BLUR, { TiltShiftPasses(it, gpuMemory) })
    // For a script that only asks for the color boost right now, which needs none of the above
    private val tiltShiftColorPass = EffectPasses(programs, ProgramSet.TILT_SHIFT_COLOR, { PrePass(it.single(), 1, false, gpuMemory) })

    /** The blur's passes, null while their programs are built and if that failed. */
    fun getPasses(): TiltShiftPasses? = tiltShiftPasses.get()

    /** The same for the color boost's one pass. */
    fun getColorPass(): PrePass? = tiltShiftColorPass.get()

    class TiltShiftPasses(programs: List<Shader>, gpuMemory: KotlinGpuMemory) {
        val horizontal = PrePass(programs[0], 1, false, gpuMemory)
        val vertical = PrePass(programs[1], 1, false, gpuMemory)
    }
}
