package me.magnum.melonds.common.opengl.shaders

import me.magnum.melonds.common.opengl.ShaderProgramSource
import me.magnum.melonds.common.opengl.ShaderProgramSource.TextureFiltering
import me.magnum.melonds.domain.model.FRAME_TEXTURE_HEIGHT

object SmoothFilterShaders {
    // Default shader with bilinear filtering, kept off the black bars of a wide frame.
    val LinearShader = ShaderProgramSource(
        TextureFiltering.LINEAR,
        DEFAULT_VERT_SHADER,
        PRECISION_HEADER +
                SCREEN_UNIFORMS +
                "varying vec2 uv;\n" +
                "varying float alpha;\n" +
                SCREEN_COLUMN_RANGE_FUNCTIONS +
                SAMPLE_COLUMNS_FUNCTIONS +
                "#ifdef DEBAND\n" +
                SCREEN_BAND_CONSTANTS +
                screenBandOnlyFunctions("texture2D") +
                DEBAND_FUNCTIONS +
                "#endif\n" +
                COLOR_FUNCTIONS +
                "void main()\n" +
                "{\n" +
                "    vec4 color = sampleColumns(uv, screenColumns(uv));\n" +
                "    vec3 rgb = color.bgr;\n" +
                "#ifdef DEBAND\n" +
                "    rgb = deband(uv, rgb, screenBand(uv));\n" +
                "#endif\n" +
                "    gl_FragColor = vec4(finishColor(rgb), alpha);\n" +
                "}"
    )

    // Author: Gigaherz
    // License: Public domain
    val LcdShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
            "attribute vec2 vPos;\n" +
                "attribute vec2 vUV;\n" +
                "attribute float vAlpha;\n" +
                "varying vec2 uv;\n" +
                "varying float alpha;\n" +
                "varying vec2 omega;\n" +
                "uniform float topScreenWidth;\n" +
                FRAME_LAYOUT_UNIFORM +
                "" +
                "void main() {\n" +
                "    gl_Position = vec4(vPos, 0.0, 1.0);\n" +
                "    uv = vUV;\n" +
                "    alpha = vAlpha;\n" +
                "    // The frame's rows, the constant without the WideMelon camera's margin as before it\n" +
                "    if (frameLayout.w == ${FRAME_TEXTURE_HEIGHT}.0) {\n" +
                "        omega = 3.141592654 * 2.0 * vec2(topScreenWidth, $FRAME_TEXTURE_HEIGHT);\n" +
                "    } else {\n" +
                "        omega = 3.141592654 * 2.0 * vec2(topScreenWidth, frameLayout.w);\n" +
                "    }\n" +
                "}",
        PRECISION_HEADER +
                "uniform sampler2D tex;\n" +
                "varying vec2 uv;\n" +
                "varying float alpha;\n" +
                "varying vec2 omega;\n" +
                "" +
                "/* configuration (higher values mean brighter image but reduced effect depth) */\n" +
                "const float brighten_scanlines = 16.0;\n" +
                "const float brighten_lcd = 4.0;\n" +
                "" +
                "const vec3 offsets = 3.141592654 * vec3(1.0/2.0,1.0/2.0 - 2.0/3.0,1.0/2.0-4.0/3.0);\n" +
                COLOR_FUNCTIONS +
                "" +
                "void main() {\n" +
                "    vec2 angle = uv * omega;\n" +
                "" +
                "    float yfactor = (brighten_scanlines + sin(angle.y)) / (brighten_scanlines + 1.0);\n" +
                "    vec3 xfactors = (brighten_lcd + sin(angle.x + offsets)) / (brighten_lcd + 1.0);\n" +
                "" +
                "    gl_FragColor.rgb = finishColor(yfactor * xfactors * texture2D(tex, uv).bgr);\n" +
                "    gl_FragColor.a = alpha;\n" +
                "}"
    )

    // Author: Themaister
    // This code is hereby placed in the public domain.
    val ScanlinesShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
            "attribute vec2 vPos;\n" +
                "attribute vec2 vUV;\n" +
                "attribute float vAlpha;\n" +
                "varying vec2 uv;\n" +
                "varying float alpha;\n" +
                "varying vec2 omega;\n" +
                "uniform float topScreenWidth;\n" +
                FRAME_LAYOUT_UNIFORM +
                "" +
                "void main()\n" +
                "{\n" +
                "    // In main(), since ES 1.00 globals can only start from constants\n" +
                "    float frameRows = frameLayout.w == ${FRAME_TEXTURE_HEIGHT}.0 ? ${FRAME_TEXTURE_HEIGHT}.0 : frameLayout.w;\n" +
                "    vec2 inputSize = vec2(topScreenWidth, frameRows);\n" +
                "    vec2 outputSize = vec2(topScreenWidth, frameRows);\n" +
                "    gl_Position = vec4(vPos, 0.0, 1.0);\n" +
                "    uv = vUV;\n" +
                "    vec2 textureSize = vec2(topScreenWidth, frameRows);\n" +
                "    alpha = vAlpha;\n" +
                "    omega = vec2(3.1415 * outputSize.x * textureSize.x / inputSize.x, 2.0 * 3.1415 * textureSize.y);\n" +
                "}",
        PRECISION_HEADER +
                "" +
                "uniform sampler2D tex;\n" +
                "varying float alpha;\n" +
                "varying vec2 uv;\n" +
                "varying vec2 omega;\n" +
                "" +
                "const float base_brightness = 0.95;\n" +
                "const vec2 sine_comp = vec2(0.05, 0.15);\n" +
                COLOR_FUNCTIONS +
                "" +
                "void main ()\n" +
                "{\n" +
                "    vec4 color = vec4(texture2D(tex, uv).bgr, alpha);\n" +
                "" +
                "    vec4 scanline = clamp(color * (base_brightness + dot(sine_comp * sin(uv * omega), vec2(1.0))), 0.0, 1.0);\n" +
                "    gl_FragColor = vec4(finishColor(scanline.rgb), scanline.a);\n" +
                "}"
    )

    // Fragment shader based on "Improved texture interpolation" by Iñigo Quílez
    // Original description: http://www.iquilezles.org/www/articles/texture/texture.htm
    val QuilezShader = ShaderProgramSource(
        TextureFiltering.LINEAR,
        DEFAULT_VERT_SHADER,
        PRECISION_HEADER +
                SCREEN_UNIFORMS +
                "varying float alpha;\n" +
                "varying vec2 uv;\n" +
                SCREEN_COLUMN_RANGE_FUNCTIONS +
                SAMPLE_COLUMNS_FUNCTIONS +
                "" +
                "vec4 getTexel(vec2 p) {\n" +
                "    p = p * texSize + vec2(0.5);\n" +
                "" +
                "    vec2 i = floor(p);\n" +
                "    vec2 f = p - i;\n" +
                "    f = f * f * f * (f * (f * 6.0 - vec2(15.0)) + vec2(10.0));\n" +
                "    p = i + f;\n" +
                "" +
                "    p = (p - vec2(0.5)) / texSize;\n" +
                "    return sampleColumns(p, screenColumns(uv));\n" +
                "}\n" +
                COLOR_FUNCTIONS +
                "" +
                "void main() {\n" +
                "    gl_FragColor = vec4(finishColor(getTexel(uv).bgr), alpha);\n" +
                "}"
    )

    // FXAA by Timothy Lottes (NVIDIA), the simple version, as a per-texel pre-pass.
    val FxaaPrePassShader = ShaderProgramSource(
        TextureFiltering.LINEAR,
        PRE_PASS_VERT_SHADER,
        PRECISION_HEADER +
                SCREEN_UNIFORMS +
                "varying vec2 uv;\n" +
                screenBandFunctions("texture2D") +
                "" +
                "const float FXAA_SPAN_MAX = 8.0;\n" +
                "const float FXAA_REDUCE_MUL = 1.0 / 8.0;\n" +
                "const float FXAA_REDUCE_MIN = 1.0 / 128.0;\n" +
                "// Minimum local contrast to count as an edge, relative to the brightest sample and absolute (for dark areas)\n" +
                "const float FXAA_EDGE_THRESHOLD = 1.0 / 8.0;\n" +
                "const float FXAA_EDGE_THRESHOLD_MIN = 1.0 / 16.0;\n" +
                "const vec3 luma = vec3(0.299, 0.587, 0.114);\n" +
                "" +
                "void main() {\n" +
                "    vec2 rcpFrame = 1.0 / texSize;\n" +
                "    vec4 band = screenBand(uv);\n" +
                "" +
                "    vec3 rgbNW = sampleScreen(uv + vec2(-0.5, -0.5) * rcpFrame, band);\n" +
                "    vec3 rgbNE = sampleScreen(uv + vec2(0.5, -0.5) * rcpFrame, band);\n" +
                "    vec3 rgbSW = sampleScreen(uv + vec2(-0.5, 0.5) * rcpFrame, band);\n" +
                "    vec3 rgbSE = sampleScreen(uv + vec2(0.5, 0.5) * rcpFrame, band);\n" +
                "    vec3 rgbM = sampleScreen(uv, band);\n" +
                "" +
                "    float lumaNW = dot(rgbNW, luma);\n" +
                "    float lumaNE = dot(rgbNE, luma);\n" +
                "    float lumaSW = dot(rgbSW, luma);\n" +
                "    float lumaSE = dot(rgbSE, luma);\n" +
                "    float lumaM = dot(rgbM, luma);\n" +
                "    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));\n" +
                "    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));\n" +
                "    if (lumaMax - lumaMin < max(FXAA_EDGE_THRESHOLD_MIN, lumaMax * FXAA_EDGE_THRESHOLD)) {\n" +
                "        gl_FragColor = vec4(rgbM.bgr, 1.0);\n" +
                "        return;\n" +
                "    }\n" +
                "" +
                "    vec2 dir;\n" +
                "    dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));\n" +
                "    dir.y = (lumaNW + lumaSW) - (lumaNE + lumaSE);\n" +
                "" +
                "    float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * FXAA_REDUCE_MUL), FXAA_REDUCE_MIN);\n" +
                "    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);\n" +
                "    dir = min(vec2(FXAA_SPAN_MAX), max(vec2(-FXAA_SPAN_MAX), dir * rcpDirMin)) * rcpFrame;\n" +
                "" +
                "    vec3 rgbA = 0.5 * (\n" +
                "        sampleScreen(uv + dir * (1.0 / 3.0 - 0.5), band) +\n" +
                "        sampleScreen(uv + dir * (2.0 / 3.0 - 0.5), band));\n" +
                "    vec3 rgbB = rgbA * 0.5 + 0.25 * (\n" +
                "        sampleScreen(uv + dir * -0.5, band) +\n" +
                "        sampleScreen(uv + dir * 0.5, band));\n" +
                "    float lumaB = dot(rgbB, luma);\n" +
                "" +
                "    vec3 color = rgbB;\n" +
                "    if (lumaB < lumaMin || lumaB > lumaMax) {\n" +
                "        color = rgbA;\n" +
                "    }\n" +
                "    // Swap back to the frame texture's channel order, since sampleScreen() reads the BGR texels as RGB\n" +
                "    gl_FragColor = vec4(color.bgr, 1.0);\n" +
                "}"
    )

    // Deband as a pre-pass so every filter and pre-pass sees the smoothed frame.
    val DebandPrePassShader = ShaderProgramSource(
        TextureFiltering.LINEAR,
        PRE_PASS_VERT_SHADER,
        PRECISION_HEADER +
                SCREEN_UNIFORMS +
                "varying vec2 uv;\n" +
                screenBandFunctions("texture2D") +
                DEBAND_FUNCTIONS +
                "" +
                "void main() {\n" +
                "    vec4 band = screenBand(uv);\n" +
                "    vec3 center = sampleScreen(uv, band);\n" +
                "    // Swap back to the frame texture's channel order, since sampleScreen() reads the BGR texels as RGB\n" +
                "    gl_FragColor = vec4(deband(uv, center, band).bgr, 1.0);\n" +
                "}"
    )

    // sharp-shimmerless by zadpos (Woohyun Kang), public domain; blends only across texel boundaries.
    val SharpShader = ShaderProgramSource(
        TextureFiltering.LINEAR,
        "#version 300 es\n" +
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
                "}",
        "#version 300 es\n" +
                "precision highp float;\n" +
                SCREEN_UNIFORMS +
                "in vec2 uv;\n" +
                "in float alpha;\n" +
                "out vec4 fragColor;\n" +
                screenBandFunctions("texture") +
                "#ifdef DEBAND\n" +
                DEBAND_FUNCTIONS +
                "#endif\n" +
                COLOR_FUNCTIONS +
                "" +
                "void main() {\n" +
                "    // Pixel center and size in texels, with fwidth() taken on t itself since it's continuous across the quad\n" +
                "    vec2 t = uv * texSize;\n" +
                "    vec2 d = clamp(fwidth(t), 0.00001, 1.0);\n" +
                "" +
                "    // Samples w texels past the center of the texel before farTexel, so the bilinear filter blends the 2 texels by area\n" +
                "    vec2 farEdge = t + 0.5 * d;\n" +
                "    vec2 farTexel = floor(farEdge);\n" +
                "    vec2 w = min((farEdge - farTexel) / d, 1.0);\n" +
                "    vec2 p = (farTexel - 0.5 + w) / texSize;\n" +
                "" +
                "    vec4 band = screenBand(uv);\n" +
                "    vec3 color = sampleScreen(p, band);\n" +
                "#ifdef DEBAND\n" +
                "    color = deband(p, color, band);\n" +
                "#endif\n" +
                "    fragColor = vec4(finishColor(color), alpha);\n" +
                "}"
    )
}
