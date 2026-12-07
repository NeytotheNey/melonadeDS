// C++ form of Div64_32_32 and its helpers from melonDS-android-lib/src/GPU3D_Compute_shaders.h
// (Rasterise, YFactorShift 8): the GLSL with the table as a C array and `out uint` as `uint&`
uint Umulh(uint a, uint b)
{
    uint lo, hi;
    umulExtended(a, b, hi, lo);
    return hi;
}

const uint startTable[256] = {
    254U, 252U, 250U, 248U, 246U, 244U, 242U, 240U, 238U, 236U, 234U, 233U, 231U, 229U, 227U, 225U, 224U, 222U, 220U, 218U, 217U, 215U, 213U, 212U, 210U, 208U, 207U, 205U, 203U, 202U, 200U, 199U, 197U, 195U, 194U, 192U, 191U, 189U, 188U, 186U, 185U, 183U, 182U, 180U, 179U, 178U, 176U, 175U, 173U, 172U, 170U, 169U, 168U, 166U, 165U, 164U, 162U, 161U, 160U, 158U, 
157U, 156U, 154U, 153U, 152U, 151U, 149U, 148U, 147U, 146U, 144U, 143U, 142U, 141U, 139U, 138U, 137U, 136U, 135U, 134U, 132U, 131U, 130U, 129U, 128U, 127U, 126U, 125U, 123U, 122U, 121U, 120U, 119U, 118U, 117U, 116U, 115U, 114U, 113U, 112U, 111U, 110U, 109U, 108U, 107U, 106U, 105U, 104U, 103U, 102U, 101U, 100U, 99U, 98U, 97U, 96U, 95U, 94U, 93U, 92U, 91U, 90U, 89U, 88U, 88U, 87U, 86U, 85U, 84U, 83U, 82U, 81U, 80U, 80U, 79U, 78U, 77U, 76U, 75U, 74U, 74U, 73U, 72U, 71U, 70U, 70U, 69U, 68U, 67U, 66U, 66U, 65U, 64U, 63U, 62U, 62U, 61U, 60U, 59U, 59U, 58U, 57U, 56U, 56U, 55U, 54U, 53U, 53U, 52U, 51U, 50U, 50U, 49U, 48U, 48U, 47U, 46U, 46U, 45U, 44U, 43U, 43U, 42U, 41U, 41U, 40U, 39U, 39U, 38U, 37U, 37U, 36U, 35U, 35U, 34U, 33U, 33U, 32U, 32U, 31U, 30U, 30U, 29U, 28U, 28U, 27U, 27U, 26U, 25U, 25U, 24U, 24U, 23U, 22U, 22U, 21U, 21U, 20U, 19U, 19U, 18U, 18U, 17U, 17U, 16U, 15U, 15U, 14U, 14U, 13U, 13U, 12U, 12U, 11U, 10U, 10U, 9U, 9U, 8U, 8U, 7U, 7U, 6U, 6U, 5U, 5U, 4U, 4U, 3U, 3U, 2U, 2U, 1U, 1U, 0U, 0U
};

uint Div(uint x, uint y, uint& r)
{
    // https://www.microsoft.com/en-us/research/publication/software-integer-division/
    uint k = uint(31 - findMSB(y));
    uint ty = (y << k) >> (32U - 9U);
    uint t = startTable[ty - 256U] + 256U;
    uint z = (t << (32U - 9U)) >> (32U - k - 1U);
    uint my = 0U - y;

    z += Umulh(z, my * z);
    z += Umulh(z, my * z);

    uint q = Umulh(x, z);
    r = x - y * q;
    if(r >= y)
    {
        r = r - y;
        q = q + 1U;
        if(r >= y)
        {
            r = r - y;
            q = q + 1U;
        }
    }

    return q;
}

uint Div64_32_32(uint numHi, uint numLo, uint den)
{
    // based on https://github.com/ridiculousfish/libdivide/blob/3bd34388573681ce563348cdf04fe15d24770d04/libdivide.h#L469
    // modified to work with half the size 64/32=32 instead of 128/64=64
    // for further details see https://ridiculousfish.com/blog/posts/labor-of-division-episode-iv.html

    // We work in base 2**16.
    // A uint32 holds a single digit (in the lower 16 bit). A uint32 holds two digits.
    // Our numerator is conceptually [num3, num2, num1, num0].
    // Our denominator is [den1, den0].
    const uint b = (1U << 16);

    // Determine the normalization factor. We multiply den by this, so that its leading digit is at
    // least half b. In binary this means just shifting left by the number of leading zeros, so that
    // there's a 1 in the MSB.
    // We also shift numer by the same amount. This cannot overflow because numHi < den.
    // The expression (-shift & 63) is the same as (64 - shift), except it avoids the UB of shifting
    // by 64. (it's also UB in GLSL!!!!)
    uint shift = uint(31 - findMSB(den));
    den <<= shift;
    numHi <<= shift;
    numHi |= (numLo >> (-shift & 31U)) & uint(-int(shift) >> 31);
    numLo <<= shift;

    // Extract the low digits of the numerator and both digits of the denominator.
    uint num1 = (numLo >> 16);
    uint num0 = (numLo & 0xFFFFU);
    uint den1 = (den >> 16);
    uint den0 = (den & 0xFFFFU);

    // We wish to compute q1 = [n3 n2 n1] / [d1 d0].
    // Estimate q1 as [n3 n2] / [d1], and then correct it.
    // Note while qhat may be 2 digits, q1 is always 1 digit.

    uint rhat;
    uint qhat = Div(numHi, den1, rhat);
    uint c1 = qhat * den0;
    uint c2 = rhat * b + num1;
    if (c1 > c2) qhat -= (c1 - c2 > den) ? 2U : 1U;
    uint q1 = qhat & 0xFFFFU;

    // Compute the true (partial) remainder.
    uint rem = numHi * b + num1 - q1 * den;

    // We wish to compute q0 = [rem1 rem0 n0] / [d1 d0].
    // Estimate q0 as [rem1 rem0] / [d1] and correct it.
    qhat = Div(rem, den1, rhat);
    c1 = qhat * den0;
    c2 = rhat * b + num0;
    if (c1 > c2) qhat -= (c1 - c2 > den) ? 2U : 1U;

    return bitfieldInsert(qhat, q1, 16, 16);
}
