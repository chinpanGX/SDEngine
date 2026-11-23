// 露出の式（FR-RND-02）。CPU の RenderPipeline/Exposure.cpp と同じ式、同じ順で計算する。
#ifndef SDENGINE_EXPOSURE_HLSLI
#define SDENGINE_EXPOSURE_HLSLI

// EV100 = log2(N^2 / t * 100 / S)（HDRP と Frostbite の式）。
float ComputeEv100(float aperture, float shutter_speed, float iso)
{
    return log2(aperture * aperture / shutter_speed * 100.0f / iso);
}

// 露出係数 = 1 / (1.2 * 2^EV100)。
float ComputeExposureFromEv100(float ev100)
{
    return 1.0f / (1.2f * exp2(ev100));
}

#endif
