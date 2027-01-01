#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
uniform sampler2D tex;
uniform vec2 texSize;
uniform float topScreenWidth;
varying vec2 uv;
uniform vec3 depthOfField;
uniform highp sampler2D radiusTex;
#ifdef HAZE
uniform highp vec3 haze;
uniform vec3 hazeColor;
#endif
#define topScreenEnd frameLayout.x
#define bottomScreenStart frameLayout.y
uniform float bottomScreenWide;
uniform vec4 frameLayout;
uniform vec4 topScreenGuard;
vec2 screenColumns(vec2 p) {
    if ((p.y < frameLayout.z) == (bottomScreenWide < 0.5) || topScreenWidth <= 256.0) {
        return vec2(-1.0, 2.0);
    }
    float halfWidth = 0.5 * 256.0 / topScreenWidth;
    float halfTexel = 0.5 / texSize.x;
    float middle = 0.5 + 0.5 * (topScreenGuard.x - topScreenGuard.y) / topScreenWidth;
    return vec2(middle - halfWidth + halfTexel, middle + halfWidth - halfTexel);
}
// Range of v (xy) and u (zw) coordinates (texel centers) of the screen that contains p
vec4 screenBand(vec2 p) {
    vec2 band = p.y < frameLayout.z ? vec2(0.0, topScreenEnd) : vec2(bottomScreenStart, 1.0);
    float halfTexel = 0.5 / texSize.y;
    return vec4(band + vec2(halfTexel, -halfTexel), screenColumns(p));
}
vec3 sampleScreen(vec2 p, vec4 band) {
    return texture2D(tex, vec2(clamp(p.x, band.z, band.w), clamp(p.y, band.x, band.y))).bgr;
}
const vec2 BLUR_DIRECTION = vec2(1.0, 0.0);
// Below this many texels the blur can't be seen, so the texel skips it
const float MIN_BLUR_RADIUS = 0.1;
// Makes the share of the radius from its two bytes
const highp vec2 SHARE_BYTES = vec2(65280.0, 255.0) / 65535.0;
highp float radiusShare(vec2 p) {
    return dot(texture2D(radiusTex, p).rg, SHARE_BYTES);
}
// The pass's output for an RGB color, in the frame texture's channel order
vec4 finish(vec3 color, float hazeShare) {
#ifdef HAZE
    color = mix(color, hazeColor, haze.x * hazeShare);
#endif
    return vec4(color.bgr, 1.0);
}
void main() {
    // The gap and the DS bottom screen stay as they are
    if (uv.y >= topScreenEnd) {
        gl_FragColor = vec4(texture2D(tex, uv).rgb, 1.0);
        return;
    }
    // In texels; the frame texture is frameLayout.w DS pixels high at any internal resolution
    highp float fullRadius = depthOfField.x * texSize.y / frameLayout.w;
    highp vec4 center = texture2D(radiusTex, uv);
    highp float radius = dot(center.rg, SHARE_BYTES) * fullRadius;
    if (radius < MIN_BLUR_RADIUS) {
        gl_FragColor = finish(texture2D(tex, uv).bgr, center.b);
        return;
    }
    vec4 band = screenBand(uv);
    vec2 spacing = BLUR_DIRECTION * radius / 6.0 / texSize;
    // A tap's radius over its distance is its share times this over its number
    highp float reach = 6.0 * fullRadius / radius;
    vec3 color = sampleScreen(uv, band);
    float total = 1.0;
    for (int i = 1; i <= 6; i++) {
        // A Gaussian whose sigma is the radius / 2.5, as the tilt-shift's
        float x = float(i) * 2.5 / 6.0;
        float weight = exp(-0.5 * x * x);
        highp float tapReach = reach / float(i);
        vec2 before = uv - spacing * float(i);
        vec2 after = uv + spacing * float(i);
        // The rows past the top screen's have no radius, so its edge row's counts there
        float beforeShare = radiusShare(vec2(before.x, max(before.y, band.x)));
        float afterShare = radiusShare(vec2(after.x, min(after.y, band.y)));
        float beforeWeight = weight * clamp(beforeShare * tapReach, 0.0, 1.0);
        float afterWeight = weight * clamp(afterShare * tapReach, 0.0, 1.0);
        color += beforeWeight * sampleScreen(before, band) + afterWeight * sampleScreen(after, band);
        total += beforeWeight + afterWeight;
    }
    gl_FragColor = finish(color / total, center.b);
}