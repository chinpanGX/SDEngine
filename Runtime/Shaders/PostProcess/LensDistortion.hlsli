#ifndef SDENGINE_LENS_DISTORTION_HLSLI
#define SDENGINE_LENS_DISTORTION_HLSLI

// FR-PP-02: Lens Distortion の UV の変換。Unity 6.7 URP の Lens Distortion の式に沿った自前の解釈で、
// CPU 側の基準は Tests の LensDistortionReference.cpp。式を変えたら両方をそろえる。
//   intensity: -1 から 1（正で樽型の逆、負で樽型。URP と同じ向き）
//   multiplier: x と y の効きの倍率  center: 歪みの中心（UV）  scale: 歪ませる前の拡大率
float2 DistortUv(float2 uv, float intensity, float2 multiplier, float2 center, float scale)
{
    const float DEG_TO_RAD = 0.017453292519943295;
    uv = (uv - 0.5) * scale + 0.5;
    const float2 ruv = multiplier * (uv - center);
    const float ru = length(ruv);
    if (ru < 1e-6)
    {
        return uv;
    }
    const float amount = intensity * 100.0;
    const float theta = min(160.0, 1.6 * max(abs(amount), 1.0)) * DEG_TO_RAD;
    const float sigma = 2.0 * tan(theta * 0.5);
    const float factor = intensity > 0.0 ? tan(ru * theta) / (ru * sigma)
                                         : (1.0 / theta) * atan(ru * sigma) / ru;
    return uv + ruv * (factor - 1.0);
}

#endif
