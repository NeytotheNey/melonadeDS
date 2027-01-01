package me.magnum.melonds.common.opengl.shaders

import me.magnum.melonds.common.opengl.ShaderProgramSource
import me.magnum.melonds.common.opengl.ShaderProgramSource.TextureFiltering

object DepthOfFieldShaders {
    val DepthOfFieldFocusShader get() = ShaderProgramSource(
        TextureFiltering.NEAREST,
        PRE_PASS_VERT_SHADER,
        PRECISION_HEADER +
                "varying vec2 uv;\n" +
                "uniform highp sampler2D tex;\n" +
                "uniform float topScreenWidth;\n" +
                FRAME_LAYOUT_UNIFORM +
                "uniform vec3 depthOfField;\n" +
                "uniform vec4 depthFocus;\n" +
                "uniform highp sampler2D depthTex;\n" +
                "" +
                "// The fallback's search rings around the focus point in DS pixels, the far one only when the near one finds no 3D\n" +
                "const float FOCUS_NEAR = 3.0;\n" +
                "const float FOCUS_FAR = 6.0;\n" +
                "// The flat 3D search: FLAT_ROWS rows FLAT_STEP DS pixels apart up from the point, in 3 columns, each against the depth below it\n" +
                "const float FLAT_STEP = 3.0;\n" +
                "const int FLAT_ROWS = 7;\n" +
                "// A few of the DS's 24-bit depth steps, where White's floor changes by hundreds over 3 pixels\n" +
                "const highp float FLAT_TOLERANCE = 2.5 / 16777215.0;\n" +
                "const float HOLD_LIMIT = 255.0;\n" +
                "" +
                DEPTH_DECODE_FUNCTION +
                FOCUS_DECODE_FUNCTION +
                DEPTH_DISTANCE_FUNCTIONS +
                "highp float depthAt(vec2 p) {\n" +
                "    return decodeDepth(texture2D(depthTex, p));\n" +
                "}\n" +
                "" +
                "// Whether the 3D nearer3D() found is W-buffered, which all of a scene's is\n" +
                "bool nearestWBuffered = false;\n" +
                "" +
                "bool is3D(highp float depth) {\n" +
                "    return depth > 0.0 && depth < 1.0;\n" +
                "}\n" +
                "" +
                "// One DS pixel as u and v of depthTex, which is the top screen's half of the frame\n" +
                "vec2 dsPixel() {\n" +
                "    return 1.0 / vec2(topScreenWidth, frameLayout.x * frameLayout.w);\n" +
                "}\n" +
                "" +
                "// The nearer of nearest and the depth at p if that's 3D, so a negative nearest means none yet\n" +
                "highp float nearer3D(highp float nearest, vec2 p) {\n" +
                "    highp vec4 texel = texture2D(depthTex, p);\n" +
                "    highp float depth = decodeDepth(texel);\n" +
                "    if (!is3D(depth)) {\n" +
                "        return nearest;\n" +
                "    }\n" +
                "    nearestWBuffered = isWBuffered(texel);\n" +
                "    return nearest < 0.0 ? depth : min(nearest, depth);\n" +
                "}\n" +
                "" +
                "// The nearest of nearest and the 3D at the four points ringPixels DS pixels from the focus point, negative for none\n" +
                "highp float nearestOnRing(highp float nearest, float ringPixels) {\n" +
                "    vec2 ringStep = ringPixels * dsPixel();\n" +
                "    nearest = nearer3D(nearest, depthFocus.yz + vec2(ringStep.x, 0.0));\n" +
                "    nearest = nearer3D(nearest, depthFocus.yz - vec2(ringStep.x, 0.0));\n" +
                "    nearest = nearer3D(nearest, depthFocus.yz + vec2(0.0, ringStep.y));\n" +
                "    return nearer3D(nearest, depthFocus.yz - vec2(0.0, ringStep.y));\n" +
                "}\n" +
                "" +
                "// The nearest flat 3D at and above the focus point (see above), negative for none\n" +
                "highp float nearestFlat() {\n" +
                "    vec2 flatStep = FLAT_STEP * dsPixel();\n" +
                "    highp float nearest = -1.0;\n" +
                "    for (int row = 0; row < FLAT_ROWS; row++) {\n" +
                "        for (int column = -1; column <= 1; column++) {\n" +
                "            vec2 p = depthFocus.yz + vec2(float(column) * flatStep.x, -float(row) * flatStep.y);\n" +
                "            // Above the depth texture's top, clamping would read its top row for both and call it flat\n" +
                "            if (p.y < 0.0) {\n" +
                "                continue;\n" +
                "            }\n" +
                "            highp float depth = depthAt(p);\n" +
                "            highp float below = depthAt(p + vec2(0.0, flatStep.y));\n" +
                "            if (is3D(depth) && is3D(below) && abs(depth - below) <= FLAT_TOLERANCE) {\n" +
                "                nearest = nearest < 0.0 ? depth : min(nearest, depth);\n" +
                "            }\n" +
                "        }\n" +
                "    }\n" +
                "    return nearest;\n" +
                "}\n" +
                "" +
                "// The stored focus: the 24-bit depth in RGB with the high byte in R (all 0 for none), and the hold's age in A\n" +
                "vec4 encodeFocus(highp float depth, float age) {\n" +
                "    if (depth < 0.0) {\n" +
                "        return vec4(0.0, 0.0, 0.0, age / 255.0);\n" +
                "    }\n" +
                "    highp float value = clamp(floor(depth * 16777215.0 + 0.5), 1.0, 16777215.0);\n" +
                "    highp float high = floor(value / 65536.0);\n" +
                "    highp float middle = floor((value - high * 65536.0) / 256.0);\n" +
                "    highp float low = value - high * 65536.0 - middle * 256.0;\n" +
                "    return vec4(vec3(high, middle, low) / 255.0, age / 255.0);\n" +
                "}\n" +
                "" +
                "void main() {\n" +
                "    if (depthFocus.x >= 0.0) {\n" +
                "        gl_FragColor = encodeFocus(depthFocus.x, HOLD_LIMIT);\n" +
                "        return;\n" +
                "    }\n" +
                "    highp float flatDepth = nearestFlat();\n" +
                "    if (flatDepth >= 0.0) {\n" +
                "        gl_FragColor = encodeFocus(flatDepth, 0.0);\n" +
                "        return;\n" +
                "    }\n" +
                "" +
                "    highp float nearest = nearestOnRing(nearer3D(-1.0, depthFocus.yz), FOCUS_NEAR);\n" +
                "    if (nearest < 0.0) {\n" +
                "        nearest = nearestOnRing(-1.0, FOCUS_FAR);\n" +
                "    }\n" +
                "    highp vec4 last = texture2D(tex, vec2(0.5));\n" +
                "    highp float lastFocus = decodeFocus(last);\n" +
                "    float age = floor(last.a * 255.0 + 0.5);\n" +
                "    if (nearest < 0.0 || lastFocus < 0.0 || age >= HOLD_LIMIT) {\n" +
                "        gl_FragColor = encodeFocus(nearest, HOLD_LIMIT);\n" +
                "        return;\n" +
                "    }\n" +
                "    // Within a hold, only something nearer than the sharp range keeps the last focus, and the hold's time runs on either way\n" +
                "    age = min(age + depthFocus.w, HOLD_LIMIT);\n" +
                "    highp float lastDistance = viewDistance(lastFocus, nearestWBuffered);\n" +
                "    highp float nearestDistance = max(viewDistance(nearest, nearestWBuffered), 0.001);\n" +
                "    gl_FragColor = encodeFocus(lastDistance / nearestDistance - 1.0 > depthOfField.y ? lastFocus : nearest, age);\n" +
                "}"
    )

    // Each texel's blur radius as its share of the full one, a 16-bit number in R (high byte) and G; with HAZE the haze's share of its strength in B
    val DepthOfFieldRadiusPrePassShader get() = ShaderProgramSource(
        TextureFiltering.LINEAR,
        PRE_PASS_VERT_SHADER,
        PRECISION_HEADER +
                "varying vec2 uv;\n" +
                "uniform vec3 depthOfField;\n" +
                "uniform highp sampler2D depthTex;\n" +
                "uniform highp sampler2D focusTex;\n" +
                FRAME_LAYOUT_UNIFORM +
                "#define topScreenEnd frameLayout.x\n" +
                "#ifdef HAZE\n" +
                "uniform highp vec3 haze;\n" +
                "#endif\n" +
                "" +
                DEPTH_DECODE_FUNCTION +
                FOCUS_DECODE_FUNCTION +
                DEPTH_DISTANCE_FUNCTIONS +
                "" +
                "void main() {\n" +
                "    gl_FragColor = vec4(0.0);\n" +
                "    if (uv.y >= topScreenEnd) {\n" +
                "        return;\n" +
                "    }\n" +
                "    highp vec4 depthTexel = texture2D(depthTex, vec2(uv.x, clamp(uv.y / topScreenEnd, 0.0, 1.0)));\n" +
                "    highp float depth = decodeDepth(depthTexel);\n" +
                "    // 2D has neither\n" +
                "    if (depth <= 0.0) {\n" +
                "        return;\n" +
                "    }\n" +
                "    bool wbuffer = isWBuffered(depthTexel);\n" +
                "    highp float focus = decodeFocus(texture2D(focusTex, vec2(0.5)));\n" +
                "    highp float focusDistance = focus < 0.0 ? -1.0 : viewDistance(focus, wbuffer);\n" +
                "    highp float share = 0.0;\n" +
                "    if (focusDistance > 0.0) {\n" +
                "        highp float offset = abs(1.0 - focusDistance / max(viewDistance(depth, wbuffer), 0.001));\n" +
                "        share = smoothstep(depthOfField.y, depthOfField.y + max(depthOfField.z, 0.0001), offset);\n" +
                "    }\n" +
                "    highp float value = floor(share * 65535.0 + 0.5);\n" +
                "    highp float high = floor(value / 256.0);\n" +
                "    float hazeShare = 0.0;\n" +
                "#ifdef HAZE\n" +
                "    if (depth < 1.0) {\n" +
                "        hazeShare = smoothstep(haze.y, haze.y + max(haze.z, 0.000001), depth);\n" +
                "    }\n" +
                "#endif\n" +
                "    gl_FragColor = vec4(high / 255.0, (value - high * 256.0) / 255.0, hazeShare, 1.0);\n" +
                "}"
    )

    // One direction of the depth of field blur, by the radius in radiusTex; with HAZE the haze goes over it as in BloomCombinePrePassShader
    private fun depthOfFieldPrePassShader(direction: String): ShaderProgramSource {
        return ShaderProgramSource(
            TextureFiltering.LINEAR,
            PRE_PASS_VERT_SHADER,
            PRECISION_HEADER +
                    SCREEN_UNIFORMS +
                    "varying vec2 uv;\n" +
                    "uniform vec3 depthOfField;\n" +
                    "uniform highp sampler2D radiusTex;\n" +
                    "#ifdef HAZE\n" +
                    "uniform highp vec3 haze;\n" +
                    "uniform vec3 hazeColor;\n" +
                    "#endif\n" +
                    screenBandFunctions("texture2D") +
                    "" +
                    "const vec2 BLUR_DIRECTION = $direction;\n" +
                    "// Below this many texels the blur can't be seen, so the texel skips it\n" +
                    "const float MIN_BLUR_RADIUS = 0.1;\n" +
                    "// Makes the share of the radius from its two bytes\n" +
                    "const highp vec2 SHARE_BYTES = vec2(65280.0, 255.0) / 65535.0;\n" +
                    "" +
                    "highp float radiusShare(vec2 p) {\n" +
                    "    return dot(texture2D(radiusTex, p).rg, SHARE_BYTES);\n" +
                    "}\n" +
                    "// The pass's output for an RGB color, in the frame texture's channel order\n" +
                    "vec4 finish(vec3 color, float hazeShare) {\n" +
                    "#ifdef HAZE\n" +
                    "    color = mix(color, hazeColor, haze.x * hazeShare);\n" +
                    "#endif\n" +
                    "    return vec4(color.bgr, 1.0);\n" +
                    "}\n" +
                    "" +
                    "void main() {\n" +
                    "    // The gap and the DS bottom screen stay as they are\n" +
                    "    if (uv.y >= topScreenEnd) {\n" +
                    "        gl_FragColor = vec4(texture2D(tex, uv).rgb, 1.0);\n" +
                    "        return;\n" +
                    "    }\n" +
                    "" +
                    "    // In texels; the frame texture is frameLayout.w DS pixels high at any internal resolution\n" +
                    "    highp float fullRadius = depthOfField.x * texSize.y / frameLayout.w;\n" +
                    "    highp vec4 center = texture2D(radiusTex, uv);\n" +
                    "    highp float radius = dot(center.rg, SHARE_BYTES) * fullRadius;\n" +
                    "    if (radius < MIN_BLUR_RADIUS) {\n" +
                    "        gl_FragColor = finish(texture2D(tex, uv).bgr, center.b);\n" +
                    "        return;\n" +
                    "    }\n" +
                    "" +
                    "    vec4 band = screenBand(uv);\n" +
                    "    vec2 spacing = BLUR_DIRECTION * radius / 6.0 / texSize;\n" +
                    "    // A tap's radius over its distance is its share times this over its number\n" +
                    "    highp float reach = 6.0 * fullRadius / radius;\n" +
                    "    vec3 color = sampleScreen(uv, band);\n" +
                    "    float total = 1.0;\n" +
                    "    for (int i = 1; i <= 6; i++) {\n" +
                    "        // A Gaussian whose sigma is the radius / 2.5, as the tilt-shift's\n" +
                    "        float x = float(i) * 2.5 / 6.0;\n" +
                    "        float weight = exp(-0.5 * x * x);\n" +
                    "        highp float tapReach = reach / float(i);\n" +
                    "        vec2 before = uv - spacing * float(i);\n" +
                    "        vec2 after = uv + spacing * float(i);\n" +
                    "        // The rows past the top screen's have no radius, so its edge row's counts there\n" +
                    "        float beforeShare = radiusShare(vec2(before.x, max(before.y, band.x)));\n" +
                    "        float afterShare = radiusShare(vec2(after.x, min(after.y, band.y)));\n" +
                    "        float beforeWeight = weight * clamp(beforeShare * tapReach, 0.0, 1.0);\n" +
                    "        float afterWeight = weight * clamp(afterShare * tapReach, 0.0, 1.0);\n" +
                    "        color += beforeWeight * sampleScreen(before, band) + afterWeight * sampleScreen(after, band);\n" +
                    "        total += beforeWeight + afterWeight;\n" +
                    "    }\n" +
                    "    gl_FragColor = finish(color / total, center.b);\n" +
                    "}"
        )
    }

    // Built when a script first asks for a depth of field (see DepthOfFieldEffect), which runs them in this order after the focus and the radius
    val DepthOfFieldHorizontalPrePassShader get() = depthOfFieldPrePassShader("vec2(1.0, 0.0)")
    val DepthOfFieldVerticalPrePassShader get() = depthOfFieldPrePassShader("vec2(0.0, 1.0)")
}
