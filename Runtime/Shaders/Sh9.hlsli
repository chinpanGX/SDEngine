#ifndef SDENGINE_SH9_HLSLI
#define SDENGINE_SH9_HLSLI

// SH9（球面調和関数の 3 次まで。FR-RND-05）。係数の並びは l=0 の 1 つ、l=1 の 3 つ（y, z, x）、l=2 の 5 つ（xy, yz, 3z²-1, xz, x²-y²）。

static const float SH9_PI = 3.14159265358979323846f;

// キューブの面の並びは +X, -X, +Y, -Y, +Z, -Z。面の中の (x, y) は左上が (0, 0)。戻り値は正規化済み。
float3 CubeTexelDirection(uint face, uint x, uint y, uint size)
{
    const float u = ((x + 0.5f) / size) * 2.0f - 1.0f;
    const float v = ((y + 0.5f) / size) * 2.0f - 1.0f;
    float3 d;
    switch (face)
    {
    case 0: d = float3(1, -v, -u); break;
    case 1: d = float3(-1, -v, u); break;
    case 2: d = float3(u, 1, v); break;
    case 3: d = float3(u, -1, -v); break;
    case 4: d = float3(u, -v, 1); break;
    default: d = float3(-u, -v, -1); break;
    }
    return normalize(d);
}

// 画素 1 つの立体角（面の上の 2/size 四方の領域）。
float CubeTexelSolidAngle(uint x, uint y, uint size)
{
    const float u = ((x + 0.5f) / size) * 2.0f - 1.0f;
    const float v = ((y + 0.5f) / size) * 2.0f - 1.0f;
    const float area = (2.0f / size) * (2.0f / size);
    return area / pow(1.0f + u * u + v * v, 1.5f);
}

void Sh9Basis(float3 d, out float basis[9])
{
    basis[0] = 0.282095f;
    basis[1] = 0.488603f * d.y;
    basis[2] = 0.488603f * d.z;
    basis[3] = 0.488603f * d.x;
    basis[4] = 1.092548f * d.x * d.y;
    basis[5] = 1.092548f * d.y * d.z;
    basis[6] = 0.315392f * (3.0f * d.z * d.z - 1.0f);
    basis[7] = 1.092548f * d.x * d.z;
    basis[8] = 0.546274f * (d.x * d.x - d.y * d.y);
}

// 放射照度 E(n)（コサイン葉で畳み込み済み。Lambert の拡散は albedo * E / π）。coefficients は 9 個の RGB。
float3 EvaluateSh9Irradiance(float3 coefficients[9], float3 n)
{
    float basis[9];
    Sh9Basis(n, basis);
    const float band_weight[9] = {SH9_PI,           2.0f * SH9_PI / 3.0f, 2.0f * SH9_PI / 3.0f, 2.0f * SH9_PI / 3.0f,
                                  SH9_PI / 4.0f,    SH9_PI / 4.0f,        SH9_PI / 4.0f,        SH9_PI / 4.0f,
                                  SH9_PI / 4.0f};
    float3 e = 0;
    [unroll] for (uint i = 0; i < 9; ++i)
    {
        e += coefficients[i] * (basis[i] * band_weight[i]);
    }
    return max(e, 0.0f);
}

#endif
