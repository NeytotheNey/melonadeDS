package me.magnum.melonds.common.opengl.shaders

import me.magnum.melonds.common.opengl.ShaderProgramSource
import me.magnum.melonds.common.opengl.ShaderProgramSource.TextureFiltering

object ShadeShaders {
    // The shading's values (Shader.setShade): its strength (x), the depth blur's radius in DS pixels (y) and its range in raw depth (z)
    private const val SHADE_UNIFORM = "uniform highp vec3 shade;\n"

    // Shading's first pass at DS resolution: averages the 3D depth texels of each DS pixel.
    val ShadeDownsamplePrePassShader get() = ShaderProgramSource(
        TextureFiltering.NEAREST,
        PRE_PASS_VERT_SHADER,
        PRECISION_HEADER +
                "varying vec2 uv;\n" +
                "uniform highp sampler2D tex;\n" +
                "uniform vec2 texSize;\n" +
                "uniform float topScreenWidth;\n" +
                FRAME_LAYOUT_UNIFORM +
                DEPTH_VALUE_FUNCTIONS +
                "" +
                "// Counts the depth texel at p (in DS pixels) if it's 3D, with scale depth texels per DS pixel, as a difference from the first 3D\n" +
                "// one (ref) so the sum stays exact\n" +
                "void addTap(vec2 p, vec2 scale, inout highp float ref, inout highp float sum, inout float count) {\n" +
                "    highp vec2 texel = min(floor(p * scale), texSize - 1.0) + 0.5;\n" +
                "    highp float value = depthValue(texture2D(tex, texel / texSize));\n" +
                "    if (!isValue3D(value)) {\n" +
                "        return;\n" +
                "    }\n" +
                "    if (count == 0.0) {\n" +
                "        ref = value;\n" +
                "    }\n" +
                "    sum += value - ref;\n" +
                "    count += 1.0;\n" +
                "}\n" +
                "" +
                "void main() {\n" +
                "    // The top screen's half in DS pixels and the depth texels per DS pixel, both whole numbers, so the taps land inside texels\n" +
                "    vec2 dsSize = floor(vec2(topScreenWidth, frameLayout.x * frameLayout.w) + 0.5);\n" +
                "    vec2 scale = max(floor(texSize / dsSize + 0.5), 1.0);\n" +
                "    vec2 dsPixel = floor(uv * dsSize);\n" +
                "    highp float ref = 0.0;\n" +
                "    highp float sum = 0.0;\n" +
                "    float count = 0.0;\n" +
                "    addTap(dsPixel + vec2(0.25, 0.25), scale, ref, sum, count);\n" +
                "    addTap(dsPixel + vec2(0.75, 0.25), scale, ref, sum, count);\n" +
                "    addTap(dsPixel + vec2(0.25, 0.75), scale, ref, sum, count);\n" +
                "    addTap(dsPixel + vec2(0.75, 0.75), scale, ref, sum, count);\n" +
                "    if (count == 0.0) {\n" +
                "        gl_FragColor = vec4(0.0);\n" +
                "        return;\n" +
                "    }\n" +
                "    gl_FragColor = vec4(encodeDepth(ref + sum / count), count / 4.0);\n" +
                "}"
    )

    // One direction of the shading's depth blur, a normalized convolution over 3D taps only.
    private fun shadeBlurPrePassShader(direction: String): ShaderProgramSource {
        return ShaderProgramSource(
            TextureFiltering.NEAREST,
            PRE_PASS_VERT_SHADER,
            PRECISION_HEADER +
                    "varying vec2 uv;\n" +
                    "uniform highp sampler2D tex;\n" +
                    "uniform vec2 texSize;\n" +
                    SHADE_UNIFORM +
                    DEPTH_VALUE_FUNCTIONS +
                    "" +
                    "const vec2 BLUR_DIRECTION = $direction;\n" +
                    "const int SHADE_MAX_RADIUS = 16;\n" +
                    "" +
                    "// Counts the texel at p by kernel times its A, as a difference from the first counted one (ref) so the sum keeps its precision\n" +
                    "void addTap(vec2 p, float kernel, inout highp float ref, inout highp float sum, inout float weights) {\n" +
                    "    // Clamping would read the edge texel again\n" +
                    "    if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0) {\n" +
                    "        return;\n" +
                    "    }\n" +
                    "    highp vec4 texel = texture2D(tex, p);\n" +
                    "    float weight = kernel * texel.a;\n" +
                    "    if (weight <= 0.0) {\n" +
                    "        return;\n" +
                    "    }\n" +
                    "    highp float value = depthValue(texel);\n" +
                    "    if (weights == 0.0) {\n" +
                    "        ref = value;\n" +
                    "    }\n" +
                    "    sum += weight * (value - ref);\n" +
                    "    weights += weight;\n" +
                    "}\n" +
                    "" +
                    "void main() {\n" +
                    "    vec2 tapStep = BLUR_DIRECTION / texSize;\n" +
                    "    float sigma = max(0.5 * shade.y, 0.5);\n" +
                    "    highp float ref = 0.0;\n" +
                    "    highp float sum = 0.0;\n" +
                    "    float weights = 0.0;\n" +
                    "    float kernels = 1.0;\n" +
                    "    addTap(uv, 1.0, ref, sum, weights);\n" +
                    "    for (int i = 1; i <= SHADE_MAX_RADIUS; i++) {\n" +
                    "        float x = float(i);\n" +
                    "        if (x > shade.y) {\n" +
                    "            break;\n" +
                    "        }\n" +
                    "        float kernel = exp(-0.5 * (x / sigma) * (x / sigma));\n" +
                    "        addTap(uv - tapStep * x, kernel, ref, sum, weights);\n" +
                    "        addTap(uv + tapStep * x, kernel, ref, sum, weights);\n" +
                    "        kernels += 2.0 * kernel;\n" +
                    "    }\n" +
                    "    if (weights <= 0.0) {\n" +
                    "        gl_FragColor = vec4(0.0);\n" +
                    "        return;\n" +
                    "    }\n" +
                    "    gl_FragColor = vec4(encodeDepth(ref + sum / weights), weights / kernels);\n" +
                    "}"
        )
    }

    // Built when a script first asks for shading (see VideoFilterPipeline), which runs them after the downsample pass in this order
    val ShadeBlurHorizontalPrePassShader get() = shadeBlurPrePassShader("vec2(1.0, 0.0)")
    val ShadeBlurVerticalPrePassShader get() = shadeBlurPrePassShader("vec2(0.0, 1.0)")

    // Shading's last pass: unsharp masking of depth, darkening 3D pixels farther than their surroundings.
    val ShadeApplyPrePassShader get() = ShaderProgramSource(
        TextureFiltering.NEAREST,
        PRE_PASS_VERT_SHADER,
        PRECISION_HEADER +
                "varying vec2 uv;\n" +
                "uniform sampler2D tex;\n" +
                "uniform float topScreenWidth;\n" +
                "uniform highp sampler2D shadeDepthTex;\n" +
                "uniform highp sampler2D shadeBlurTex;\n" +
                SHADE_UNIFORM +
                "uniform vec3 shadeColor;\n" +
                FRAME_LAYOUT_UNIFORM +
                "#define topScreenEnd frameLayout.x\n" +
                DEPTH_VALUE_FUNCTIONS +
                LIGHT_EMISSIVE_FUNCTION +
                "" +
                "// Counts the blurred depth's texel p (clamped onto its target of dsSize texels) by bilinear times its A, as a difference from\n" +
                "// the pixel's own depth\n" +
                "void addTap(vec2 p, vec2 dsSize, float bilinear, highp float depth, inout highp float sum, inout float weights) {\n" +
                "    highp vec4 texel = texture2D(shadeBlurTex, (clamp(p, vec2(0.0), dsSize - 1.0) + 0.5) / dsSize);\n" +
                "    float weight = bilinear * texel.a;\n" +
                "    if (weight <= 0.0) {\n" +
                "        return;\n" +
                "    }\n" +
                "    sum += weight * (depthValue(texel) - depth);\n" +
                "    weights += weight;\n" +
                "}\n" +
                "" +
                "void main() {\n" +
                "    vec4 texel = texture2D(tex, uv);\n" +
                "    // The gap and the DS bottom screen stay as they are\n" +
                "    if (uv.y >= topScreenEnd) {\n" +
                "        gl_FragColor = texel;\n" +
                "        return;\n" +
                "    }\n" +
                "    vec2 depthUv = vec2(uv.x, clamp(uv.y / topScreenEnd, 0.0, 1.0));\n" +
                "    highp vec4 depthTexel = texture2D(shadeDepthTex, depthUv);\n" +
                "    highp float depth = depthValue(depthTexel);\n" +
                "    if (!isValue3D(depth)) {\n" +
                "        gl_FragColor = texel;\n" +
                "        return;\n" +
                "    }\n" +
                "#ifdef LIGHTS\n" +
                "    // The frame texture's texels are BGR, which doesn't change the brightest channel\n" +
                "    if (isLitLight(depthTexel, texel.rgb)) {\n" +
                "        gl_FragColor = texel;\n" +
                "        return;\n" +
                "    }\n" +
                "#endif\n" +
                "" +
                "    vec2 dsSize = floor(vec2(topScreenWidth, topScreenEnd * frameLayout.w) + 0.5);\n" +
                "    vec2 p = depthUv * dsSize - 0.5;\n" +
                "    vec2 base = floor(p);\n" +
                "    vec2 f = p - base;\n" +
                "    highp float sum = 0.0;\n" +
                "    float weights = 0.0;\n" +
                "    addTap(base, dsSize, (1.0 - f.x) * (1.0 - f.y), depth, sum, weights);\n" +
                "    addTap(base + vec2(1.0, 0.0), dsSize, f.x * (1.0 - f.y), depth, sum, weights);\n" +
                "    addTap(base + vec2(0.0, 1.0), dsSize, (1.0 - f.x) * f.y, depth, sum, weights);\n" +
                "    addTap(base + vec2(1.0, 1.0), dsSize, f.x * f.y, depth, sum, weights);\n" +
                "    if (weights <= 0.0) {\n" +
                "        gl_FragColor = texel;\n" +
                "        return;\n" +
                "    }\n" +
                "" +
                "    // How much farther this pixel is than the blurred depth around it, in the depth's 24-bit steps\n" +
                "    highp float farther = -sum / weights;\n" +
                "    // Fades out from full blur coverage (weights) to half, since next to 2D or the edge only one side's 3D counts and a slope reads as farther\n" +
                "    float coverage = clamp(2.0 * weights - 1.0, 0.0, 1.0);\n" +
                "    float darkening = shade.x * coverage * clamp(farther / max(shade.z * 16777215.0, 1.0), 0.0, 1.0);\n" +
                "    // The frame texture's texels are BGR\n" +
                "    vec3 color = texel.bgr;\n" +
                "    gl_FragColor = vec4(mix(color, color * shadeColor, darkening).bgr, texel.a);\n" +
                "}"
    )
}
