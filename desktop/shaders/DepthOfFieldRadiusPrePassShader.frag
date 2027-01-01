#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
varying vec2 uv;
uniform vec3 depthOfField;
uniform highp sampler2D depthTex;
uniform highp sampler2D focusTex;
uniform vec4 frameLayout;
#define topScreenEnd frameLayout.x
#ifdef HAZE
uniform highp vec3 haze;
#endif
highp float decodeDepth(highp vec4 texel) {
    highp vec3 bytes = floor(texel.rgb * 255.0 + 0.5);
    highp float value = bytes.r * 65536.0 + bytes.g * 256.0 + bytes.b;
    if (value >= 16777215.0) {
        return 1.0;
    }
    // The largest float below 1
    return min(value / 16777215.0, 0.99999994);
}
highp float decodeFocus(highp vec4 texel) {
    highp float depth = decodeDepth(texel);
    return depth > 0.0 ? depth : -1.0;
}
uniform highp vec4 depthProjection;
bool isWBuffered(highp vec4 texel) {
    return mod(floor(floor(texel.a * 255.0 + 0.5) / 4.0), 2.0) == 1.0;
}
highp float viewDistance(highp float depth, bool wbuffer) {
    highp float value = depth * 16777215.0;
    if (wbuffer) {
        return value / 4096.0;
    }
    highp float ndc = (value - 8388096.0) / 8388608.0;
    highp float denominator = depthProjection.x - ndc * depthProjection.y;
    if (denominator == 0.0) {
        return depth;
    }
    return (depthProjection.z - ndc * depthProjection.w) / denominator;
}
void main() {
    gl_FragColor = vec4(0.0);
    if (uv.y >= topScreenEnd) {
        return;
    }
    highp vec4 depthTexel = texture2D(depthTex, vec2(uv.x, clamp(uv.y / topScreenEnd, 0.0, 1.0)));
    highp float depth = decodeDepth(depthTexel);
    // 2D has neither
    if (depth <= 0.0) {
        return;
    }
    bool wbuffer = isWBuffered(depthTexel);
    highp float focus = decodeFocus(texture2D(focusTex, vec2(0.5)));
    highp float focusDistance = focus < 0.0 ? -1.0 : viewDistance(focus, wbuffer);
    highp float share = 0.0;
    if (focusDistance > 0.0) {
        highp float offset = abs(1.0 - focusDistance / max(viewDistance(depth, wbuffer), 0.001));
        share = smoothstep(depthOfField.y, depthOfField.y + max(depthOfField.z, 0.0001), offset);
    }
    highp float value = floor(share * 65535.0 + 0.5);
    highp float high = floor(value / 256.0);
    float hazeShare = 0.0;
#ifdef HAZE
    if (depth < 1.0) {
        hazeShare = smoothstep(haze.y, haze.y + max(haze.z, 0.000001), depth);
    }
#endif
    gl_FragColor = vec4(high / 255.0, (value - high * 256.0) / 255.0, hazeShare, 1.0);
}