package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.common.opengl.shaders.ScreenShaders

object ShaderFactory {
    private const val TAG = "ShaderFactory"

    /** Compiles and links [source] with the define of [screenColors]; a failed build is logged but returned. */
    fun createShaderProgram(source: ShaderProgramSource, screenColors: ScreenColors = ScreenColors.NONE): Shader {
        return buildShaderProgram(source, screenColors, deleteOnFailure = false)!!
    }

    /** Like [createShaderProgram] but returns null and cleans up if the build fails. */
    fun createShaderProgramOrNull(
        source: ShaderProgramSource,
        screenColors: ScreenColors = ScreenColors.NONE,
        extraDefines: List<String> = emptyList(),
        name: String = "",
    ): Shader? {
        return buildShaderProgram(source, screenColors, deleteOnFailure = true, extraDefines, name)
    }

    /** Like [createShaderProgram] for the screen shader, falling back to the no-filter shader. */
    fun createScreenShaderProgram(source: ShaderProgramSource, screenColors: ScreenColors = ScreenColors.NONE, onFallback: (() -> Unit)? = null): Shader {
        if (source === ScreenShaders.NoFilterShader) {
            return createShaderProgram(source, screenColors)
        }

        return createShaderProgramOrNull(source, screenColors) ?: run {
            Log.e(TAG, "Screen shader failed to build. Falling back to no filter")
            onFallback?.invoke()
            createShaderProgram(ScreenShaders.NoFilterShader, screenColors)
        }
    }

    private fun buildShaderProgram(
        source: ShaderProgramSource,
        screenColors: ScreenColors,
        deleteOnFailure: Boolean,
        extraDefines: List<String> = emptyList(),
        name: String = "",
    ): Shader? {
        val vertexShader = createShader(GLES30.GL_VERTEX_SHADER, source.vertexShaderSource)
        val fragmentCode = fragmentShaderSource(source, screenColors, extraDefines)
        val fragmentShader = createShader(GLES30.GL_FRAGMENT_SHADER, fragmentCode)
        val shaderProgram = createShaderProgram(vertexShader, fragmentShader)

        if (deleteOnFailure && !(isShaderCompiled(vertexShader) && isShaderCompiled(fragmentShader) && isProgramLinked(shaderProgram))) {
            GLES30.glDeleteShader(vertexShader)
            GLES30.glDeleteShader(fragmentShader)
            GLES30.glDeleteProgram(shaderProgram)
            return null
        }

        val textureFilter = when (source.textureFiltering) {
            ShaderProgramSource.TextureFiltering.NEAREST -> GLES30.GL_NEAREST
            ShaderProgramSource.TextureFiltering.LINEAR -> GLES30.GL_LINEAR
        }

        return Shader(vertexShader, fragmentShader, shaderProgram, textureFilter, name)
    }

    /** The fragment shader as compiled, with the define of [screenColors] and [extraDefines]; pure so tests can read it. */
    internal fun fragmentShaderSource(source: ShaderProgramSource, screenColors: ScreenColors, extraDefines: List<String> = emptyList()): String {
        val names = listOfNotNull(screenColors.define) + extraDefines
        return addDefines(source.fragmentShaderSource, names)
    }

    private fun addDefines(code: String, names: List<String>): String {
        if (names.isEmpty()) {
            return code
        }
        val defines = names.joinToString("") { "#define $it\n" }
        // Nothing but comments and whitespace can come before #version, so the defines go on the line after it
        if (code.startsWith("#version")) {
            val versionLineEnd = code.indexOf('\n')
            if (versionLineEnd >= 0) {
                return code.substring(0, versionLineEnd + 1) + defines + code.substring(versionLineEnd + 1)
            }
        }
        return defines + code
    }

    private fun createShaderProgram(vertexShader: Int, fragmentShader: Int): Int {
        val program = GLES30.glCreateProgram()
        GLES30.glAttachShader(program, vertexShader)
        GLES30.glAttachShader(program, fragmentShader)
        GLES30.glLinkProgram(program)

        if (!isProgramLinked(program)) {
            Log.e(TAG, GLES30.glGetProgramInfoLog(program))
        }

        return program
    }

    private fun createShader(shaderType: Int, code: String): Int {
        val shader = GLES30.glCreateShader(shaderType)
        GLES30.glShaderSource(shader, code)
        GLES30.glCompileShader(shader)

        if (!isShaderCompiled(shader)) {
            Log.e(TAG, GLES30.glGetShaderInfoLog(shader))
        }

        return shader
    }

    private fun isShaderCompiled(shader: Int): Boolean {
        val result = IntArray(1)
        GLES30.glGetShaderiv(shader, GLES30.GL_COMPILE_STATUS, result, 0)
        return result[0] != GLES30.GL_FALSE
    }

    private fun isProgramLinked(program: Int): Boolean {
        val result = IntArray(1)
        GLES30.glGetProgramiv(program, GLES30.GL_LINK_STATUS, result, 0)
        return result[0] != GLES30.GL_FALSE
    }
}
