#include "pch.h"
#include "RenderPipeline/RenderPipelineAsset.h"

#include <algorithm>

namespace SDEngine::RenderPipeline
{
    RenderPipelineAsset::RenderPipelineAsset(Asset::RenderPipelineAssetDesc desc) : desc(std::move(desc))
    {
    }

    const Asset::RenderPipelineAssetDesc& RenderPipelineAsset::GetDesc() const
    {
        return this->desc;
    }

    void RenderPipelineAsset::SetDesc(Asset::RenderPipelineAssetDesc value)
    {
        this->desc = std::move(value);
    }

    ShadowSettings RenderPipelineAsset::GetShadowSettings() const
    {
        ShadowSettings settings;
        settings.max_distance = this->desc.shadow_max_distance > 0.0f ? this->desc.shadow_max_distance : 1.0f;
        settings.cascade_count = static_cast<uint32_t>(
            std::clamp(this->desc.shadow_cascade_count, 1, static_cast<int32_t>(MAX_SHADOW_CASCADES)));
        settings.resolution = static_cast<uint32_t>(std::max(this->desc.shadow_resolution, 1));
        return settings;
    }
}
