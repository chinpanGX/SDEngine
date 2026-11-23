#pragma once

#include "Asset/RenderPipelineAssetDesc.h"
#include "RenderPipeline/Shadows/ShadowSettings.h"

namespace SDEngine::RenderPipeline
{
    // Render Pipeline Asset の実行時の保持（FR-INS-09）。Desc の全項目を持ち、いま動きにつながっているのは Shadows と
    // Default Volume Profile だけ。ほかは保持だけで、後の要件（FR-PP-07、FR-TOON-03、FR-GI-03）が読む。
    class RenderPipelineAsset
    {
      public:
        RenderPipelineAsset() = default;
        explicit RenderPipelineAsset(Asset::RenderPipelineAssetDesc desc);

        [[nodiscard]] const Asset::RenderPipelineAssetDesc& GetDesc() const;
        // 同期（DocPatch、DocSet）で中身を差し替える。
        void SetDesc(Asset::RenderPipelineAssetDesc desc);

        // Shadows の値を ShadowSettings にして返す。範囲外の値（分割 0、解像度 0 など）は、動くように丸める。
        [[nodiscard]] ShadowSettings GetShadowSettings() const;

      private:
        Asset::RenderPipelineAssetDesc desc;
    };
}
