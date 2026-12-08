// divcheck: host check of design B (SporkGL's DivB, GPU3D_Compute_SporkShaders.h) against
// Div64_32_32, over the operand ranges of CalcYFactorX (GPU3D_Compute_shaders.h): W0, W1 in
// [0, 0xFFFF] (FinalW is 16 bit), span width up to 4096 hi-res pixels, x in [0, width). It
// prints 0 mismatches when divide B is exact. Build and run (about 20 s):
//   c++ -O2 -std=c++17 -ffp-contract=off divcheck.cpp -o /tmp/divcheck && /tmp/divcheck
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>

typedef uint32_t uint;
static void umulExtended(uint a, uint b, uint& hi, uint& lo)
{
    uint64_t p = uint64_t(a) * b;
    hi = uint(p >> 32);
    lo = uint(p);
}
static int findMSB(uint v) { return v ? 31 - __builtin_clz(v) : -1; }
static uint bitfieldInsert(uint base, uint ins, int off, int bits)
{
    uint mask = ((1u << bits) - 1u) << off;
    return (base & ~mask) | ((ins << off) & mask);
}
#include "ds_math_cpp.inc"

// float estimate models: 0 = correctly rounded a*256/den (IEEE), 1 = a*256 * (1/den);
// then the estimate is moved by -3..+3 ulp, wider than ES 3.2's 2.5 ulp for highp division
static float Estimate(uint a, uint den, int model, int ulp)
{
    volatile float fa = float(a), fd = float(den);
    float f = model == 0 ? (fa * 256.0f) / fd : (fa * 256.0f) * (1.0f / fd);
    for (; ulp > 0; ulp--) f = nextafterf(f, INFINITY);
    for (; ulp < 0; ulp++) f = nextafterf(f, -INFINITY);
    return f;
}

static uint DivB(uint a, uint numHi, uint numLo, uint den, float f)
{
    uint q = uint(f);
    uint pHi, pLo;
    umulExtended(q, den, pHi, pLo);
    uint rLo = numLo - pLo;
    uint rHi = numHi - pHi - (numLo < pLo ? 1U : 0U);
    if (int(rHi) < 0)
        q -= 1U;
    else if (rHi != 0U || rLo >= den)
        q += 1U;
    return q;
}

static uint64_t cases, refMismatch, mismatch[2][7], estOff[2][7];

static void Check(int width, int x, uint W0, uint W1)
{
    uint a = uint(x) * W0;
    uint numHi = a >> (32 - 8), numLo = a << 8;
    uint den = a + uint(width - x) * W1;
    if (den == 0) return;  // CalcYFactorX returns 0 before dividing
    cases++;
    uint exact = Div64_32_32(numHi, numLo, den);
    if (exact != uint((uint64_t(a) << 8) / den)) refMismatch++;
    for (int m = 0; m < 2; m++)
        for (int u = -3; u <= 3; u++)
        {
            float f = Estimate(a, den, m, u);
            if (uint(f) != exact) estOff[m][u + 3]++;
            if (DivB(a, numHi, numLo, den, f) != exact) mismatch[m][u + 3]++;
        }
}

int main()
{
    const uint edges[] = {0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 17, 127, 128, 129, 255, 256, 257, 1000,
        4095, 4096, 4097, 0x7FFF, 0x8000, 0x8001, 0xFFFE, 0xFFFF};
    const int widths[] = {1, 2, 3, 4, 5, 7, 8, 15, 16, 17, 255, 256, 257, 511, 512, 1023, 1024, 1536,
        2047, 2048, 2732, 3072, 4095, 4096};
    // 1: every x of each width, W0 and W1 from the edge values
    for (int w : widths)
        for (int x = 0; x < w; x++)
            for (uint W0 : edges)
                for (uint W1 : edges) Check(w, x, W0, W1);
    // 2: width 256 (1x) and 2048 (8x), every x, W0 and W1 on a grid
    for (int w : {256, 2048})
        for (uint W0 = 0; W0 <= 0xFFFF; W0 += (w == 256 ? 257 : 4099))
            for (uint W1 = 0; W1 <= 0xFFFF; W1 += (w == 256 ? 257 : 4099))
                for (int x = 0; x < w; x++) Check(w, x, W0, W1);
    // 3: random
    std::mt19937_64 rng(12345);
    for (long i = 0; i < 200000000L; i++)
    {
        uint64_t r = rng();
        int w = 1 + int(r % 4096);
        int x = int((r >> 12) % uint64_t(w));
        Check(w, x, uint(r >> 24) & 0xFFFF, uint(r >> 40) & 0xFFFF);
    }
    printf("cases %llu, Div64_32_32 vs 64-bit reference mismatches %llu\n", (unsigned long long)cases,
        (unsigned long long)refMismatch);
    for (int m = 0; m < 2; m++)
        for (int u = -3; u <= 3; u++)
            printf("model %s, estimate %+d ulp: truncated estimate off %llu, DivB mismatches %llu\n",
                m == 0 ? "a*256/den" : "a*256*(1/den)", u, (unsigned long long)estOff[m][u + 3],
                (unsigned long long)mismatch[m][u + 3]);
    return 0;
}
