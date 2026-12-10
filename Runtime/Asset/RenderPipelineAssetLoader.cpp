#include "pch.h"
#include "Asset/RenderPipelineAssetLoader.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <format>
#include <sstream>
#include <vector>

#include "Core/Log.h"

#include <ryml_std.hpp>

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view DOCUMENT_HEADER = "--- !u!114 &11400000";
        constexpr std::string_view TOP_KEY = "MonoBehaviour";

        std::string_view ToView(c4::csubstr text)
        {
            return std::string_view(text.data(), text.size());
        }

        c4::csubstr ToSubstr(std::string_view text)
        {
            return c4::csubstr(text.data(), text.size());
        }

        std::unexpected<RenderPipelineAssetError> Fail(std::string message)
        {
            return std::unexpected(RenderPipelineAssetError{.message = std::move(message)});
        }

        std::optional<float> ParseFloat(std::string_view text)
        {
            float value = 0.0f;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        std::optional<int64_t> ParseInteger(std::string_view text)
        {
            int64_t value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        std::optional<std::string_view> GetScalar(c4::yml::ConstNodeRef map, std::string_view key)
        {
            if (!map.is_map() || !map.has_child(ToSubstr(key)))
            {
                return std::nullopt;
            }
            const c4::yml::ConstNodeRef child = map[ToSubstr(key)];
            if (!child.has_val())
            {
                return std::nullopt;
            }
            return ToView(child.val());
        }

        float ReadFloat(c4::yml::ConstNodeRef map, std::string_view key, float fallback)
        {
            const auto text = GetScalar(map, key);
            return text ? ParseFloat(*text).value_or(fallback) : fallback;
        }

        int32_t ReadInt(c4::yml::ConstNodeRef map, std::string_view key, int32_t fallback)
        {
            const auto text = GetScalar(map, key);
            const auto value = text ? ParseInteger(*text) : std::nullopt;
            return value ? static_cast<int32_t>(*value) : fallback;
        }

        // bool は 0 / 1。
        bool ReadBool(c4::yml::ConstNodeRef map, std::string_view key, bool fallback)
        {
            const auto text = GetScalar(map, key);
            const auto value = text ? ParseInteger(*text) : std::nullopt;
            return value ? *value != 0 : fallback;
        }

        // guid の無い参照は無参照にする。
        AssetRef ReadAssetRef(c4::yml::ConstNodeRef map, std::string_view key)
        {
            if (!map.has_child(ToSubstr(key)) || !map[ToSubstr(key)].is_map())
            {
                return {};
            }
            const c4::yml::ConstNodeRef node = map[ToSubstr(key)];
            const auto file_id_text = GetScalar(node, "fileID");
            const auto guid_text = GetScalar(node, "guid");
            const auto file_id = file_id_text ? ParseInteger(*file_id_text) : std::nullopt;
            const auto guid = guid_text ? Guid::Parse(*guid_text) : std::nullopt;
            if (!file_id || !guid)
            {
                return {};
            }
            return AssetRef{.guid = *guid, .file_id = *file_id};
        }

        RenderPipelineAssetDesc Parse(c4::yml::ConstNodeRef object)
        {
            RenderPipelineAssetDesc desc;
            desc.rendering_path = static_cast<RenderingPath>(
                ReadInt(object, "m_RenderingPath", static_cast<int32_t>(desc.rendering_path)));
            desc.depth_priming = ReadBool(object, "m_DepthPriming", desc.depth_priming);
            desc.hdr = ReadBool(object, "m_Hdr", desc.hdr);
            desc.hdr_output =
                static_cast<HdrOutput>(ReadInt(object, "m_HdrOutput", static_cast<int32_t>(desc.hdr_output)));
            desc.render_scale = ReadFloat(object, "m_RenderScale", desc.render_scale);
            desc.shadow_max_distance = ReadFloat(object, "m_ShadowMaxDistance", desc.shadow_max_distance);
            desc.shadow_cascade_count = ReadInt(object, "m_ShadowCascadeCount", desc.shadow_cascade_count);
            desc.shadow_resolution = ReadInt(object, "m_ShadowResolution", desc.shadow_resolution);
            // FR-RND-09。知らない値は既定（PCF 5x5、Lambert）にする。
            const int32_t shadow_filter = ReadInt(object, "directionalShadowFilter", 0);
            desc.directional_shadow_filter = shadow_filter == static_cast<int32_t>(DirectionalShadowFilter::Pcss)
                                                 ? DirectionalShadowFilter::Pcss
                                                 : DirectionalShadowFilter::Pcf5x5;
            desc.directional_shadow_pcf_radius =
                ReadInt(object, "directionalShadowPcfRadius", desc.directional_shadow_pcf_radius);
            const int32_t diffuse_model = ReadInt(object, "diffuseModel", 0);
            desc.diffuse_model = diffuse_model == static_cast<int32_t>(DiffuseModel::Burley) ? DiffuseModel::Burley
                                                                                             : DiffuseModel::Lambert;
            desc.grading_mode =
                static_cast<GradingMode>(ReadInt(object, "m_GradingMode", static_cast<int32_t>(desc.grading_mode)));
            desc.lut_size = ReadInt(object, "m_LutSize", desc.lut_size);
            desc.default_volume_profile = ReadAssetRef(object, "m_DefaultVolumeProfile");
            desc.toon_receive_ssao = ReadBool(object, "m_ToonReceiveSsao", desc.toon_receive_ssao);
            desc.toon_receive_ssr = ReadBool(object, "m_ToonReceiveSsr", desc.toon_receive_ssr);
            if (object.has_child("m_RendererFeatures") && object["m_RendererFeatures"].is_seq())
            {
                for (const c4::yml::ConstNodeRef item : object["m_RendererFeatures"].children())
                {
                    // 要素は { name, enabled } の map（D-EDT-41）。名前だけの古い形は有効として読む。
                    if (item.is_map())
                    {
                        const auto name = GetScalar(item, "name");
                        if (name)
                        {
                            desc.renderer_features.push_back(
                                {.name = std::string(*name), .enabled = ReadBool(item, "enabled", true)});
                        }
                    }
                    else if (item.has_val())
                    {
                        desc.renderer_features.push_back({.name = std::string(ToView(item.val())), .enabled = true});
                    }
                }
            }
            // Upscaler Priority（FR-RND-08）。整数でない要素は飛ばす。
            if (object.has_child("upscalerPriority") && object["upscalerPriority"].is_seq())
            {
                desc.upscaler_priority.clear();
                for (const c4::yml::ConstNodeRef item : object["upscalerPriority"].children())
                {
                    const auto value = item.has_val() ? ParseInteger(ToView(item.val())) : std::nullopt;
                    if (value)
                    {
                        desc.upscaler_priority.push_back(static_cast<int32_t>(*value));
                    }
                }
            }
            return desc;
        }

        // ヘッダ行（%YAML、%TAG）と区切りの行を除いた、主のオブジェクトの本体を取り出す。
        Result<std::string, RenderPipelineAssetError> ExtractBody(std::string_view text)
        {
            std::string body;
            bool found_document = false;
            while (!text.empty())
            {
                const auto end = text.find('\n');
                std::string_view line = text.substr(0, end);
                text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
                if (line.ends_with('\r'))
                {
                    line.remove_suffix(1);
                }
                if (line.starts_with("---"))
                {
                    if (found_document)
                    {
                        break;
                    }
                    if (line != DOCUMENT_HEADER)
                    {
                        return Fail("主のオブジェクトの区切りが --- !u!114 &11400000 でない");
                    }
                    found_document = true;
                    continue;
                }
                if (found_document)
                {
                    body += line;
                    body += '\n';
                }
            }
            if (!found_document)
            {
                return Fail("--- !u!114 &11400000 のドキュメントが無い");
            }
            return body;
        }
    }

    Result<RenderPipelineAssetDesc, RenderPipelineAssetError> LoadRenderPipelineAsset(std::string_view yaml)
    {
        const auto body = ExtractBody(yaml);
        if (!body)
        {
            return std::unexpected(body.error());
        }
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える。
        try
        {
            const c4::yml::Tree tree = c4::yml::parse_in_arena(ToSubstr(*body));
            const c4::yml::ConstNodeRef root = tree.rootref();
            if (!root.is_map() || !root.has_child(ToSubstr(TOP_KEY)) || !root[ToSubstr(TOP_KEY)].is_map())
            {
                return Fail("最上位の鍵が MonoBehaviour でない");
            }
            return Parse(root[ToSubstr(TOP_KEY)]);
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail(".renderpipeline が YAML として読めない");
        }
    }

    Result<RenderPipelineAssetDesc, RenderPipelineAssetError> LoadRenderPipelineAssetFile(
        const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail("ファイルを開けない");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadRenderPipelineAsset(buffer.str());
    }

    std::optional<std::filesystem::path> SelectRenderPipelineAssetFile(const std::filesystem::path& directory)
    {
        std::error_code error;
        std::vector<std::filesystem::path> found;
        for (const auto& entry : std::filesystem::directory_iterator(directory, error))
        {
            if (entry.is_regular_file(error) && entry.path().extension() == ".renderpipeline")
            {
                found.push_back(entry.path());
            }
        }
        if (found.empty())
        {
            return std::nullopt;
        }
        // 大文字小文字を無視した序数順（ロケールに依らない）。
        const auto lower = [](const std::filesystem::path& path) {
            std::string name = path.filename().string();
            std::ranges::transform(name, name.begin(),
                                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return name;
        };
        std::ranges::sort(found, [&](const auto& left, const auto& right) { return lower(left) < lower(right); });
        if (found.size() > 1)
        {
            LogWarning("RenderPipelineAsset",
                       std::format("{} に .renderpipeline が {} 個ある。先頭の {} を使う", directory.generic_string(),
                                   found.size(), found.front().filename().generic_string()));
        }
        return found.front();
    }
}
