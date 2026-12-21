package me.magnum.melonds.common.opengl.shaders

import me.magnum.melonds.common.opengl.ShaderProgramSource
import me.magnum.melonds.common.opengl.ShaderProgramSource.TextureFiltering
import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.SCREEN_WIDTH

object BloomShaders {
    // The bloom's values (Shader.setBloom): strength (x), threshold (y) and radius in DS pixels (z)
    private const val BLOOM_UNIFORM = "uniform vec3 bloom;\n"

    // Black, for the texels of a bloom target outside the DS top screen, which never glow
    private const val BLOOM_BLACK = "vec4(0.0, 0.0, 0.0, 1.0)"

    // Bloom's first pass at DS-native resolution: keeps what is brighter than the threshold.
    val BloomBrightPrePassShader get() = ShaderProgramSource(
        TextureFiltering.LINEAR,
        PRE_PASS_VERT_SHADER,
        PRECISION_HEADER +
                SCREEN_UNIFORMS +
                "varying vec2 uv;\n" +
                BLOOM_UNIFORM +
                screenBandFunctions("texture2D") +
                "" +
                "const vec3 BLOOM_LUMA = vec3(0.299, 0.587, 0.114);\n" +
                "// Half the soft knee's width, as a luma: the glow eases in from threshold - BLOOM_KNEE to threshold + BLOOM_KNEE\n" +
                "const float BLOOM_KNEE = 0.1;\n" +
                "" +
                "#ifdef LIGHTS\n" +
                "uniform highp sampler2D depthTex;\n" +
                "// The lights' threshold, as a brightest channel (x), and strength (y)\n" +
                "uniform vec2 bloomLights;\n" +
                DEPTH_DECODE_FUNCTION +
                "// sampleScreen(p, band) for the luma average (black where the depth isn't 3D with ONLY_3D), or black for a light, whose own\n" +
                "// glow by its brightest channel goes into lights instead\n" +
                "vec3 sampleTap(vec2 p, vec4 band, inout vec3 lights) {\n" +
                "    vec2 q = vec2(clamp(p.x, band.z, band.w), clamp(p.y, band.x, band.y));\n" +
                "    highp vec4 depthTexel = texture2D(depthTex, vec2(q.x, clamp(q.y / topScreenEnd, 0.0, 1.0)));\n" +
                "    highp float depth = decodeDepth(depthTexel);\n" +
                "    bool is3D = depth > 0.0 && depth < 1.0;\n" +
                "    float flags = floor(depthTexel.a * 255.0 + 0.5);\n" +
                "    if (is3D && mod(floor(flags / 32.0), 2.0) == 1.0) {\n" +
                "        vec3 light = texture2D(tex, q).bgr;\n" +
                "        float peak = max(light.r, max(light.g, light.b));\n" +
                "        float knee = clamp(peak - bloomLights.x + BLOOM_KNEE, 0.0, 2.0 * BLOOM_KNEE);\n" +
                "        knee = knee * knee / (4.0 * BLOOM_KNEE);\n" +
                "        lights += light * (max(knee, peak - bloomLights.x) / max(peak, 0.0001));\n" +
                "        return vec3(0.0);\n" +
                "    }\n" +
                "#ifdef ONLY_3D\n" +
                "    return is3D ? texture2D(tex, q).bgr : vec3(0.0);\n" +
                "#else\n" +
                "    return sampleScreen(p, band);\n" +
                "#endif\n" +
                "}\n" +
                "#elif defined(ONLY_3D)\n" +
                "uniform highp sampler2D depthTex;\n" +
                DEPTH_DECODE_FUNCTION +
                "// sampleScreen(p, band) where the frame's depth at that texel is 3D, black for 2D over the 3D and for what's behind it\n" +
                "vec3 sampleTap(vec2 p, vec4 band) {\n" +
                "    vec2 q = vec2(clamp(p.x, band.z, band.w), clamp(p.y, band.x, band.y));\n" +
                "    highp float depth = decodeDepth(texture2D(depthTex, vec2(q.x, clamp(q.y / topScreenEnd, 0.0, 1.0))));\n" +
                "    return depth > 0.0 && depth < 1.0 ? texture2D(tex, q).bgr : vec3(0.0);\n" +
                "}\n" +
                "#else\n" +
                "vec3 sampleTap(vec2 p, vec4 band) {\n" +
                "    return sampleScreen(p, band);\n" +
                "}\n" +
                "#endif\n" +
                "" +
                "void main() {\n" +
                "    vec4 band = screenBand(uv);\n" +
                "    // The gap, the DS bottom screen, and the sides beside the top screen when only the bottom one is wide\n" +
                "    if (uv.y >= topScreenEnd || (band.z >= 0.0 && (uv.x < band.z || uv.x > band.w))) {\n" +
                "        gl_FragColor = $BLOOM_BLACK;\n" +
                "        return;\n" +
                "    }\n" +
                "" +
                "    // A quarter of this pass's texel, which is one DS pixel\n" +
                "    vec2 tap = 0.25 / vec2(topScreenWidth, frameLayout.w);\n" +
                "#ifdef LIGHTS\n" +
                "    vec3 lights = vec3(0.0);\n" +
                "    vec3 color = 0.25 * (\n" +
                "        sampleTap(uv - tap, band, lights) + sampleTap(uv + tap, band, lights) +\n" +
                "        sampleTap(uv + vec2(tap.x, -tap.y), band, lights) + sampleTap(uv + vec2(-tap.x, tap.y), band, lights));\n" +
                "#else\n" +
                "    vec3 color = 0.25 * (\n" +
                "        sampleTap(uv - tap, band) + sampleTap(uv + tap, band) +\n" +
                "        sampleTap(uv + vec2(tap.x, -tap.y), band) + sampleTap(uv + vec2(-tap.x, tap.y), band));\n" +
                "#endif\n" +
                "    float luma = dot(color, BLOOM_LUMA);\n" +
                "    float knee = clamp(luma - bloom.y + BLOOM_KNEE, 0.0, 2.0 * BLOOM_KNEE);\n" +
                "    knee = knee * knee / (4.0 * BLOOM_KNEE);\n" +
                "    float weight = max(knee, luma - bloom.y) / max(luma, 0.0001);\n" +
                "    // Swap back to the frame texture's channel order, since sampleScreen() reads the BGR texels as RGB\n" +
                "#ifdef LIGHTS\n" +
                "    gl_FragColor = vec4((color * weight + 0.25 * bloomLights.y * lights).bgr, 1.0);\n" +
                "#else\n" +
                "    gl_FragColor = vec4((color * weight).bgr, 1.0);\n" +
                "#endif\n" +
                "}"
    )

    // One direction of the bloom's Gaussian blur at DS-native resolution.
    private fun bloomBlurPrePassShader(direction: String): ShaderProgramSource {
        return ShaderProgramSource(
            TextureFiltering.LINEAR,
            PRE_PASS_VERT_SHADER,
            PRECISION_HEADER +
                    SCREEN_UNIFORMS +
                    "varying vec2 uv;\n" +
                    BLOOM_UNIFORM +
                    screenBandFunctions("texture2D") +
                    "" +
                    "const vec2 BLUR_DIRECTION = $direction;\n" +
                    "// A Gaussian whose sigma is 2 samples at offsets of 0 to 4 samples, adding up to 1\n" +
                    "const float WEIGHT_0 = 0.204162;\n" +
                    "const float WEIGHT_1 = 0.180174;\n" +
                    "const float WEIGHT_2 = 0.123832;\n" +
                    "const float WEIGHT_3 = 0.066282;\n" +
                    "const float WEIGHT_4 = 0.027631;\n" +
                    "" +
                    "void main() {\n" +
                    "    // Only the DS top screen has a glow\n" +
                    "    if (uv.y >= topScreenEnd) {\n" +
                    "        gl_FragColor = $BLOOM_BLACK;\n" +
                    "        return;\n" +
                    "    }\n" +
                    "" +
                    "    // This pass's texels are DS pixels\n" +
                    "    vec4 band = screenBand(uv);\n" +
                    "    vec2 spacing = BLUR_DIRECTION * bloom.z / 4.0 / texSize;\n" +
                    "    vec3 color = WEIGHT_0 * sampleScreen(uv, band);\n" +
                    "    color += WEIGHT_1 * (sampleScreen(uv - spacing, band) + sampleScreen(uv + spacing, band));\n" +
                    "    color += WEIGHT_2 * (sampleScreen(uv - spacing * 2.0, band) + sampleScreen(uv + spacing * 2.0, band));\n" +
                    "    color += WEIGHT_3 * (sampleScreen(uv - spacing * 3.0, band) + sampleScreen(uv + spacing * 3.0, band));\n" +
                    "    color += WEIGHT_4 * (sampleScreen(uv - spacing * 4.0, band) + sampleScreen(uv + spacing * 4.0, band));\n" +
                    "    // Swap back to the frame texture's channel order, since sampleScreen() reads the BGR texels as RGB\n" +
                    "    gl_FragColor = vec4(color.bgr, 1.0);\n" +
                    "}"
        )
    }

    // Built when a script first asks for a glow (see VideoFilterPipeline), which runs them after the bright pass in this order
    val BloomBlurHorizontalPrePassShader get() = bloomBlurPrePassShader("vec2(1.0, 0.0)")
    val BloomBlurVerticalPrePassShader get() = bloomBlurPrePassShader("vec2(0.0, 1.0)")

    // Bloom's last pass: adds the blurred glow, then the vignette, on the top screen only.
    val BloomCombinePrePassShader get() = ShaderProgramSource(
        TextureFiltering.LINEAR,
        PRE_PASS_VERT_SHADER,
        PRECISION_HEADER +
                SCREEN_UNIFORMS +
                "varying vec2 uv;\n" +
                "#ifndef NO_GLOW\n" +
                "uniform sampler2D glowTex;\n" +
                BLOOM_UNIFORM +
                "#endif\n" +
                "#ifdef HAZE\n" +
                "uniform highp sampler2D hazeDepthTex;\n" +
                "// The haze's strength (x), and where it starts (y) and how far it eases in (z) in raw depth\n" +
                "uniform highp vec3 haze;\n" +
                "uniform vec3 hazeColor;\n" +
                DEPTH_DECODE_FUNCTION +
                "#endif\n" +
                "// The vignette's strength (x) and where it starts (y)\n" +
                "uniform vec2 vignette;\n" +
                "// The sun shadows' guard band: the columns on each side of the top screen and rows above and below it that are filtered but\n" +
                "// not shown\n" +
                TOP_SCREEN_GUARD_UNIFORM +
                "uniform float bottomScreenWide;\n" +
                FRAME_LAYOUT_UNIFORM +
                "#define topScreenEnd frameLayout.x\n" +
                "" +
                "// The DS top screen's columns (xy) and its SCREEN_HEIGHT rows inside the camera's margin (zw), as u and v coordinates\n" +
                "vec4 topScreenRect() {\n" +
                "    bool isNarrow = bottomScreenWide > 0.5 && topScreenWidth > ${SCREEN_WIDTH}.0;\n" +
                "    float halfWidth = isNarrow ? 0.5 * ${SCREEN_WIDTH}.0 / topScreenWidth : 0.5;\n" +
                "    float middle = isNarrow ? 0.5 + 0.5 * (topScreenGuard.x - topScreenGuard.y) / topScreenWidth : 0.5;\n" +
                "    float margin = (topScreenEnd * frameLayout.w - ${SCREEN_HEIGHT}.0) * 0.5 + 0.5 * (topScreenGuard.z - topScreenGuard.w);\n" +
                "    return vec4(middle - halfWidth, middle + halfWidth, margin / frameLayout.w, (margin + ${SCREEN_HEIGHT}.0) / frameLayout.w);\n" +
                "}\n" +
                "" +
                "void main() {\n" +
                "    vec3 texel = texture2D(tex, uv).rgb;\n" +
                "    // The gap and the DS bottom screen stay as they are\n" +
                "    if (uv.y >= topScreenEnd) {\n" +
                "        gl_FragColor = vec4(texel, 1.0);\n" +
                "        return;\n" +
                "    }\n" +
                "" +
                "    vec3 color = texel.bgr;\n" +
                "    vec4 rect = topScreenRect();\n" +
                "    // Both in DS pixels, so the darkening is round on the screen whatever its width\n" +
                "    vec2 dsPixels = vec2(topScreenWidth, frameLayout.w);\n" +
                "#ifdef HAZE\n" +
                "    highp float depth = decodeDepth(texture2D(hazeDepthTex, vec2(uv.x, clamp(uv.y / topScreenEnd, 0.0, 1.0))));\n" +
                "    if (depth > 0.0 && depth < 1.0) {\n" +
                "        color = mix(color, hazeColor, haze.x * smoothstep(haze.y, haze.y + max(haze.z, 0.000001), depth));\n" +
                "    }\n" +
                "#endif\n" +
                "#ifndef NO_GLOW\n" +
                "    // Kept on the glow's texel centers inside the top screen, so the black around it doesn't darken its edges\n" +
                "    vec2 glowHalfTexel = 0.5 / dsPixels;\n" +
                "    vec2 glowUv = clamp(uv, vec2(rect.x, 0.0) + glowHalfTexel, vec2(rect.y, topScreenEnd) - glowHalfTexel);\n" +
                "    color += bloom.x * texture2D(glowTex, glowUv).bgr;\n" +
                "#endif\n" +
                "    // The vignette goes over the top screen as it's shown, without the guard band's columns (its rows are the 192 already)\n" +
                "    vec4 shown = rect;\n" +
                "    if (!(bottomScreenWide > 0.5 && topScreenWidth > ${SCREEN_WIDTH}.0)) {\n" +
                "        shown.xy += vec2(topScreenGuard.x / topScreenWidth, -(topScreenGuard.y / topScreenWidth));\n" +
                "    }\n" +
                "    vec2 offset = (uv - 0.5 * (shown.xz + shown.yw)) * dsPixels;\n" +
                "    vec2 halfSize = 0.5 * (shown.yw - shown.xz) * dsPixels;\n" +
                "    float t = clamp((length(offset) / length(halfSize) - vignette.y) / max(1.0 - vignette.y, 0.001), 0.0, 1.0);\n" +
                "    color *= 1.0 - vignette.x * t * t * (3.0 - 2.0 * t);\n" +
                "    gl_FragColor = vec4(clamp(color, 0.0, 1.0).bgr, 1.0);\n" +
                "}"
    )
}
