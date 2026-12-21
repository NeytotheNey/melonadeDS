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
                "// How far around the focus point the fallback looks, in DS pixels: the near ring first, and the far one only if the near one\n" +
                "// finds no 3D\n" +
                "const float FOCUS_NEAR = 3.0;\n" +
                "const float FOCUS_FAR = 6.0;\n" +
                "// The flat 3D search: rows every FLAT_STEP DS pixels from the point up FLAT_ROWS - 1 steps, in three columns FLAT_STEP apart,\n" +
                "// each against the depth FLAT_STEP lower. Two depths count as the same within a few of the DS's 24-bit steps, where White's\n" +
                "// floor changes by hundreds over 3 pixels\n" +
                "const float FLAT_STEP = 3.0;\n" +
                "const int FLAT_ROWS = 7;\n" +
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
                "// The focus as stored: the depth's 24 bits in RGB, high byte in R, all 0 for none (a real depth keeps at least 1), and the hold's\n" +
                "// age in A\n" +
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
                "    // Still within a hold's time: something nearer at the point than the sharp range keeps the last focus, and anything else is taken\n" +
                "    // as it is, but the hold's time keeps running\n" +
                "    age = min(age + depthFocus.w, HOLD_LIMIT);\n" +
                "    highp float lastDistance = viewDistance(lastFocus, nearestWBuffered);\n" +
                "    highp float nearestDistance = max(viewDistance(nearest, nearestWBuffered), 0.001);\n" +
                "    gl_FragColor = encodeFocus(lastDistance / nearestDistance - 1.0 > depthOfField.y ? lastFocus : nearest, age);\n" +
                "}"
    )

    // One direction of the depth of field blur; each texel's radius follows its depth distance from the focus.
    private fun depthOfFieldPrePassShader(direction: String): ShaderProgramSource {
        return ShaderProgramSource(
            TextureFiltering.LINEAR,
            PRE_PASS_VERT_SHADER,
            PRECISION_HEADER +
                    SCREEN_UNIFORMS +
                    "varying vec2 uv;\n" +
                    "uniform vec3 depthOfField;\n" +
                    "uniform highp sampler2D depthTex;\n" +
                    "uniform highp sampler2D focusTex;\n" +
                    screenBandFunctions("texture2D") +
                    "" +
                    "const vec2 BLUR_DIRECTION = $direction;\n" +
                    "// Below this many texels the blur can't be seen, so the texel skips it\n" +
                    "const float MIN_BLUR_RADIUS = 0.1;\n" +
                    "" +
                    DEPTH_DECODE_FUNCTION +
                    FOCUS_DECODE_FUNCTION +
                    DEPTH_DISTANCE_FUNCTIONS +
                    "// The depth texel at p (u and v of the frame), and its depth from 0 to 1\n" +
                    "highp vec4 frameDepthTexel(vec2 p) {\n" +
                    "    return texture2D(depthTex, vec2(p.x, clamp(p.y / topScreenEnd, 0.0, 1.0)));\n" +
                    "}\n" +
                    "highp float frameDepth(vec2 p) {\n" +
                    "    return decodeDepth(frameDepthTexel(p));\n" +
                    "}\n" +
                    "" +
                    "// The blur's radius in DS pixels at a depth, 0 in focus and for 2D; focusDistance is the focus's view distance, not positive for none\n" +
                    "float blurRadius(highp float depth, highp float focusDistance, bool wbuffer) {\n" +
                    "    if (depth <= 0.0 || focusDistance <= 0.0) {\n" +
                    "        return 0.0;\n" +
                    "    }\n" +
                    "    highp float offset = abs(1.0 - focusDistance / max(viewDistance(depth, wbuffer), 0.001));\n" +
                    "    return depthOfField.x * smoothstep(depthOfField.y, depthOfField.y + max(depthOfField.z, 0.0001), offset);\n" +
                    "}\n" +
                    "" +
                    "void main() {\n" +
                    "    // The gap and the DS bottom screen stay as they are\n" +
                    "    if (uv.y >= topScreenEnd) {\n" +
                    "        gl_FragColor = vec4(texture2D(tex, uv).rgb, 1.0);\n" +
                    "        return;\n" +
                    "    }\n" +
                    "" +
                    "    // Texels per DS pixel; the frame texture is frameLayout.w DS pixels high at any internal resolution\n" +
                    "    float scale = texSize.y / frameLayout.w;\n" +
                    "    // Every polygon of a scene shares its W-buffer setting, and every pixel that blurs carries it, as this one does when it blurs\n" +
                    "    highp vec4 depthTexel = frameDepthTexel(uv);\n" +
                    "    bool wbuffer = isWBuffered(depthTexel);\n" +
                    "    highp float focus = decodeFocus(texture2D(focusTex, vec2(0.5)));\n" +
                    "    highp float focusDistance = focus < 0.0 ? -1.0 : viewDistance(focus, wbuffer);\n" +
                    "    float radius = blurRadius(decodeDepth(depthTexel), focusDistance, wbuffer) * scale;\n" +
                    "    if (radius < MIN_BLUR_RADIUS) {\n" +
                    "        gl_FragColor = vec4(texture2D(tex, uv).rgb, 1.0);\n" +
                    "        return;\n" +
                    "    }\n" +
                    "" +
                    "    vec4 band = screenBand(uv);\n" +
                    "    vec2 spacing = BLUR_DIRECTION * radius / 6.0 / texSize;\n" +
                    "    vec3 color = sampleScreen(uv, band);\n" +
                    "    float total = 1.0;\n" +
                    "    for (int i = 1; i <= 6; i++) {\n" +
                    "        // A Gaussian whose sigma is the radius / 2.5, as the tilt-shift's\n" +
                    "        float x = float(i) * 2.5 / 6.0;\n" +
                    "        float weight = exp(-0.5 * x * x);\n" +
                    "        float tapDistance = float(i) * radius / 6.0;\n" +
                    "        vec2 before = uv - spacing * float(i);\n" +
                    "        vec2 after = uv + spacing * float(i);\n" +
                    "        float beforeWeight = weight * clamp(blurRadius(frameDepth(before), focusDistance, wbuffer) * scale / tapDistance, 0.0, 1.0);\n" +
                    "        float afterWeight = weight * clamp(blurRadius(frameDepth(after), focusDistance, wbuffer) * scale / tapDistance, 0.0, 1.0);\n" +
                    "        color += beforeWeight * sampleScreen(before, band) + afterWeight * sampleScreen(after, band);\n" +
                    "        total += beforeWeight + afterWeight;\n" +
                    "    }\n" +
                    "    // Swap back to the frame texture's channel order, since sampleScreen() reads the BGR texels as RGB\n" +
                    "    gl_FragColor = vec4((color / total).bgr, 1.0);\n" +
                    "}"
        )
    }

    // Built when a script first asks for a depth of field (see VideoFilterPipeline), which runs them in this order
    val DepthOfFieldHorizontalPrePassShader get() = depthOfFieldPrePassShader("vec2(1.0, 0.0)")
    val DepthOfFieldVerticalPrePassShader get() = depthOfFieldPrePassShader("vec2(0.0, 1.0)")
}
