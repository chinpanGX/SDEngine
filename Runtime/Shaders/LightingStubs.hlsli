// Deferred Lighting のスタブ（FR-RND-01）。IBL は EnvironmentIbl.hlsli に替えた。
#ifndef LIGHTING_STUBS_HLSLI
#define LIGHTING_STUBS_HLSLI

// GI のスタブ（光なし）。PunctualLights は ClusteredLighting.hlsli（FR-RND-03）に替えた。
float3 GiStub(float3 world_position, float3 normal)
{
    return float3(0.0, 0.0, 0.0);
}

#endif
