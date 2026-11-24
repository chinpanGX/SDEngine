#pragma once

#include "Core/Reflection/ValueTypes.h"
#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // 大気散乱の空のオーバーライド（FR-RND-05。D-RND-06）。名前と意味は HDRP の PhysicallyBasedSky に合わせる（D-CNV-06）。
    // 出典: https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/Override-Physically-Based-Sky.html
    // 距離は km。HDRP の既定値の正確な数値は確かめていないので、Hillaire 2020 の地球の値を既定にする。
    struct PhysicallyBasedSky : VolumeComponent
    {
        MinFloatParameter planetary_radius{6360.0f, 1.0f};
        MinFloatParameter atmosphere_thickness{60.0f, 1.0f};
        MinFloatParameter air_maximum_altitude{8.0f, 0.1f};
        ColorParameter air_tint{Color{1.0f, 1.0f, 1.0f, 1.0f}};
        MinFloatParameter aerosol_maximum_altitude{1.2f, 0.1f};
        MinFloatParameter aerosol_density{1.0f, 0.0f};
        ColorParameter aerosol_tint{Color{1.0f, 1.0f, 1.0f, 1.0f}};
        ClampedFloatParameter aerosol_anisotropy{0.8f, -0.99f, 0.99f};
        MinFloatParameter ozone_density_dimmer{1.0f, 0.0f};
        ColorParameter ground_tint{Color{0.3f, 0.3f, 0.3f, 1.0f}};
        MinFloatParameter camera_height{0.1f, 0.0f};
    };
}
