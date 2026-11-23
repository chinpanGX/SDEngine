// Deferred Lighting のスタブ（FR-RND-01）。後のまとまりの要件が、本物に替える。
#ifndef LIGHTING_STUBS_HLSLI
#define LIGHTING_STUBS_HLSLI

// IBL のスタブ（FR-RND-05 で替える）。拡散も鏡面も、白、L = 1 の一様な放射輝度。
float3 SampleIblDiffuseStub(float3 normal)
{
    return float3(1.0, 1.0, 1.0);
}

float3 SampleIblSpecularStub(float3 reflection, float perceptual_roughness)
{
    return float3(1.0, 1.0, 1.0);
}

// Shadows のスタブ（影なし）。
float ShadowStub(float3 world_position, float3 normal)
{
    return 1.0;
}

// PunctualLights と GI のスタブ（光なし）。
float3 PunctualLightsStub(float3 world_position, float3 normal, float3 view)
{
    return float3(0.0, 0.0, 0.0);
}

float3 GiStub(float3 world_position, float3 normal)
{
    return float3(0.0, 0.0, 0.0);
}

#endif
