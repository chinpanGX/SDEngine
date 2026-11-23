#pragma once

#include <cstdint>
#include <string_view>

#include <nlohmann/json.hpp>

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

        // DocPatch の 1 項目の変更を入れる。path は YAML のキー名（m_Hdr、m_ShadowResolution など）、value はその値の
        // JSON （真偽は bool、数は number、Default Volume Profile は {"fileID", "guid"} か null、m_RendererFeatures
        // は文字列の配列）。 知らない path、型の合わない value は、何も変えずに false。
        bool ApplyPatch(std::string_view path, const nlohmann::json& value);

        // SetDesc と ApplyPatch が成功するたびに増える。描画側が、変更に気づくための数。
        [[nodiscard]] uint64_t GetRevision() const noexcept;

        // Shadows の値を ShadowSettings にして返す。範囲外の値（分割 0、解像度 0 など）は、動くように丸める。
        [[nodiscard]] ShadowSettings GetShadowSettings() const;

      private:
        Asset::RenderPipelineAssetDesc desc;
        uint64_t revision = 0;
    };
}
