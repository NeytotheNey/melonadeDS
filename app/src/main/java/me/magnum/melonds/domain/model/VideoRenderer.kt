package me.magnum.melonds.domain.model

enum class VideoRenderer(val renderer: Int) {
    SOFTWARE(0),
    OPENGL(1),
    COMPUTE(2),
    // A mode of the compute renderer (the same image); natively it is Compute with ComputeRenderSettings.sporkGL.
    SPORKGL(3),
}