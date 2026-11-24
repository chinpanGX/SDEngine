#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "Asset/MetaFile.h"
#include "Core/Math.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    enum class AlphaMode : uint32_t
    {
        Opaque,
        Mask,
        Blend,
    };

    enum class OutlineWidthMode : uint32_t
    {
        None,
        WorldCoordinates,
        ScreenCoordinates,
    };

    // MToon のテクスチャの指定 1 つ。glTF の textureInfo と、KHR_texture_transform をまとめたもの。
    struct MToonTextureRef
    {
        // ModelData::textures の添字（glTF の texture が指す image）。無ければ -1。
        int32_t texture = -1;
        uint32_t tex_coord = 0;
        // 法線テクスチャの強さ。ほかのテクスチャでは使わない。
        float scale = 1.0f;
        // KHR_texture_transform が付いていたか。付いていなければ、下の 4 つは単位の変換になる。
        bool has_transform = false;
        Float2 transform_offset = {0, 0};
        Float2 transform_scale = {1, 1};
        float transform_rotation = 0.0f;
        // KHR_texture_transform の texCoord（tex_coord を上書きする）。無ければ -1。
        int32_t transform_tex_coord = -1;

        [[nodiscard]] bool IsSet() const noexcept
        {
            return this->texture >= 0;
        }
        [[nodiscard]] friend bool operator==(const MToonTextureRef&, const MToonTextureRef&) = default;
    };

    // VRMC_materials_mtoon 1.0 の全項目と、glTF のマテリアルの共通の項目（S-11 の表）。
    // 各メンバの初期値は、仕様の既定値（書かれていない項目は初期値のまま残る）。
    struct MToonMaterialDesc
    {
        std::string name;
        AlphaMode alpha_mode = AlphaMode::Opaque;
        float alpha_cutoff = 0.5f;
        bool double_sided = false;
        bool transparent_with_z_write = false;
        int32_t render_queue_offset_number = 0;

        Float4 base_color_factor = {1, 1, 1, 1};
        MToonTextureRef base_color_texture;
        Float3 shade_color_factor = {0, 0, 0};
        MToonTextureRef shade_multiply_texture;
        float shading_shift_factor = 0.0f;
        MToonTextureRef shading_shift_texture;
        float shading_toony_factor = 0.9f;
        MToonTextureRef normal_texture;
        float gi_equalization_factor = 0.9f;
        Float3 emissive_factor = {0, 0, 0};
        MToonTextureRef emissive_texture;

        Float3 matcap_factor = {1, 1, 1};
        MToonTextureRef matcap_texture;
        Float3 parametric_rim_color_factor = {0, 0, 0};
        float parametric_rim_fresnel_power_factor = 5.0f;
        float parametric_rim_lift_factor = 0.0f;
        MToonTextureRef rim_multiply_texture;
        float rim_lighting_mix_factor = 1.0f;

        OutlineWidthMode outline_width_mode = OutlineWidthMode::None;
        float outline_width_factor = 0.0f;
        MToonTextureRef outline_width_multiply_texture;
        Float3 outline_color_factor = {0, 0, 0};
        float outline_lighting_mix_factor = 1.0f;

        // UV Animation は読むだけで、描画では使わない（Q-TOON-03）。
        MToonTextureRef uv_animation_mask_texture;
        float uv_animation_scroll_x_speed_factor = 0.0f;
        float uv_animation_scroll_y_speed_factor = 0.0f;
        float uv_animation_rotation_speed_factor = 0.0f;
    };

    // glTF の materials の要素 1 つ（JSON）から、MToonMaterialDesc を作る。VRMC_materials_mtoon
    // が無ければ、すべて既定値。 texture_images は、glTF の texture の添字から image
    // の添字（ModelData::textures）への表で、無ければ -1。
    // 形が違う項目があれば、その項目の名前を入れた理由の文字列で返す。KHR_texture_transform を使うテクスチャは、
    // マテリアルの名前と欄の名前をログに書く。
    [[nodiscard]] Result<MToonMaterialDesc, std::string> ReadMToonMaterial(const nlohmann::json& material,
                                                                           std::span<const int32_t> texture_images);

    // .meta の vrmMaterialOverrides の 1 件を、MToonMaterialDesc に当てる（FR-TOON-07）。値の無い項目は変えない。
    // キーは VRMC_materials_mtoon の項目名。知らないキーは無視する。
    void ApplyVrmMaterialOverrides(MToonMaterialDesc& desc, const MetaVrmMaterialOverride& override_values);

    // .meta のテクスチャの項目名（baseColorTexture、shadeMultiplyTexture など）が指す MToonTextureRef。
    // 知らない名前は nullptr（FR-TOON-07、D-EDT-37）。
    [[nodiscard]] MToonTextureRef* FindMToonTextureSlot(MToonMaterialDesc& desc, std::string_view key) noexcept;

    // テクスチャの参照 {fileID: 0, guid, type: 3}（JSON）から GUID を取る。参照の形でなければ std::nullopt。
    [[nodiscard]] std::optional<std::string> ReadVrmTextureGuid(const nlohmann::json& value);

    // DocPatch（path は vrmMaterialOverrides/<index>/<key>、値は数値か {r,g,b,a}）の 1 件を materials に当てる。
    // 経路か値の形が違うときは false で、何も変えない（FR-TOON-07）。
    [[nodiscard]] bool ApplyVrmMaterialPatch(std::vector<MToonMaterialDesc>& materials, std::string_view path,
                                             const nlohmann::json& value);
}
