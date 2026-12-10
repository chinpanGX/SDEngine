#include "pch.h"
#include "RenderPipeline/RenderPipelineAsset.h"

#include <algorithm>

#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "Core/Log.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"

namespace SDEngine::RenderPipeline
{
    RenderPipelineAsset::RenderPipelineAsset(Asset::RenderPipelineAssetDesc desc) : desc(std::move(desc))
    {
        // 今は HDR 固定の 32 立方 LUT だけに対応する。違う設定は読み込み時に 1 回だけ警告する。
        if (this->desc.grading_mode != Asset::GradingMode::HighDynamicRange || this->desc.lut_size != 32)
        {
            LogWarning("Grading Mode は HDR、LUT Size は 32 だけに対応している。設定は無視して HDR、32 で動く");
        }
    }

    const Asset::RenderPipelineAssetDesc& RenderPipelineAsset::GetDesc() const
    {
        return this->desc;
    }

    void RenderPipelineAsset::SetDesc(Asset::RenderPipelineAssetDesc value)
    {
        this->desc = std::move(value);
        ++this->revision;
    }

    uint64_t RenderPipelineAsset::GetRevision() const noexcept
    {
        return this->revision;
    }

    bool RenderPipelineAsset::ApplyPatch(std::string_view path, const nlohmann::json& value)
    {
        Asset::RenderPipelineAssetDesc next = this->desc;
        const auto set_bool = [&](bool& target) {
            if (!value.is_boolean())
            {
                return false;
            }
            target = value.get<bool>();
            return true;
        };
        const auto set_int = [&](int32_t& target) {
            if (!value.is_number_integer())
            {
                return false;
            }
            target = value.get<int32_t>();
            return true;
        };
        const auto set_float = [&](float& target) {
            if (!value.is_number())
            {
                return false;
            }
            target = value.get<float>();
            return true;
        };
        bool ok = false;
        if (path == "m_RenderingPath")
        {
            int32_t number = 0;
            ok = set_int(number);
            next.rendering_path = static_cast<Asset::RenderingPath>(number);
        }
        else if (path == "m_DepthPriming")
        {
            ok = set_bool(next.depth_priming);
        }
        else if (path == "m_Hdr")
        {
            ok = set_bool(next.hdr);
        }
        else if (path == "m_HdrOutput")
        {
            int32_t number = 0;
            ok = set_int(number) && number >= 0 && number <= static_cast<int32_t>(Asset::HdrOutput::ScRgb);
            next.hdr_output = static_cast<Asset::HdrOutput>(number);
        }
        else if (path == "m_RenderScale")
        {
            ok = set_float(next.render_scale);
        }
        else if (path == "m_ShadowMaxDistance")
        {
            ok = set_float(next.shadow_max_distance);
        }
        else if (path == "m_ShadowCascadeCount")
        {
            ok = set_int(next.shadow_cascade_count);
        }
        else if (path == "m_ShadowResolution")
        {
            ok = set_int(next.shadow_resolution);
        }
        else if (path == "m_GradingMode")
        {
            int32_t number = 0;
            ok = set_int(number);
            next.grading_mode = static_cast<Asset::GradingMode>(number);
        }
        else if (path == "m_LutSize")
        {
            ok = set_int(next.lut_size);
        }
        else if (path == "m_ToonReceiveSsao")
        {
            ok = set_bool(next.toon_receive_ssao);
        }
        else if (path == "m_ToonReceiveSsr")
        {
            ok = set_bool(next.toon_receive_ssr);
        }
        else if (path == "m_DefaultVolumeProfile")
        {
            if (value.is_null())
            {
                next.default_volume_profile = {};
                ok = true;
            }
            else if (value.is_object() && value.contains("guid") && value["guid"].is_string())
            {
                const auto guid = Guid::Parse(value["guid"].get<std::string>());
                if (guid)
                {
                    next.default_volume_profile = AssetRef{.guid = *guid, .file_id = value.value("fileID", int64_t{0})};
                    ok = true;
                }
            }
        }
        else if (path == "m_RendererFeatures")
        {
            // 要素は {"name": 文字列, "enabled": bool}（D-EDT-41）。名前だけの文字列は有効として読む。
            const auto is_feature = [](const nlohmann::json& item) {
                return item.is_string() || (item.is_object() && item.contains("name") && item["name"].is_string() &&
                                            (!item.contains("enabled") || item["enabled"].is_boolean()));
            };
            if (value.is_array() && std::ranges::all_of(value, is_feature))
            {
                next.renderer_features.clear();
                for (const auto& item : value)
                {
                    if (item.is_string())
                    {
                        next.renderer_features.push_back({.name = item.get<std::string>(), .enabled = true});
                    }
                    else
                    {
                        next.renderer_features.push_back(
                            {.name = item["name"].get<std::string>(), .enabled = item.value("enabled", true)});
                    }
                }
                ok = true;
            }
        }
        else if (path == "upscalerPriority")
        {
            if (value.is_array() &&
                std::ranges::all_of(value, [](const nlohmann::json& item) { return item.is_number_integer(); }))
            {
                next.upscaler_priority.clear();
                for (const auto& item : value)
                {
                    next.upscaler_priority.push_back(item.get<int32_t>());
                }
                ok = true;
            }
        }
        else if (path == "directionalShadowFilter")
        {
            int32_t number = 0;
            ok = set_int(number) && number >= 0 && number <= static_cast<int32_t>(Asset::DirectionalShadowFilter::Pcss);
            next.directional_shadow_filter = static_cast<Asset::DirectionalShadowFilter>(number);
        }
        else if (path == "directionalShadowPcfRadius")
        {
            ok = set_int(next.directional_shadow_pcf_radius) && next.directional_shadow_pcf_radius >= 0 &&
                 next.directional_shadow_pcf_radius <= static_cast<int32_t>(MAX_DIRECTIONAL_PCF_RADIUS);
        }
        else if (path == "diffuseModel")
        {
            int32_t number = 0;
            ok = set_int(number) && number >= 0 && number <= static_cast<int32_t>(Asset::DiffuseModel::Burley);
            next.diffuse_model = static_cast<Asset::DiffuseModel>(number);
        }
        if (ok)
        {
            this->SetDesc(std::move(next));
        }
        return ok;
    }

    UpscaleSettings RenderPipelineAsset::GetUpscaleSettings() const
    {
        UpscaleSettings settings;
        settings.render_scale = this->desc.render_scale;
        settings.priority.clear();
        for (const int32_t value : this->desc.upscaler_priority)
        {
            // 知らない値（後の版で足した方式など）は飛ばす。
            if (value >= 0 && value <= static_cast<int32_t>(UpscalerKind::Xess))
            {
                settings.priority.push_back(static_cast<UpscalerKind>(value));
            }
        }
        return settings;
    }

    ShadowSettings RenderPipelineAsset::GetShadowSettings() const
    {
        ShadowSettings settings;
        settings.max_distance = this->desc.shadow_max_distance > 0.0f ? this->desc.shadow_max_distance : 1.0f;
        settings.cascade_count = static_cast<uint32_t>(
            std::clamp(this->desc.shadow_cascade_count, 1, static_cast<int32_t>(MAX_SHADOW_CASCADES)));
        settings.resolution = static_cast<uint32_t>(std::max(this->desc.shadow_resolution, 1));
        settings.directional_filter = this->desc.directional_shadow_filter == Asset::DirectionalShadowFilter::Pcss
                                          ? DirectionalShadowFilter::Pcss
                                          : DirectionalShadowFilter::Pcf5x5;
        settings.directional_pcf_radius = static_cast<uint32_t>(
            std::clamp(this->desc.directional_shadow_pcf_radius, 0, static_cast<int32_t>(MAX_DIRECTIONAL_PCF_RADIUS)));
        return settings;
    }

    DiffuseModel RenderPipelineAsset::GetDiffuseModel() const noexcept
    {
        return this->desc.diffuse_model == Asset::DiffuseModel::Burley ? DiffuseModel::Burley : DiffuseModel::Lambert;
    }

    std::optional<VolumeProfile> LoadDefaultVolumeProfile(const RenderPipelineAsset& asset,
                                                          const Asset::AssetRegistry& registry,
                                                          const std::filesystem::path& project_directory)
    {
        const auto& reference = asset.GetDesc().default_volume_profile;
        if (reference.guid == Guid{})
        {
            return std::nullopt;
        }
        const auto profile_path = registry.FindPath(Asset::AssetGuid(reference.guid));
        if (!profile_path)
        {
            return std::nullopt;
        }
        auto profile = LoadVolumeProfile(project_directory / *profile_path, &registry);
        if (!profile)
        {
            LogWarning("Default Volume Profile を読めない（無しで動く）");
            return std::nullopt;
        }
        return std::move(*profile);
    }
}
