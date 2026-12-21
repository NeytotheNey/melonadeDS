package me.magnum.melonds.common.opengl.shaders

import me.magnum.melonds.domain.model.FRAME_TEXTURE_HEIGHT
import me.magnum.melonds.domain.model.SCREEN_WIDTH

// Fragment shader precision: high where the GPU supports it, medium otherwise
internal const val PRECISION_HEADER = "#ifdef GL_FRAGMENT_PRECISION_HIGH\n" +
        "precision highp float;\n" +
        "#else\n" +
        "precision mediump float;\n" +
        "#endif\n"

internal const val DEFAULT_VERT_SHADER = "attribute vec2 vUV;\n" +
        "attribute vec2 vPos;\n" +
        "attribute float vAlpha;\n" +
        "varying vec2 uv;\n" +
        "varying float alpha;\n" +
        "void main()\n" +
        "{\n" +
        "    gl_Position = vec4(vPos, 0.0, 1.0);\n" +
        "    uv = vUV;\n" +
        "    alpha = vAlpha;\n" +
        "}"

// For pre-passes (see VideoFilter), which draw a full-target quad into a texture with nothing blended
internal const val PRE_PASS_VERT_SHADER = "attribute vec2 vPos;\n" +
        "attribute vec2 vUV;\n" +
        "varying vec2 uv;\n" +
        "void main()\n" +
        "{\n" +
        "    gl_Position = vec4(vPos, 0.0, 1.0);\n" +
        "    uv = vUV;\n" +
        "}"

// Pokefan531's nds-color profile (hunterk's Color Mangler, public domain) and Pokefan531 and hunterk's NSO GBA Color (mGBA's nso-gba-color.shader, sRGB, darken_screen 0.8); pow inputs are clamped.
internal const val COLOR_FUNCTIONS = "vec3 finishColor(vec3 rgb) {\n" +
        "#ifdef COLOR_CORRECTION\n" +
        "    vec3 c = pow(clamp(rgb, 0.0, 1.0), vec3(1.91)) * 0.89;\n" +
        "    // One column per input channel: new R = 0.87 R + 0.255 G - 0.125 B, new G = 0.1 R + 0.645 G + 0.255 B, new B = 0.1 R + 0.17 G + 0.73 B\n" +
        "    c = mat3(0.87, 0.1, 0.1, 0.255, 0.645, 0.17, -0.125, 0.255, 0.73) * c;\n" +
        "    return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 1.91));\n" +
        "#else\n" +
        "#ifdef GBA_COLOR_CORRECTION\n" +
        "    vec3 c = pow(clamp(rgb, 0.0, 1.0), vec3(3.0));\n" +
        "    // One column per input channel, as above\n" +
        "    c = mat3(0.865, 0.0575, 0.0575, 0.1225, 0.925, 0.1225, 0.0125, 0.0125, 0.82) * c;\n" +
        "    return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));\n" +
        "#else\n" +
        "    return rgb;\n" +
        "#endif\n" +
        "#endif\n" +
        "}\n"

internal const val DEFAULT_FRAG_SHADER = "precision mediump float;\n" +
        "uniform sampler2D tex;\n" +
        "varying vec2 uv;\n" +
        "varying float alpha;\n" +
        COLOR_FUNCTIONS +
        "void main()\n" +
        "{\n" +
        "    vec4 color = texture2D(tex, uv);\n" +
        "    gl_FragColor = vec4(finishColor(color.bgr), alpha);\n" +
        "}"

// x and y: top half end and bottom screen start (v); z: gap middle; w: frame height in DS pixels.
internal const val FRAME_LAYOUT_UNIFORM = "uniform vec4 frameLayout;\n"

// Sun shadows' guard band in DS pixels: left, right, top, bottom (Shader.setTopScreenGuard).
internal const val TOP_SCREEN_GUARD_UNIFORM = "uniform vec4 topScreenGuard;\n"

// screenColumns(p) is the u range a wide frame lets the non-wide screen sample.
internal const val SCREEN_COLUMN_RANGE_FUNCTIONS = "uniform float bottomScreenWide;\n" +
        FRAME_LAYOUT_UNIFORM +
        TOP_SCREEN_GUARD_UNIFORM +
        "vec2 screenColumns(vec2 p) {\n" +
        "    if ((p.y < frameLayout.z) == (bottomScreenWide < 0.5) || topScreenWidth <= ${SCREEN_WIDTH}.0) {\n" +
        "        return vec2(-1.0, 2.0);\n" +
        "    }\n" +
        "    float halfWidth = 0.5 * ${SCREEN_WIDTH}.0 / topScreenWidth;\n" +
        "    float halfTexel = 0.5 / texSize.x;\n" +
        "    float middle = 0.5 + 0.5 * (topScreenGuard.x - topScreenGuard.y) / topScreenWidth;\n" +
        "    return vec2(middle - halfWidth + halfTexel, middle + halfWidth - halfTexel);\n" +
        "}\n"

// Samples p unchanged when there's nothing to clamp, as any math on it can cost precision on some GPUs.
internal const val SAMPLE_COLUMNS_FUNCTIONS = "vec4 sampleColumns(vec2 p, vec2 columns) {\n" +
        "    if (columns.x < 0.0) {\n" +
        "        return texture2D(tex, p);\n" +
        "    }\n" +
        "    return texture2D(tex, vec2(clamp(p.x, columns.x, columns.y), p.y));\n" +
        "}\n"

// Both screens stack top first with a 2 row gap; filters needing the real texel size read texSize.

// tex, texSize and topScreenWidth (see above), as most filters declare them
internal const val SCREEN_UNIFORMS = "uniform sampler2D tex;\n" +
        "uniform vec2 texSize;\n" +
        "uniform float topScreenWidth;\n"

// Clamp samples to the fragment's own screen so the gap and the other screen never bleed in.
internal fun screenBandFunctions(textureFunction: String): String {
    return SCREEN_BAND_CONSTANTS +
            SCREEN_COLUMN_RANGE_FUNCTIONS +
            screenBandOnlyFunctions(textureFunction)
}

// From frameLayout, which SCREEN_COLUMN_RANGE_FUNCTIONS declares
internal const val SCREEN_BAND_CONSTANTS = "#define topScreenEnd frameLayout.x\n" +
        "#define bottomScreenStart frameLayout.y\n"

// screenBandFunctions() without SCREEN_BAND_CONSTANTS and SCREEN_COLUMN_RANGE_FUNCTIONS, for a shader that declares those itself
internal fun screenBandOnlyFunctions(textureFunction: String): String {
    return "// Range of v (xy) and u (zw) coordinates (texel centers) of the screen that contains p\n" +
            "vec4 screenBand(vec2 p) {\n" +
            "    vec2 band = p.y < frameLayout.z ? vec2(0.0, topScreenEnd) : vec2(bottomScreenStart, 1.0);\n" +
            "    float halfTexel = 0.5 / texSize.y;\n" +
            "    return vec4(band + vec2(halfTexel, -halfTexel), screenColumns(p));\n" +
            "}\n" +
            "vec3 sampleScreen(vec2 p, vec4 band) {\n" +
            "    return $textureFunction(tex, vec2(clamp(p.x, band.z, band.w), clamp(p.y, band.x, band.y))).bgr;\n" +
            "}\n"
}

// Deband after mpv's, with a per-sample threshold so detail isn't blurred; radii are in DS pixels.
internal const val DEBAND_FUNCTIONS = "// A bit over two 6 bit levels (one 5 bit level), per channel\n" +
        "const float DEBAND_THRESHOLD = 2.5 / 63.0;\n" +
        "const float DEBAND_RANGE = 3.0;\n" +
        "const float DEBAND_GRAIN = 1.0 / 255.0;\n" +
        "" +
        "// Hash without sine by Dave Hoskins (MIT), since sin() of big values is imprecise on mobile GPUs\n" +
        "float hash12(vec2 p) {\n" +
        "    vec3 p3 = fract(vec3(p.xyx) * 0.1031);\n" +
        "    p3 += dot(p3, p3.yzx + 33.33);\n" +
        "    return fract((p3.x + p3.y) * p3.z);\n" +
        "}\n" +
        "" +
        "// Whether every channel of s is within DEBAND_THRESHOLD of center\n" +
        "bool debandClose(vec3 s, vec3 center) {\n" +
        "    vec3 d = abs(s - center);\n" +
        "    return max(d.r, max(d.g, d.b)) < DEBAND_THRESHOLD;\n" +
        "}\n" +
        "" +
        "// Whether all 4 samples around p (offset and perpendicular, both ways) are close to center, with their average in average. Stops\n" +
        "// at the first sample that isn't close\n" +
        "bool debandRing(vec2 p, vec3 center, vec2 offset, vec2 perpendicular, vec4 band, out vec3 average) {\n" +
        "    vec3 s1 = sampleScreen(p + offset, band);\n" +
        "    if (!debandClose(s1, center)) {\n" +
        "        return false;\n" +
        "    }\n" +
        "    vec3 s2 = sampleScreen(p - offset, band);\n" +
        "    if (!debandClose(s2, center)) {\n" +
        "        return false;\n" +
        "    }\n" +
        "    vec3 s3 = sampleScreen(p + perpendicular, band);\n" +
        "    if (!debandClose(s3, center)) {\n" +
        "        return false;\n" +
        "    }\n" +
        "    vec3 s4 = sampleScreen(p - perpendicular, band);\n" +
        "    if (!debandClose(s4, center)) {\n" +
        "        return false;\n" +
        "    }\n" +
        "    average = (s1 + s2 + s3 + s4) * 0.25;\n" +
        "    return true;\n" +
        "}\n" +
        "" +
        "// center (RGB, as sampleScreen() reads it) debanded with the rings around p, clamped to 0-1\n" +
        "vec3 deband(vec2 p, vec3 center, vec4 band) {\n" +
        "    // Texels per DS pixel; the frame texture is frameLayout.w DS pixels high at any internal resolution (the constant without a\n" +
        "    // margin, as before it)\n" +
        "    float scale = frameLayout.w == ${FRAME_TEXTURE_HEIGHT}.0 ? texSize.y / ${FRAME_TEXTURE_HEIGHT}.0 : texSize.y / frameLayout.w;\n" +
        "    float angle = 6.2831853 * hash12(gl_FragCoord.xy);\n" +
        "    float radius = DEBAND_RANGE * scale * (0.5 + 0.5 * hash12(gl_FragCoord.yx + 17.0));\n" +
        "    vec2 offset = vec2(cos(angle), sin(angle)) * radius / texSize;\n" +
        "    // Rotated in texels, since the frame texture isn't square; scaling both by 2 or 4 later is exact\n" +
        "    vec2 texels = offset * texSize;\n" +
        "    vec2 perpendicular = vec2(-texels.y, texels.x) / texSize;\n" +
        "    vec3 result = center;\n" +
        "    vec3 average;\n" +
        "    // Farthest ring first, since it blends the most: the first that passes wins, so flat areas never sample the nearer ones\n" +
        "    if (debandRing(p, center, offset * 4.0, perpendicular * 4.0, band, average)) {\n" +
        "        result = average;\n" +
        "    } else if (debandRing(p, center, offset * 2.0, perpendicular * 2.0, band, average)) {\n" +
        "        result = average;\n" +
        "    } else if (debandRing(p, center, offset, perpendicular, band, average)) {\n" +
        "        result = average;\n" +
        "    }\n" +
        "    // Grain only where the color was changed, so flat areas and untouched detail stay clean\n" +
        "    if (result != center) {\n" +
        "        result += (hash12(gl_FragCoord.xy + 101.0) - 0.5) * DEBAND_GRAIN;\n" +
        "    }\n" +
        "    return clamp(result, 0.0, 1.0);\n" +
        "}\n"

internal const val DEPTH_DECODE_FUNCTION = "highp float decodeDepth(highp vec4 texel) {\n" +
        "    highp vec3 bytes = floor(texel.rgb * 255.0 + 0.5);\n" +
        "    highp float value = bytes.r * 65536.0 + bytes.g * 256.0 + bytes.b;\n" +
        "    if (value >= 16777215.0) {\n" +
        "        return 1.0;\n" +
        "    }\n" +
        "    // The largest float below 1\n" +
        "    return min(value / 16777215.0, 0.99999994);\n" +
        "}\n"

// depthValue is the 24-bit depth as a whole number, exact in highp floats; encodeDepth inverts it.
internal const val DEPTH_VALUE_FUNCTIONS = "highp float depthValue(highp vec4 texel) {\n" +
        "    highp vec3 bytes = floor(texel.rgb * 255.0 + 0.5);\n" +
        "    return bytes.r * 65536.0 + bytes.g * 256.0 + bytes.b;\n" +
        "}\n" +
        "bool isValue3D(highp float value) {\n" +
        "    return value > 0.0 && value < 16777215.0;\n" +
        "}\n" +
        "highp vec3 encodeDepth(highp float value) {\n" +
        "    value = clamp(floor(value + 0.5), 0.0, 16777215.0);\n" +
        "    highp float high = floor(value / 65536.0);\n" +
        "    highp float middle = floor((value - high * 65536.0) / 256.0);\n" +
        "    highp float low = value - high * 65536.0 - middle * 256.0;\n" +
        "    return vec3(high, middle, low) / 255.0;\n" +
        "}\n"

// The depth of field focus as DepthOfFieldFocusShader stores it: depth in RGB, all 0 for none.
internal const val FOCUS_DECODE_FUNCTION = "highp float decodeFocus(highp vec4 texel) {\n" +
        "    highp float depth = decodeDepth(texel);\n" +
        "    return depth > 0.0 ? depth : -1.0;\n" +
        "}\n"

// Depth of field view distances; needs DEPTH_DECODE_FUNCTION first.
internal const val DEPTH_DISTANCE_FUNCTIONS = "uniform highp vec4 depthProjection;\n" +
        "bool isWBuffered(highp vec4 texel) {\n" +
        "    return mod(floor(floor(texel.a * 255.0 + 0.5) / 4.0), 2.0) == 1.0;\n" +
        "}\n" +
        "highp float viewDistance(highp float depth, bool wbuffer) {\n" +
        "    highp float value = depth * 16777215.0;\n" +
        "    if (wbuffer) {\n" +
        "        return value / 4096.0;\n" +
        "    }\n" +
        "    highp float ndc = (value - 8388096.0) / 8388608.0;\n" +
        "    highp float denominator = depthProjection.x - ndc * depthProjection.y;\n" +
        "    if (denominator == 0.0) {\n" +
        "        return depth;\n" +
        "    }\n" +
        "    return (depthProjection.z - ndc * depthProjection.w) / denominator;\n" +
        "}\n"

// With LIGHTS, a pixel that is a light that is on (flag 32, bright enough) keeps its color.
internal const val LIGHT_EMISSIVE_FUNCTION = "#ifdef LIGHTS\n" +
        "uniform vec2 bloomLights;\n" +
        "bool isLitLight(highp vec4 depthTexel, vec3 color) {\n" +
        "    float flags = floor(depthTexel.a * 255.0 + 0.5);\n" +
        "    return mod(floor(flags / 32.0), 2.0) == 1.0 && max(color.r, max(color.g, color.b)) >= bloomLights.x;\n" +
        "}\n" +
        "#endif\n"
