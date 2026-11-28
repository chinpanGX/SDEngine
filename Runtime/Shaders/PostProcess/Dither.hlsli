// ディザ（FR-PP-01）。Interleaved Gradient Noise（Jimenez 2014）。8 ビットへ落とす前に 1/255 の振幅で足す。
#ifndef SDENGINE_DITHER_HLSLI
#define SDENGINE_DITHER_HLSLI

float InterleavedGradientNoise(float2 pixel)
{
    return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}

#endif
