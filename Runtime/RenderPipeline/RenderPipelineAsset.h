#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "Asset/RenderPipelineAssetDesc.h"
#include "RenderPipeline/Shadows/ShadowSettings.h"
#include "RenderPipeline/Upscale/UpscaleSettings.h"
#include "RenderPipeline/Volume/VolumeProfile.h"

namespace SDEngine::Asset
{
    class AssetRegistry;
}

namespace SDEngine::RenderPipeline
{
    // 直接光の拡散項（FR-RND-09）。Asset::DiffuseModel と同じ値。Burley はシェーダの define で選ぶ。
    enum class DiffuseModel : uint32_t
    {
        Lambert = 0,
        Burley = 1,
    };

    // Render Pipeline Asset の実行時の保持。Desc の全項目を持ち、いま動きにつながっているのは Shadows と
    // Default Volume Profile だけ。ほかは保持だけで、後の要件が読む。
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
        // は {"name", "enabled"} の配列）。 知らない path、型の合わない value は、何も変えずに false。
        bool ApplyPatch(std::string_view path, const nlohmann::json& value);

        // SetDesc と ApplyPatch が成功するたびに増える。描画側が、変更に気づくための数。
        [[nodiscard]] uint64_t GetRevision() const noexcept;

        // Shadows の値を ShadowSettings にして返す。範囲外の値（分割 0、解像度 0 など）は、動くように丸める。
        [[nodiscard]] ShadowSettings GetShadowSettings() const;

        // Render Scale と Upscaler Priority を返す。並びの知らない値は飛ばす。
        [[nodiscard]] UpscaleSettings GetUpscaleSettings() const;

        // 直接光の拡散項を返す。
        [[nodiscard]] DiffuseModel GetDiffuseModel() const noexcept;

      private:
        Asset::RenderPipelineAssetDesc desc;
        uint64_t revision = 0;
    };

    // asset の Default Volume Profile の参照（GUID）から、Profile を読んで返す（起動時と、DocPatch / DocSet で変わった
    // とき）。無参照、registry に無い GUID、読めないときは nullopt（Default Profile
    // 無しで動く）。読めないときは警告を出す。
    [[nodiscard]] std::optional<VolumeProfile> LoadDefaultVolumeProfile(const RenderPipelineAsset& asset,
                                                                        const Asset::AssetRegistry& registry,
                                                                        const std::filesystem::path& project_directory);
}
