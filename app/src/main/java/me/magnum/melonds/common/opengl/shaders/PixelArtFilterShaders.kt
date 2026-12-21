package me.magnum.melonds.common.opengl.shaders

import me.magnum.melonds.common.opengl.ShaderProgramSource
import me.magnum.melonds.common.opengl.ShaderProgramSource.TextureFiltering

object PixelArtFilterShaders {
    // Hyllian's 2xBR Shader
    //
    // Copyright (C) 2011 Hyllian/Jararaca - sergiogdb@gmail.com
    //
    // This program is free software; you can redistribute it and/or
    // modify it under the terms of the GNU General Public License
    // as published by the Free Software Foundation; either version 2
    // of the License, or (at your option) any later version.
    //
    // This program is distributed in the hope that it will be useful,
    // but WITHOUT ANY WARRANTY; without even the implied warranty of
    // MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    // GNU General Public License for more details.
    //
    // You should have received a copy of the GNU General Public License
    // along with this program; if not, write to the Free Software
    // Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
    val XbrShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
        DEFAULT_VERT_SHADER,
        PRECISION_HEADER +
                SCREEN_UNIFORMS +
                "varying vec2 uv;\n" +
                "varying float alpha;\n" +
                SCREEN_COLUMN_RANGE_FUNCTIONS +
                SAMPLE_COLUMNS_FUNCTIONS +
                "" +
                "const vec3 dtt = vec3(65536.0, 255.0, 1.0);\n" +
                "" +
                "float reduce(vec3 color) {\n" +
                "    return dot(color, dtt);\n" +
                "}\n" +
                COLOR_FUNCTIONS +
                "" +
                "void main() {\n" +
                "    vec2 ps = 1.0 / texSize;\n" +
                "    vec2 up = vec2(0.0, -ps.y);\n" +
                "    vec2 left = vec2(-ps.x, 0.0);\n" +
                "    vec2 fp = fract(uv * texSize);\n" +
                "    vec2 columns = screenColumns(uv);\n" +
                "" +
                "    vec2 g1 = up * (step(0.5, fp.x) + step(0.5, fp.y) - 1.0) +\n" +
                "            left * (step(0.5, fp.x) - step(0.5, fp.y));\n" +
                "    vec2 g2 = up * (step(0.5, fp.y) - step(0.5, fp.x)) +\n" +
                "            left * (step(0.5, fp.x) + step(0.5, fp.y) - 1.0);\n" +
                "" +
                "    vec3 B = sampleColumns(uv + g1     , columns).bgr;\n" +
                "    vec3 C = sampleColumns(uv + g1 - g2, columns).bgr;\n" +
                "    vec3 D = sampleColumns(uv      + g2, columns).bgr;\n" +
                "    vec3 E = sampleColumns(uv          , columns).bgr;\n" +
                "    vec3 F = sampleColumns(uv      - g2, columns).bgr;\n" +
                "    vec3 G = sampleColumns(uv - g1 + g2, columns).bgr;\n" +
                "    vec3 H = sampleColumns(uv - g1     , columns).bgr;\n" +
                "    vec3 I = sampleColumns(uv - g1 - g2, columns).bgr;\n" +
                "" +
                "    float b = reduce(B);\n" +
                "    float c = reduce(C);\n" +
                "    float d = reduce(D);\n" +
                "    float e = reduce(E);\n" +
                "    float f = reduce(F);\n" +
                "    float g = reduce(G);\n" +
                "    float h = reduce(H);\n" +
                "    float i = reduce(I);\n" +
                "" +
                "    vec3 color = E;\n" +
                "" +
                "    if (h==f && h!=e && ( e==g && (h==i || e==d) || e==c && (h==i || e==b) ))\n" +
                "    {\n" +
                "        color = mix(E, F, 0.5);\n" +
                "    }\n" +
                "    gl_FragColor = vec4(finishColor(color), alpha);\n" +
                "}"
    )

    // 2xGLSLHqFilter shader
    //
    // Copyright (C) 2005 guest(r) - guest.r@gmail.com
    //
    // This program is free software; you can redistribute it and/or
    // modify it under the terms of the GNU General Public License
    // as published by the Free Software Foundation; either version 2
    // of the License, or (at your option) any later version.
    //
    // This program is distributed in the hope that it will be useful,
    // but WITHOUT ANY WARRANTY; without even the implied warranty of
    // MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    // GNU General Public License for more details.
    //
    // You should have received a copy of the GNU General Public License
    // along with this program; if not, write to the Free Software
    // Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
    val Hq2xShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
            "attribute vec2 vPos;\n" +
                "attribute vec2 vUV;\n" +
                "attribute float vAlpha;\n" +
                "uniform vec2 texSize;\n" +
                "uniform float topScreenWidth;\n" +
                "varying vec4 uv[5];\n" +
                "varying float alpha;\n" +
                "varying vec2 columns;\n" +
                SCREEN_COLUMN_RANGE_FUNCTIONS +
                "" +
                "void main() {\n" +
                "    vec2 dg1 = 0.5 / texSize;\n" +
                "    vec2 dg2 = vec2(-dg1.x, dg1.y);\n" +
                "    vec2 dx = vec2(dg1.x, 0.0);\n" +
                "    vec2 dy = vec2(0.0, dg1.y);\n" +
                "" +
                "    uv[0].xy = vUV;\n" +
                "    uv[1].xy = vUV - dg1;\n" +
                "    uv[1].zw = vUV - dy;\n" +
                "    uv[2].xy = vUV - dg2;\n" +
                "    uv[2].zw = vUV + dx;\n" +
                "    uv[3].xy = vUV + dg1;\n" +
                "    uv[3].zw = vUV + dy;\n" +
                "    uv[4].xy = vUV + dg2;\n" +
                "    uv[4].zw = vUV - dx;\n" +
                "    alpha = vAlpha;\n" +
                "    // The same for the whole quad, since a quad is one screen\n" +
                "    columns = screenColumns(vUV);\n" +
                "" +
                "    gl_Position = vec4(vPos, 0.0, 1.0);\n" +
                "}",
        PRECISION_HEADER +
                "uniform sampler2D tex;\n" +
                "varying vec4 uv[5];\n" +
                "varying float alpha;\n" +
                "varying vec2 columns;\n" +
                SAMPLE_COLUMNS_FUNCTIONS +
                "" +
                "    const float mx = 0.325;      // start smoothing wt.\n" +
                "    const float k = -0.250;      // wt. decrease factor\n" +
                "    const float max_w = 0.25;    // max filter weigth\n" +
                "    const float min_w =-0.05;    // min filter weigth\n" +
                "    const float lum_add = 0.25;  // effects smoothing\n" +
                COLOR_FUNCTIONS +
                "" +
                "void main() {\n" +
                "    vec3 c00 = sampleColumns(uv[1].xy, columns).xyz; \n" +
                "    vec3 c10 = sampleColumns(uv[1].zw, columns).xyz; \n" +
                "    vec3 c20 = sampleColumns(uv[2].xy, columns).xyz; \n" +
                "    vec3 c01 = sampleColumns(uv[4].zw, columns).xyz; \n" +
                "    vec3 c11 = sampleColumns(uv[0].xy, columns).xyz; \n" +
                "    vec3 c21 = sampleColumns(uv[2].zw, columns).xyz; \n" +
                "    vec3 c02 = sampleColumns(uv[4].xy, columns).xyz; \n" +
                "    vec3 c12 = sampleColumns(uv[3].zw, columns).xyz; \n" +
                "    vec3 c22 = sampleColumns(uv[3].xy, columns).xyz; \n" +
                "    vec3 dt = vec3(1.0, 1.0, 1.0);\n" +
                "" +
                "    float md1 = dot(abs(c00 - c22), dt);\n" +
                "    float md2 = dot(abs(c02 - c20), dt);\n" +
                "" +
                "    float w1 = dot(abs(c22 - c11), dt) * md2;\n" +
                "    float w2 = dot(abs(c02 - c11), dt) * md1;\n" +
                "    float w3 = dot(abs(c00 - c11), dt) * md2;\n" +
                "    float w4 = dot(abs(c20 - c11), dt) * md1;\n" +
                "" +
                "    float t1 = w1 + w3;\n" +
                "    float t2 = w2 + w4;\n" +
                "    float ww = max(t1, t2) + 0.001;\n" +
                "" +
                "    c11 = (w1 * c00 + w2 * c20 + w3 * c22 + w4 * c02 + ww * c11) / (t1 + t2 + ww);\n" +
                "" +
                "    float lc1 = k / (0.12 * dot(c10 + c12 + c11, dt) + lum_add);\n" +
                "    float lc2 = k / (0.12 * dot(c01 + c21 + c11, dt) + lum_add);\n" +
                "" +
                "    w1 = clamp(lc1 * dot(abs(c11 - c10), dt) + mx, min_w, max_w);\n" +
                "    w2 = clamp(lc2 * dot(abs(c11 - c21), dt) + mx, min_w, max_w);\n" +
                "    w3 = clamp(lc1 * dot(abs(c11 - c12), dt) + mx, min_w, max_w);\n" +
                "    w4 = clamp(lc2 * dot(abs(c11 - c01), dt) + mx, min_w, max_w);\n" +
                "" +
                "    // Worked out in the BGR order of the texture\n" +
                "    vec3 color = w1 * c10 + w2 * c21 + w3 * c12 + w4 * c01 + (1.0 - w1 - w2 - w3 - w4) * c11;\n" +
                "    gl_FragColor = vec4(finishColor(color.bgr), alpha);\n" +
                "}"
    )

    // 4xGLSLHqFilter shader
    //
    // Copyright (C) 2005 guest(r) - guest.r@gmail.com
    //
    // This program is free software; you can redistribute it and/or
    // modify it under the terms of the GNU General Public License
    // as published by the Free Software Foundation; either version 2
    // of the License, or (at your option) any later version.
    //
    // This program is distributed in the hope that it will be useful,
    // but WITHOUT ANY WARRANTY; without even the implied warranty of
    // MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    // GNU General Public License for more details.
    //
    // You should have received a copy of the GNU General Public License
    // along with this program; if not, write to the Free Software
    // Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
    val Hq4xShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
            "attribute vec2 vPos;\n" +
                "attribute vec2 vUV;\n" +
                "attribute float vAlpha;\n" +
                "uniform vec2 texSize;\n" +
                "uniform float topScreenWidth;\n" +
                "varying vec4 uv[7];\n" +
                "varying float alpha;\n" +
                "varying vec2 columns;\n" +
                SCREEN_COLUMN_RANGE_FUNCTIONS +
                "" +
                "void main()\n" +
                "{\n" +
                "    vec2 dg1 = 0.5 / texSize;\n" +
                "    vec2 dg2 = vec2(-dg1.x, dg1.y);\n" +
                "    vec2 sd1 = dg1 * 0.5;\n" +
                "    vec2 sd2 = dg2 * 0.5;\n" +
                "    vec2 ddx = vec2(dg1.x, 0.0);\n" +
                "    vec2 ddy = vec2(0.0, dg1.y);\n" +
                "" +
                "    gl_Position = vec4(vPos, 0.0, 1.0);\n" +
                "    uv[0].xy = vUV;\n" +
                "    uv[1].xy = vUV - sd1;\n" +
                "    uv[2].xy = vUV - sd2;\n" +
                "    uv[3].xy = vUV + sd1;\n" +
                "    uv[4].xy = vUV + sd2;\n" +
                "    uv[5].xy = vUV - dg1;\n" +
                "    uv[6].xy = vUV + dg1;\n" +
                "    uv[5].zw = vUV - dg2;\n" +
                "    uv[6].zw = vUV + dg2;\n" +
                "    uv[1].zw = vUV - ddy;\n" +
                "    uv[2].zw = vUV + ddx;\n" +
                "    uv[3].zw = vUV + ddy;\n" +
                "    uv[4].zw = vUV - ddx;\n" +
                "    alpha = vAlpha;\n" +
                "    // The same for the whole quad, since a quad is one screen\n" +
                "    columns = screenColumns(vUV);\n" +
                "}",
        PRECISION_HEADER +
                "uniform sampler2D tex;\n" +
                "varying vec4 uv[7];\n" +
                "varying float alpha;\n" +
                "varying vec2 columns;\n" +
                SAMPLE_COLUMNS_FUNCTIONS +
                "" +
                "const float mx = 1.00;      // start smoothing wt.\n" +
                "const float k = -1.10;      // wt. decrease factor\n" +
                "const float max_w = 0.75;   // max filter weigth\n" +
                "const float min_w = 0.03;   // min filter weigth\n" +
                "const float lum_add = 0.33; // effects smoothing\n" +
                COLOR_FUNCTIONS +
                "" +
                "void main()\n" +
                "{\n" +
                "    vec3 c  = sampleColumns(uv[0].xy, columns).bgr;\n" +
                "    vec3 i1 = sampleColumns(uv[1].xy, columns).bgr;\n" +
                "    vec3 i2 = sampleColumns(uv[2].xy, columns).bgr;\n" +
                "    vec3 i3 = sampleColumns(uv[3].xy, columns).bgr;\n" +
                "    vec3 i4 = sampleColumns(uv[4].xy, columns).bgr;\n" +
                "    vec3 o1 = sampleColumns(uv[5].xy, columns).bgr;\n" +
                "    vec3 o3 = sampleColumns(uv[6].xy, columns).bgr;\n" +
                "    vec3 o2 = sampleColumns(uv[5].zw, columns).bgr;\n" +
                "    vec3 o4 = sampleColumns(uv[6].zw, columns).bgr;\n" +
                "    vec3 s1 = sampleColumns(uv[1].zw, columns).bgr;\n" +
                "    vec3 s2 = sampleColumns(uv[2].zw, columns).bgr;\n" +
                "    vec3 s3 = sampleColumns(uv[3].zw, columns).bgr;\n" +
                "    vec3 s4 = sampleColumns(uv[4].zw, columns).bgr;\n" +
                "    vec3 dt = vec3(1.0,1.0,1.0);\n" +
                "" +
                "    float ko1=dot(abs(o1-c),dt);\n" +
                "    float ko2=dot(abs(o2-c),dt);\n" +
                "    float ko3=dot(abs(o3-c),dt);\n" +
                "    float ko4=dot(abs(o4-c),dt);\n" +
                "" +
                "    float k1=min(dot(abs(i1-i3),dt),max(ko1,ko3));\n" +
                "    float k2=min(dot(abs(i2-i4),dt),max(ko2,ko4));\n" +
                "" +
                "    float w1 = k2; if(ko3<ko1) w1*=ko3/ko1;\n" +
                "    float w2 = k1; if(ko4<ko2) w2*=ko4/ko2;\n" +
                "    float w3 = k2; if(ko1<ko3) w3*=ko1/ko3;\n" +
                "    float w4 = k1; if(ko2<ko4) w4*=ko2/ko4;\n" +
                "" +
                "    c=(w1*o1+w2*o2+w3*o3+w4*o4+0.001*c)/(w1+w2+w3+w4+0.001);\n" +
                "" +
                "    w1 = k*dot(abs(i1-c)+abs(i3-c),dt)/(0.125*dot(i1+i3,dt)+lum_add);\n" +
                "    w2 = k*dot(abs(i2-c)+abs(i4-c),dt)/(0.125*dot(i2+i4,dt)+lum_add);\n" +
                "    w3 = k*dot(abs(s1-c)+abs(s3-c),dt)/(0.125*dot(s1+s3,dt)+lum_add);\n" +
                "    w4 = k*dot(abs(s2-c)+abs(s4-c),dt)/(0.125*dot(s2+s4,dt)+lum_add);\n" +
                "" +
                "    w1 = clamp(w1+mx,min_w,max_w); \n" +
                "    w2 = clamp(w2+mx,min_w,max_w);\n" +
                "    w3 = clamp(w3+mx,min_w,max_w); \n" +
                "    w4 = clamp(w4+mx,min_w,max_w);\n" +
                "" +
                "    gl_FragColor = vec4(finishColor((w1*(i1+i3)+w2*(i2+i4)+w3*(s1+s3)+w4*(s2+s4)+c)/(2.0*(w1+w2+w3+w4)+1.0)), alpha);\n" +
                "}"
    )

    // Scale2x (EPX) by Andrea Mazzoleni, https://www.scale2x.it/algorithm
    val Scale2xShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
        DEFAULT_VERT_SHADER,
        PRECISION_HEADER +
                SCREEN_UNIFORMS +
                "varying vec2 uv;\n" +
                "varying float alpha;\n" +
                screenBandFunctions("texture2D") +
                COLOR_FUNCTIONS +
                "" +
                "void main() {\n" +
                "    vec2 ps = 1.0 / texSize;\n" +
                "    vec4 band = screenBand(uv);\n" +
                "" +
                "    //   A\n" +
                "    // C P B\n" +
                "    //   D\n" +
                "    vec3 P = sampleScreen(uv, band);\n" +
                "    vec3 A = sampleScreen(uv - vec2(0.0, ps.y), band);\n" +
                "    vec3 B = sampleScreen(uv + vec2(ps.x, 0.0), band);\n" +
                "    vec3 C = sampleScreen(uv - vec2(ps.x, 0.0), band);\n" +
                "    vec3 D = sampleScreen(uv + vec2(0.0, ps.y), band);\n" +
                "" +
                "    // Neighbors next to the quadrant this fragment is in, and the ones on the opposite sides\n" +
                "    vec2 fp = fract(uv * texSize);\n" +
                "    bool isLeft = fp.x < 0.5;\n" +
                "    bool isUp = fp.y < 0.5;\n" +
                "    vec3 h = isLeft ? C : B;\n" +
                "    vec3 hOpposite = isLeft ? B : C;\n" +
                "    vec3 v = isUp ? A : D;\n" +
                "    vec3 vOpposite = isUp ? D : A;\n" +
                "" +
                "    vec3 color = P;\n" +
                "    if (h == v && h != vOpposite && v != hOpposite) {\n" +
                "        color = v;\n" +
                "    }\n" +
                "    gl_FragColor = vec4(finishColor(color), alpha);\n" +
                "}"
    )

    // MMPX
    // by Morgan McGuire and Mara Gagiu
    // https://casual-effects.com/research/McGuire2021PixelArt/
    // License: MIT
    //
    // Copyright 2020 Morgan McGuire & Mara Gagiu
    //
    // Permission is hereby granted, free of charge, to any person obtaining a copy
    // of this software and associated documentation files (the "Software"), to deal
    // in the Software without restriction, including without limitation the rights
    // to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
    // copies of the Software, and to permit persons to whom the Software is
    // furnished to do so, subject to the following conditions:
    //
    // The above copyright notice and this permission notice shall be included in
    // all copies or substantial portions of the Software.
    //
    // THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
    // IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
    // FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
    // AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
    // LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
    // OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
    // THE SOFTWARE.
    //
    // adapted for glsl by hunterk
    //
    // Pre-pass at twice the frame size, so texSize is the source size; needs NEAREST to compare texels.
    val MmpxPrePassShader = ShaderProgramSource(
        TextureFiltering.NEAREST,
        PRE_PASS_VERT_SHADER,
        PRECISION_HEADER +
                SCREEN_UNIFORMS +
                "varying vec2 uv;\n" +
                screenBandFunctions("texture2D") +
                "" +
                "float luma(vec3 col) {\n" +
                "    return dot(col, vec3(0.2126, 0.7152, 0.0722));\n" +
                "}\n" +
                "" +
                "bool same(vec3 B, vec3 A0) {\n" +
                "    return all(equal(B, A0));\n" +
                "}\n" +
                "" +
                "bool notsame(vec3 B, vec3 A0) {\n" +
                "    return any(notEqual(B, A0));\n" +
                "}\n" +
                "" +
                "bool all_eq2(vec3 B, vec3 A0, vec3 A1) {\n" +
                "    return (same(B, A0) && same(B, A1));\n" +
                "}\n" +
                "" +
                "bool all_eq3(vec3 B, vec3 A0, vec3 A1, vec3 A2) {\n" +
                "    return (same(B, A0) && same(B, A1) && same(B, A2));\n" +
                "}\n" +
                "" +
                "bool all_eq4(vec3 B, vec3 A0, vec3 A1, vec3 A2, vec3 A3) {\n" +
                "    return (same(B, A0) && same(B, A1) && same(B, A2) && same(B, A3));\n" +
                "}\n" +
                "" +
                "bool any_eq3(vec3 B, vec3 A0, vec3 A1, vec3 A2) {\n" +
                "    return (same(B, A0) || same(B, A1) || same(B, A2));\n" +
                "}\n" +
                "" +
                "bool none_eq2(vec3 B, vec3 A0, vec3 A1) {\n" +
                "    return (notsame(B, A0) && notsame(B, A1));\n" +
                "}\n" +
                "" +
                "bool none_eq4(vec3 B, vec3 A0, vec3 A1, vec3 A2, vec3 A3) {\n" +
                "    return (notsame(B, A0) && notsame(B, A1) && notsame(B, A2) && notsame(B, A3));\n" +
                "}\n" +
                "" +
                "// The source texel x, y texels away from this one (y grows downwards), kept inside the screen being drawn\n" +
                "#define src(x, y) sampleScreen(uv + vec2(x, y) * ps, band)\n" +
                "" +
                "void main() {\n" +
                "    vec2 ps = 1.0 / texSize;\n" +
                "    vec4 band = screenBand(uv);\n" +
                "" +
                "    // Our current pixel\n" +
                "    vec3 E = src(0.0, 0.0);\n" +
                "" +
                "    // Input: A-I central 3x3 grid\n" +
                "    vec3 A = src(-1.0, -1.0);\n" +
                "    vec3 B = src(0.0, -1.0);\n" +
                "    vec3 C = src(1.0, -1.0);\n" +
                "" +
                "    vec3 D = src(-1.0, 0.0);\n" +
                "    vec3 F = src(1.0, 0.0);\n" +
                "" +
                "    vec3 G = src(-1.0, 1.0);\n" +
                "    vec3 H = src(0.0, 1.0);\n" +
                "    vec3 I = src(1.0, 1.0);\n" +
                "" +
                "    // Default to nearest magnification\n" +
                "    vec3 J = E;\n" +
                "    vec3 K = E;\n" +
                "    vec3 L = E;\n" +
                "    vec3 M = E;\n" +
                "" +
                "    // Skip constant 3x3 centers and just use nearest-neighbor them\n" +
                "    if (same(E, A) && same(E, B) && same(E, C) && same(E, D) && same(E, F) && same(E, G) && same(E, H) && same(E, I)) {\n" +
                "        gl_FragColor = vec4(E.bgr, 1.0);\n" +
                "        return;\n" +
                "    }\n" +
                "" +
                "    // Read additional values at the tips of the diamond pattern\n" +
                "    vec3 P = src(0.0, -2.0);\n" +
                "    vec3 Q = src(-2.0, 0.0);\n" +
                "    vec3 R = src(2.0, 0.0);\n" +
                "    vec3 S = src(0.0, 2.0);\n" +
                "" +
                "    // Precompute luminances\n" +
                "    float Bl = luma(B);\n" +
                "    float Dl = luma(D);\n" +
                "    float El = luma(E);\n" +
                "    float Fl = luma(F);\n" +
                "    float Hl = luma(H);\n" +
                "" +
                "    // Round some corners and fill in 1:1 slopes, but preserve sharp right angles. In each expression the 1st clause is from EPX, the 2nd\n" +
                "    // avoids double diagonal filling on 1:1 slopes (luminance breaks the tie for thick features), the 3rd preserves square corners and the\n" +
                "    // 4th keeps 1-pixel bumps on straight lines that are darker than their background (like the tail of a pixel art 4)\n" +
                "    if (((same(D, B) && notsame(D, H) && notsame(D, F))) && ((El >= Dl) || same(E, A)) && any_eq3(E, A, C, G) && ((El < Dl) || notsame(A, D) || notsame(E, P) || notsame(E, Q))) J = D;\n" +
                "    if (((same(B, F) && notsame(B, D) && notsame(B, H))) && ((El >= Bl) || same(E, C)) && any_eq3(E, A, C, I) && ((El < Bl) || notsame(C, B) || notsame(E, P) || notsame(E, R))) K = B;\n" +
                "    if (((same(H, D) && notsame(H, F) && notsame(H, B))) && ((El >= Hl) || same(E, G)) && any_eq3(E, A, G, I) && ((El < Hl) || notsame(G, H) || notsame(E, S) || notsame(E, Q))) L = H;\n" +
                "    if (((same(F, H) && notsame(F, B) && notsame(F, D))) && ((El >= Fl) || same(E, I)) && any_eq3(E, C, G, I) && ((El < Fl) || notsame(I, H) || notsame(E, R) || notsame(E, S))) M = F;\n" +
                "" +
                "    // Clean up disconnected line intersections. The 1st clause recognizes being on the inside of a diagonal corner, the 2nd makes sure\n" +
                "    // that it is not a notch at the edge of a checkerboard dithering pattern\n" +
                "    if ((notsame(E, F) && all_eq4(E, C, I, D, Q) && all_eq2(F, B, H)) && notsame(F, src(3.0, 0.0))) K = M = F;\n" +
                "    if ((notsame(E, D) && all_eq4(E, A, G, F, R) && all_eq2(D, B, H)) && notsame(D, src(-3.0, 0.0))) J = L = D;\n" +
                "    if ((notsame(E, H) && all_eq4(E, G, I, B, P) && all_eq2(H, D, F)) && notsame(H, src(0.0, 3.0))) L = M = H;\n" +
                "    if ((notsame(E, B) && all_eq4(E, A, C, H, S) && all_eq2(B, D, F)) && notsame(B, src(0.0, -3.0))) J = K = B;\n" +
                "" +
                "    // Remove tips of bright triangles on dark backgrounds\n" +
                "    if ((Bl < El) && all_eq4(E, G, H, I, S) && none_eq4(E, A, D, C, F)) J = K = B;\n" +
                "    if ((Hl < El) && all_eq4(E, A, B, C, P) && none_eq4(E, D, G, I, F)) L = M = H;\n" +
                "    if ((Fl < El) && all_eq4(E, A, D, G, Q) && none_eq4(E, B, C, I, H)) K = M = F;\n" +
                "    if ((Dl < El) && all_eq4(E, C, F, I, R) && none_eq4(E, B, A, G, H)) J = L = D;\n" +
                "" +
                "    // Further neighborhood peeking to identify 2:1 and 1:2 slopes of constant color. These extend a color assigned by the rules above\n" +
                "    // instead of drawing from the source image\n" +
                "    if (notsame(H, B)) {\n" +
                "        // Above a 2:1 slope or -2:1 slope\n" +
                "        if (notsame(H, A) && notsame(H, E) && notsame(H, C)) {\n" +
                "            if (all_eq3(H, G, F, R) && none_eq2(H, D, src(2.0, -1.0))) L = M;\n" +
                "            if (all_eq3(H, I, D, Q) && none_eq2(H, F, src(-2.0, -1.0))) M = L;\n" +
                "        }\n" +
                "" +
                "        // Below a 2:1 or -2:1 slope (the above patterns reflected vertically)\n" +
                "        if (notsame(B, I) && notsame(B, G) && notsame(B, E)) {\n" +
                "            if (all_eq3(B, A, F, R) && none_eq2(B, D, src(2.0, 1.0))) J = K;\n" +
                "            if (all_eq3(B, C, D, Q) && none_eq2(B, F, src(-2.0, 1.0))) K = J;\n" +
                "        }\n" +
                "    }\n" +
                "" +
                "    if (notsame(F, D)) {\n" +
                "        // Right of a -1:2 or 1:2 slope (the left patterns below reflected horizontally)\n" +
                "        if (notsame(D, I) && notsame(D, E) && notsame(D, C)) {\n" +
                "            if (all_eq3(D, A, H, S) && none_eq2(D, B, src(1.0, 2.0))) J = L;\n" +
                "            if (all_eq3(D, G, B, P) && none_eq2(D, H, src(1.0, -2.0))) L = J;\n" +
                "        }\n" +
                "" +
                "        // Left of a 1:2 or -1:2 slope (the 2:1 patterns above transposed)\n" +
                "        if (notsame(F, E) && notsame(F, A) && notsame(F, G)) {\n" +
                "            if (all_eq3(F, C, H, S) && none_eq2(F, B, src(-1.0, 2.0))) K = M;\n" +
                "            if (all_eq3(F, I, B, P) && none_eq2(F, H, src(-1.0, -2.0))) M = K;\n" +
                "        }\n" +
                "    }\n" +
                "" +
                "    // Determine which of our 4 output pixels we need to use (v grows downwards, so a.y < 0.5 is the top half)\n" +
                "    vec2 a = fract(uv * texSize);\n" +
                "    vec3 color = (a.x < 0.5) ? (a.y < 0.5 ? J : L) : (a.y < 0.5 ? K : M);\n" +
                "    // Swap back to the frame texture's channel order, since sampleScreen() reads the BGR texels as RGB\n" +
                "    gl_FragColor = vec4(color.bgr, 1.0);\n" +
                "}"
    )
}
