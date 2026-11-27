#include "pch.h"

#include "Asset/Vrm/MToonMaterialDesc.h"

#include <array>
#include <charconv>

#include "Core/Log.h"

namespace SDEngine::Asset
{
    namespace
    {
        // 読んでいる途中の失敗は、最初の 1 件の理由だけを error に残し、以降の読み込みは何もしない。
        // nlohmann/json の例外を使わずに、項目の名前つきの理由を返すため。
        struct Reader
        {
            std::string error;
        };

        const nlohmann::json* Find(const nlohmann::json& object, std::string_view key)
        {
            const auto found = object.find(std::string(key));
            return found == object.end() ? nullptr : &*found;
        }

        void Fail(Reader& reader, std::string_view key, std::string_view why)
        {
            if (reader.error.empty())
            {
                reader.error = std::format("{} {}", key, why);
            }
        }

        void ReadNumber(Reader& reader, const nlohmann::json& object, std::string_view key, float& out)
        {
            const nlohmann::json* value = Find(object, key);
            if (!reader.error.empty() || value == nullptr)
            {
                return;
            }
            if (!value->is_number())
            {
                Fail(reader, key, "が数値ではない");
                return;
            }
            out = value->get<float>();
        }

        void ReadInteger(Reader& reader, const nlohmann::json& object, std::string_view key, int32_t& out)
        {
            const nlohmann::json* value = Find(object, key);
            if (!reader.error.empty() || value == nullptr)
            {
                return;
            }
            if (!value->is_number_integer())
            {
                Fail(reader, key, "が整数ではない");
                return;
            }
            out = value->get<int32_t>();
        }

        void ReadBool(Reader& reader, const nlohmann::json& object, std::string_view key, bool& out)
        {
            const nlohmann::json* value = Find(object, key);
            if (!reader.error.empty() || value == nullptr)
            {
                return;
            }
            if (!value->is_boolean())
            {
                Fail(reader, key, "が真偽値ではない");
                return;
            }
            out = value->get<bool>();
        }

        // 数値 count 個の配列。count 個の数値でなければ、out は変えない。
        bool ReadNumbers(Reader& reader, const nlohmann::json& object, std::string_view key, std::span<float> out)
        {
            const nlohmann::json* value = Find(object, key);
            if (!reader.error.empty() || value == nullptr)
            {
                return false;
            }
            if (!value->is_array() || value->size() != out.size() ||
                !std::ranges::all_of(*value, [](const nlohmann::json& item) { return item.is_number(); }))
            {
                Fail(reader, key, std::format("が数値 {} 個の配列ではない", out.size()));
                return false;
            }
            for (size_t i = 0; i < out.size(); ++i)
            {
                out[i] = (*value)[i].get<float>();
            }
            return true;
        }

        void ReadFloat3(Reader& reader, const nlohmann::json& object, std::string_view key, Float3& out)
        {
            float values[3] = {out.x, out.y, out.z};
            if (ReadNumbers(reader, object, key, values))
            {
                out = {values[0], values[1], values[2]};
            }
        }

        void ReadFloat4(Reader& reader, const nlohmann::json& object, std::string_view key, Float4& out)
        {
            float values[4] = {out.x, out.y, out.z, out.w};
            if (ReadNumbers(reader, object, key, values))
            {
                out = {values[0], values[1], values[2], values[3]};
            }
        }

        void ReadTransform(Reader& reader, std::string_view material_name, const nlohmann::json& transform,
                           std::string_view key, MToonTextureRef& out)
        {
            out.has_transform = true;
            float offset[2] = {out.transform_offset.x, out.transform_offset.y};
            if (ReadNumbers(reader, transform, "offset", offset))
            {
                out.transform_offset = {offset[0], offset[1]};
            }
            float scale[2] = {out.transform_scale.x, out.transform_scale.y};
            if (ReadNumbers(reader, transform, "scale", scale))
            {
                out.transform_scale = {scale[0], scale[1]};
            }
            ReadNumber(reader, transform, "rotation", out.transform_rotation);
            ReadInteger(reader, transform, "texCoord", out.transform_tex_coord);
            if (reader.error.empty())
            {
                LogInfo(std::format("マテリアル {} の {} が KHR_texture_transform を使っている", material_name, key));
            }
        }

        // textureInfo（index、texCoord、scale、KHR_texture_transform）を読む。key のテクスチャが無ければ何もしない。
        void ReadTexture(Reader& reader, std::span<const int32_t> texture_images, std::string_view material_name,
                         const nlohmann::json& object, std::string_view key, MToonTextureRef& out)
        {
            const nlohmann::json* info = Find(object, key);
            if (!reader.error.empty() || info == nullptr)
            {
                return;
            }
            if (!info->is_object())
            {
                Fail(reader, key, "がオブジェクトではない");
                return;
            }
            int32_t index = -1;
            ReadInteger(reader, *info, "index", index);
            if (!reader.error.empty())
            {
                return;
            }
            if (index < 0 || static_cast<size_t>(index) >= texture_images.size())
            {
                Fail(reader, key, std::format("の index {} が textures の範囲の外", index));
                return;
            }
            out.texture = texture_images[static_cast<size_t>(index)];
            int32_t tex_coord = 0;
            ReadInteger(reader, *info, "texCoord", tex_coord);
            if (tex_coord < 0)
            {
                Fail(reader, key, "の texCoord が負");
                return;
            }
            out.tex_coord = static_cast<uint32_t>(tex_coord);
            ReadNumber(reader, *info, "scale", out.scale);

            const nlohmann::json* extensions = Find(*info, "extensions");
            const nlohmann::json* transform =
                extensions != nullptr && extensions->is_object() ? Find(*extensions, "KHR_texture_transform") : nullptr;
            if (transform != nullptr && transform->is_object())
            {
                ReadTransform(reader, material_name, *transform, key, out);
            }
        }

        void ReadAlphaMode(Reader& reader, const nlohmann::json& material, AlphaMode& out)
        {
            const nlohmann::json* value = Find(material, "alphaMode");
            if (!reader.error.empty() || value == nullptr)
            {
                return;
            }
            const std::string text = value->is_string() ? value->get<std::string>() : std::string();
            if (text == "OPAQUE")
            {
                out = AlphaMode::Opaque;
            }
            else if (text == "MASK")
            {
                out = AlphaMode::Mask;
            }
            else if (text == "BLEND")
            {
                out = AlphaMode::Blend;
            }
            else
            {
                Fail(reader, "alphaMode", "が OPAQUE、MASK、BLEND のどれでもない");
            }
        }

        void ReadOutlineWidthMode(Reader& reader, const nlohmann::json& mtoon, OutlineWidthMode& out)
        {
            const nlohmann::json* value = Find(mtoon, "outlineWidthMode");
            if (!reader.error.empty() || value == nullptr)
            {
                return;
            }
            const std::string text = value->is_string() ? value->get<std::string>() : std::string();
            if (text == "none")
            {
                out = OutlineWidthMode::None;
            }
            else if (text == "worldCoordinates")
            {
                out = OutlineWidthMode::WorldCoordinates;
            }
            else if (text == "screenCoordinates")
            {
                out = OutlineWidthMode::ScreenCoordinates;
            }
            else
            {
                Fail(reader, "outlineWidthMode", "が none、worldCoordinates、screenCoordinates のどれでもない");
            }
        }

        void ReadMToonExtension(Reader& reader, std::span<const int32_t> texture_images, const nlohmann::json& mtoon,
                                MToonMaterialDesc& out)
        {
            ReadBool(reader, mtoon, "transparentWithZWrite", out.transparent_with_z_write);
            ReadInteger(reader, mtoon, "renderQueueOffsetNumber", out.render_queue_offset_number);
            ReadFloat3(reader, mtoon, "shadeColorFactor", out.shade_color_factor);
            ReadTexture(reader, texture_images, out.name, mtoon, "shadeMultiplyTexture", out.shade_multiply_texture);
            ReadNumber(reader, mtoon, "shadingShiftFactor", out.shading_shift_factor);
            ReadTexture(reader, texture_images, out.name, mtoon, "shadingShiftTexture", out.shading_shift_texture);
            ReadNumber(reader, mtoon, "shadingToonyFactor", out.shading_toony_factor);
            ReadNumber(reader, mtoon, "giEqualizationFactor", out.gi_equalization_factor);
            ReadFloat3(reader, mtoon, "matcapFactor", out.matcap_factor);
            ReadTexture(reader, texture_images, out.name, mtoon, "matcapTexture", out.matcap_texture);
            ReadFloat3(reader, mtoon, "parametricRimColorFactor", out.parametric_rim_color_factor);
            ReadNumber(reader, mtoon, "parametricRimFresnelPowerFactor", out.parametric_rim_fresnel_power_factor);
            ReadNumber(reader, mtoon, "parametricRimLiftFactor", out.parametric_rim_lift_factor);
            ReadTexture(reader, texture_images, out.name, mtoon, "rimMultiplyTexture", out.rim_multiply_texture);
            ReadNumber(reader, mtoon, "rimLightingMixFactor", out.rim_lighting_mix_factor);
            ReadOutlineWidthMode(reader, mtoon, out.outline_width_mode);
            ReadNumber(reader, mtoon, "outlineWidthFactor", out.outline_width_factor);
            ReadTexture(reader, texture_images, out.name, mtoon, "outlineWidthMultiplyTexture",
                        out.outline_width_multiply_texture);
            ReadFloat3(reader, mtoon, "outlineColorFactor", out.outline_color_factor);
            ReadNumber(reader, mtoon, "outlineLightingMixFactor", out.outline_lighting_mix_factor);
            ReadTexture(reader, texture_images, out.name, mtoon, "uvAnimationMaskTexture",
                        out.uv_animation_mask_texture);
            ReadNumber(reader, mtoon, "uvAnimationScrollXSpeedFactor", out.uv_animation_scroll_x_speed_factor);
            ReadNumber(reader, mtoon, "uvAnimationScrollYSpeedFactor", out.uv_animation_scroll_y_speed_factor);
            ReadNumber(reader, mtoon, "uvAnimationRotationSpeedFactor", out.uv_animation_rotation_speed_factor);
        }
    }

    Result<MToonMaterialDesc, std::string> ReadMToonMaterial(const nlohmann::json& material,
                                                             std::span<const int32_t> texture_images)
    {
        if (!material.is_object())
        {
            return std::unexpected(std::string("マテリアルがオブジェクトではない"));
        }
        MToonMaterialDesc desc;
        const nlohmann::json* name = Find(material, "name");
        if (name != nullptr && name->is_string())
        {
            desc.name = name->get<std::string>();
        }
        Reader reader;

        ReadAlphaMode(reader, material, desc.alpha_mode);
        ReadNumber(reader, material, "alphaCutoff", desc.alpha_cutoff);
        ReadBool(reader, material, "doubleSided", desc.double_sided);
        ReadFloat3(reader, material, "emissiveFactor", desc.emissive_factor);
        ReadTexture(reader, texture_images, desc.name, material, "emissiveTexture", desc.emissive_texture);
        ReadTexture(reader, texture_images, desc.name, material, "normalTexture", desc.normal_texture);

        const nlohmann::json* pbr = Find(material, "pbrMetallicRoughness");
        if (pbr != nullptr && pbr->is_object())
        {
            ReadFloat4(reader, *pbr, "baseColorFactor", desc.base_color_factor);
            ReadTexture(reader, texture_images, desc.name, *pbr, "baseColorTexture", desc.base_color_texture);
        }

        const nlohmann::json* extensions = Find(material, "extensions");
        const nlohmann::json* mtoon =
            extensions != nullptr && extensions->is_object() ? Find(*extensions, "VRMC_materials_mtoon") : nullptr;
        if (mtoon != nullptr)
        {
            if (!mtoon->is_object())
            {
                Fail(reader, "VRMC_materials_mtoon", "がオブジェクトではない");
            }
            else
            {
                ReadMToonExtension(reader, texture_images, *mtoon, desc);
            }
        }

        if (!reader.error.empty())
        {
            return std::unexpected(std::format("マテリアル {}: {}", desc.name, reader.error));
        }
        return desc;
    }

    void ApplyVrmMaterialOverrides(MToonMaterialDesc& desc, const MetaVrmMaterialOverride& override_values)
    {
        const auto& values = override_values.values;
        const auto number = [&values](std::string_view key, float& target) {
            if (const auto found = values.find(key); found != values.end())
            {
                target = found->second[0];
            }
        };
        const auto integer = [&](std::string_view key, auto& target) {
            if (const auto found = values.find(key); found != values.end())
            {
                target = static_cast<std::remove_reference_t<decltype(target)>>(found->second[0]);
            }
        };
        // 列挙型は範囲の外の値を無視する（既定のまま）。
        const auto enumeration = [&](std::string_view key, auto& target, int32_t count) {
            if (const auto found = values.find(key); found != values.end())
            {
                const float raw = found->second[0];
                if (raw >= 0.0f && raw < static_cast<float>(count))
                {
                    target = static_cast<std::remove_reference_t<decltype(target)>>(static_cast<int32_t>(raw));
                }
            }
        };
        const auto flag = [&values](std::string_view key, bool& target) {
            if (const auto found = values.find(key); found != values.end())
            {
                target = found->second[0] != 0.0f;
            }
        };
        const auto color3 = [&values](std::string_view key, Float3& target) {
            if (const auto found = values.find(key); found != values.end())
            {
                target = {found->second[0], found->second[1], found->second[2]};
            }
        };

        enumeration("alphaMode", desc.alpha_mode, 3);
        number("alphaCutoff", desc.alpha_cutoff);
        flag("doubleSided", desc.double_sided);
        flag("transparentWithZWrite", desc.transparent_with_z_write);
        integer("renderQueueOffsetNumber", desc.render_queue_offset_number);
        if (const auto found = values.find("baseColorFactor"); found != values.end())
        {
            desc.base_color_factor = {found->second[0], found->second[1], found->second[2], found->second[3]};
        }
        color3("shadeColorFactor", desc.shade_color_factor);
        number("shadingShiftFactor", desc.shading_shift_factor);
        number("shadingToonyFactor", desc.shading_toony_factor);
        number("giEqualizationFactor", desc.gi_equalization_factor);
        color3("emissiveFactor", desc.emissive_factor);
        color3("matcapFactor", desc.matcap_factor);
        color3("parametricRimColorFactor", desc.parametric_rim_color_factor);
        number("parametricRimFresnelPowerFactor", desc.parametric_rim_fresnel_power_factor);
        number("parametricRimLiftFactor", desc.parametric_rim_lift_factor);
        number("rimLightingMixFactor", desc.rim_lighting_mix_factor);
        enumeration("outlineWidthMode", desc.outline_width_mode, 3);
        number("outlineWidthFactor", desc.outline_width_factor);
        color3("outlineColorFactor", desc.outline_color_factor);
        number("outlineLightingMixFactor", desc.outline_lighting_mix_factor);
    }

    MToonTextureRef* FindMToonTextureSlot(MToonMaterialDesc& desc, std::string_view key) noexcept
    {
        struct Slot
        {
            std::string_view key;
            MToonTextureRef MToonMaterialDesc::* member;
        };
        static constexpr Slot SLOTS[] = {
            {"baseColorTexture", &MToonMaterialDesc::base_color_texture},
            {"shadeMultiplyTexture", &MToonMaterialDesc::shade_multiply_texture},
            {"shadingShiftTexture", &MToonMaterialDesc::shading_shift_texture},
            {"normalTexture", &MToonMaterialDesc::normal_texture},
            {"emissiveTexture", &MToonMaterialDesc::emissive_texture},
            {"matcapTexture", &MToonMaterialDesc::matcap_texture},
            {"rimMultiplyTexture", &MToonMaterialDesc::rim_multiply_texture},
            {"outlineWidthMultiplyTexture", &MToonMaterialDesc::outline_width_multiply_texture},
            {"uvAnimationMaskTexture", &MToonMaterialDesc::uv_animation_mask_texture},
        };
        for (const Slot& slot : SLOTS)
        {
            if (slot.key == key)
            {
                return &(desc.*slot.member);
            }
        }
        return nullptr;
    }

    std::optional<std::string> ReadVrmTextureGuid(const nlohmann::json& value)
    {
        if (!value.is_object())
        {
            return std::nullopt;
        }
        const auto found = value.find("guid");
        if (found == value.end() || !found->is_string() || found->get_ref<const std::string&>().empty())
        {
            return std::nullopt;
        }
        return found->get<std::string>();
    }

    bool ApplyVrmMaterialPatch(std::vector<MToonMaterialDesc>& materials, std::string_view path,
                               const nlohmann::json& value)
    {
        // 経路は vrmMaterialOverrides/<index>/<key>。
        constexpr std::string_view PREFIX = "vrmMaterialOverrides/";
        if (!path.starts_with(PREFIX))
        {
            return false;
        }
        path.remove_prefix(PREFIX.size());
        const size_t slash = path.find('/');
        if (slash == std::string_view::npos || slash == 0)
        {
            return false;
        }
        size_t index = 0;
        const auto [end, error] = std::from_chars(path.data(), path.data() + slash, index);
        if (error != std::errc{} || end != path.data() + slash || index >= materials.size())
        {
            return false;
        }
        MetaVrmMaterialOverride override_values{.material_index = static_cast<int32_t>(index)};
        std::array<float, 4> numbers{0.0f, 0.0f, 0.0f, 1.0f};
        if (value.is_number())
        {
            numbers[0] = value.get<float>();
        }
        else if (value.is_object())
        {
            for (size_t channel = 0; channel < 4; ++channel)
            {
                const auto found = value.find(std::string(1, "rgba"[channel]));
                if (found != value.end())
                {
                    if (!found->is_number())
                    {
                        return false;
                    }
                    numbers[channel] = found->get<float>();
                }
                else if (channel < 3)
                {
                    return false;
                }
            }
        }
        else
        {
            return false;
        }
        override_values.values.emplace(std::string(path.substr(slash + 1)), numbers);
        ApplyVrmMaterialOverrides(materials[index], override_values);
        return true;
    }
}
