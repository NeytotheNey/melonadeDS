package me.magnum.melonds.common.opengl.shaders

import me.magnum.melonds.common.opengl.ShaderProgramSource
import me.magnum.melonds.common.opengl.ShaderProgramSource.TextureFiltering
import me.magnum.melonds.domain.model.SCREEN_GAP
import me.magnum.melonds.domain.model.SCREEN_HEIGHT

object ScreenShaders {
    val BackgroundShader = ShaderProgramSource(
        TextureFiltering.LINEAR,
        "attribute vec2 vUV;\n" +
                "attribute vec2 vPos;\n" +
                "varying vec2 uv;\n" +
                "void main()\n" +
                "{\n" +
                "    gl_Position = vec4(vPos, 0.0, 1.0);\n" +
                "    uv = vUV;\n" +
                "}",
        "precision mediump float;\n" +
                "uniform sampler2D tex;\n" +
                "varying vec2 uv;\n" +
                "void main()\n" +
                "{\n" +
                "    vec4 color = texture2D(tex, uv);\n" +
                "    gl_FragColor = vec4(color.rgb, 1);\n" +
                "}"
    )

    // Soft shadow around each screen; uv is the distance outside the screen in radii
    val ScreenShadowShader = ShaderProgramSource(
        TextureFiltering.LINEAR,
        DEFAULT_VERT_SHADER,
        "precision mediump float;\n" +
                "varying vec2 uv;\n" +
                "varying float alpha;\n" +
                "void main()\n" +
                "{\n" +
                "    float dist = length(uv);\n" +
                "    gl_FragColor = vec4(0.0, 0.0, 0.0, alpha * (1.0 - smoothstep(0.0, 1.0, dist)));\n" +
                "}"
    )

    // Draws the premultiplied Lua overlay texture over a screen quad, blended with GL_ONE, GL_ONE_MINUS_SRC_ALPHA
    val OverlayShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
        DEFAULT_VERT_SHADER,
        PRECISION_HEADER +
                "uniform sampler2D tex;\n" +
                "varying vec2 uv;\n" +
                "varying float alpha;\n" +
                "void main()\n" +
                "{\n" +
                "    gl_FragColor = texture2D(tex, uv).bgra * alpha;\n" +
                "}"
    )

    val NoFilterShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
        DEFAULT_VERT_SHADER,
        DEFAULT_FRAG_SHADER
    )

    // comp1x: maps a texel of the full frame to its DS pixel in a screen the compositor drew at 1x.
    private const val HALVES_AT_1X_FUNCTIONS = "// x: the screens at 1x (bit 0 the top one), y: the frame's internal scale, z: the scale they were drawn at\n" +
            "uniform ivec3 halvesAt1x;\n" +
            FRAME_LAYOUT_UNIFORM +
            "int topHalfRows() {\n" +
            "    return int(frameLayout.w + 0.5) - ${SCREEN_GAP + SCREEN_HEIGHT};\n" +
            "}\n" +
            "bool isInScreenAt1x(ivec2 texel) {\n" +
            "    int scale = halvesAt1x.y;\n" +
            "    int topRows = topHalfRows();\n" +
            "    int screen = texel.y >= (topRows + ${SCREEN_GAP}) * scale ? 1 : 0;\n" +
            "    int rows = screen == 0 ? topRows : ${SCREEN_HEIGHT};\n" +
            "    return texel.y - screen * (topRows + ${SCREEN_GAP}) * scale < rows * scale && (halvesAt1x.x & (1 << screen)) != 0;\n" +
            "}\n" +
            "ivec2 sourceAt1x(ivec2 texel) {\n" +
            "    int scale = halvesAt1x.y;\n" +
            "    int up = scale / max(halvesAt1x.z, 1);\n" +
            "    int topRows = topHalfRows();\n" +
            "    int screen = texel.y >= (topRows + ${SCREEN_GAP}) * scale ? 1 : 0;\n" +
            "    int start = screen * (topRows + ${SCREEN_GAP}) * scale;\n" +
            "    return ivec2(min(texel.x / up, int(texSize.x) / up - 1), start + (texel.y - start) / up);\n" +
            "}\n"

    // GLSL ES 3.00 versions of DEFAULT_VERT_SHADER and PRE_PASS_VERT_SHADER, for the 1x shaders below (texelFetch())
    private const val DEFAULT_VERT_SHADER_300 = "#version 300 es\n" +
            "in vec2 vUV;\n" +
            "in vec2 vPos;\n" +
            "in float vAlpha;\n" +
            "out vec2 uv;\n" +
            "out float alpha;\n" +
            "void main()\n" +
            "{\n" +
            "    gl_Position = vec4(vPos, 0.0, 1.0);\n" +
            "    uv = vUV;\n" +
            "    alpha = vAlpha;\n" +
            "}"

    private const val PRE_PASS_VERT_SHADER_300 = "#version 300 es\n" +
            "in vec2 vPos;\n" +
            "in vec2 vUV;\n" +
            "out vec2 uv;\n" +
            "void main()\n" +
            "{\n" +
            "    gl_Position = vec4(vPos, 0.0, 1.0);\n" +
            "    uv = vUV;\n" +
            "}"

    val NoFilterHalvesAt1xShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
        DEFAULT_VERT_SHADER_300,
        "#version 300 es\n" +
                "precision mediump float;\n" +
                "precision highp int;\n" +
                "uniform sampler2D tex;\n" +
                "uniform highp vec2 texSize;\n" +
                "uniform highp usampler2D coordXTex;\n" +
                "uniform highp usampler2D coordYTex;\n" +
                HALVES_AT_1X_FUNCTIONS +
                "// mediump, as the default shader's\n" +
                "in vec2 uv;\n" +
                "in float alpha;\n" +
                "out vec4 fragColor;\n" +
                COLOR_FUNCTIONS +
                "void main()\n" +
                "{\n" +
                "    ivec2 texel = ivec2(int(texture(coordXTex, uv).r), int(texture(coordYTex, uv).r));\n" +
                "    vec4 color = isInScreenAt1x(texel) ? texelFetch(tex, sourceAt1x(texel), 0) : texture(tex, uv);\n" +
                "    fragColor = vec4(finishColor(color.bgr), alpha);\n" +
                "}"
    )

    // comp1x pre-pass: rebuilds the full frame from a frame with screens at 1x, texel for texel.
    val ExpandHalvesAt1xPrePassShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
        PRE_PASS_VERT_SHADER_300,
        "#version 300 es\n" +
                "precision highp float;\n" +
                "precision highp int;\n" +
                "uniform sampler2D tex;\n" +
                "uniform vec2 texSize;\n" +
                HALVES_AT_1X_FUNCTIONS +
                "in vec2 uv;\n" +
                "out vec4 fragColor;\n" +
                "void main()\n" +
                "{\n" +
                "    ivec2 texel = ivec2(floor(uv * texSize));\n" +
                "    fragColor = texelFetch(tex, isInScreenAt1x(texel) ? sourceAt1x(texel) : texel, 0);\n" +
                "}"
    )
}
