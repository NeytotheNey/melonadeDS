package me.magnum.melonds.common.opengl

class ShaderProgramSource internal constructor(val textureFiltering: TextureFiltering, val vertexShaderSource: String, val fragmentShaderSource: String) {
    enum class TextureFiltering {
        NEAREST,
        LINEAR
    }
}
