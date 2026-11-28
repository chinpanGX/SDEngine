#ifndef SDENGINE_COLOR_SPACE_YCOCG_HLSLI
#define SDENGINE_COLOR_SPACE_YCOCG_HLSLI

// RGB と YCoCg の変換（FR-RND-06。TAA の近傍クリップが使う）。Y は明るさ、Co と Cg は色の差で、0 が無彩色。

float3 RgbToYCoCg(float3 rgb)
{
    return float3(0.25 * rgb.r + 0.5 * rgb.g + 0.25 * rgb.b, 0.5 * rgb.r - 0.5 * rgb.b,
                  -0.25 * rgb.r + 0.5 * rgb.g - 0.25 * rgb.b);
}

float3 YCoCgToRgb(float3 ycocg)
{
    return float3(ycocg.x + ycocg.y - ycocg.z, ycocg.x + ycocg.z, ycocg.x - ycocg.y - ycocg.z);
}

#endif
