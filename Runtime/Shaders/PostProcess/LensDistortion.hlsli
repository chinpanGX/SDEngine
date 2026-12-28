#ifndef SDENGINE_LENS_DISTORTION_HLSLI
#define SDENGINE_LENS_DISTORTION_HLSLI

// Lens Distortion の UV の変換。CPU 側の基準は Tests の LensDistortionReference.cpp。式を変えたら両方をそろえる。
// 出典: Devernay と Faugeras 2001「Straight lines have to be straight」の FOV モデル。式から導いた。
//   画角 w のレンズで、歪みの無い半径 ru と、歪んだ半径 rd の関係は
//   rd = atan(2 * ru * tan(w / 2)) / w、逆は ru = tan(rd * w) / (2 * tan(w / 2))。

// Intensity（-1 から 1）から、FOV モデルの画角 w（ラジアン）へ。
// Intensity の 1% を 1.6 度にし、1.6 度から 160 度で切る。
// Unity の Lens Distortion と同じ Intensity で、同じ歪みの量にするための換算。
float LensDistortionFov(float intensity)
{
    return radians(clamp(160.0 * abs(intensity), 1.6, 160.0));
}

//   intensity: -1 から 1（正で樽型の逆、負で樽型）
//   multiplier: x と y の効きの倍率  center: 歪みの中心（UV）  scale: 歪ませる前の拡大率
float2 DistortUv(float2 uv, float intensity, float2 multiplier, float2 center, float scale)
{
    uv = 0.5 + (uv - 0.5) * scale;
    const float2 from_center = (uv - center) * multiplier;
    const float radius = length(from_center);
    if (radius < 1e-6)
    {
        return uv; // 中心は動かない。向きも決まらない
    }
    const float fov = LensDistortionFov(intensity);
    const float two_tan_half = 2.0 * tan(0.5 * fov);
    // 正の Intensity は、歪んだ半径から歪みの無い半径へ。負は、その逆。
    const float new_radius = intensity > 0.0 ? tan(radius * fov) / two_tan_half : atan(radius * two_tan_half) / fov;
    // 半径の変わった分だけ、中心からの向きへ動かす。
    return uv + from_center / radius * (new_radius - radius);
}

#endif
