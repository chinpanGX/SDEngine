#include "pch.h"
#include "Asset/MetaFile.h"

#include <cctype>
#include <charconv>

#include <ryml_std.hpp>

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view FILE_FORMAT_VERSION_KEY = "fileFormatVersion";
        constexpr std::string_view GUID_KEY = "guid";
        constexpr std::string_view MAIN_OBJECT_FILE_ID_KEY = "mainObjectFileID";
        constexpr std::string_view SUB_ASSETS_KEY = "subAssets";
        constexpr std::string_view VRM_MATERIAL_OVERRIDES_KEY = "vrmMaterialOverrides";

        // 小文字にして比べる。C# 側の表（OrdinalIgnoreCase）と合わせる。
        // .cpp、.h、.asmdef はスクリプトのファイル。シーンが、型を宣言する .h を GUID で指す。
        // .ttf と .otf はフォント。何本も入った .ttc は載せない。
        // .wav、.ogg、.mp3、.flac は音。.mixer は Audio Mixer。
        constexpr std::array<std::string_view, 25> META_EXTENSIONS = {
            ".scene",      ".volumeprofile",
            ".mat",        ".renderpipeline",
            ".png",        ".dds",
            ".gltf",       ".glb",
            ".fbx",        ".vrm",
            ".vrma",       ".cpp",
            ".h",          ".asmdef",
            ".prefab",     ".ttf",
            ".otf",        ".wav",
            ".ogg",        ".mp3",
            ".flac",       ".physicmaterial",
            ".controller", ".mixer",
            ".mask",
        };

        std::string_view ToView(c4::csubstr text)
        {
            return std::string_view(text.data(), text.size());
        }

        c4::csubstr ToSubstr(std::string_view text)
        {
            return c4::csubstr(text.data(), text.size());
        }

        template <typename T> std::optional<T> ParseInteger(std::string_view text)
        {
            T value{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        std::optional<float> ParseFloat(std::string_view text)
        {
            float value{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        std::unexpected<MetaFileError> Fail(std::string message)
        {
            return std::unexpected(MetaFileError{.message = std::move(message)});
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

        // vrmMaterialOverrides の要素 1 つ。materialIndex と values の形が違えば、その理由を返す。
        std::expected<MetaVrmMaterialOverride, std::string> ParseVrmOverride(c4::yml::ConstNodeRef item)
        {
            const auto index_text = GetScalar(item, "materialIndex");
            const auto index = index_text ? ParseInteger<int32_t>(*index_text) : std::nullopt;
            if (!index || !item.has_child("values") || !item["values"].is_map())
            {
                return std::unexpected(
                    std::string("vrmMaterialOverrides の要素に materialIndex と values が揃っていない"));
            }
            MetaVrmMaterialOverride result{.material_index = *index};
            for (const c4::yml::ConstNodeRef entry : item["values"].children())
            {
                const std::string key(ToView(entry.key()));
                std::array<float, 4> value = {0, 0, 0, 1};
                if (entry.has_val())
                {
                    const auto number = ParseFloat(ToView(entry.val()));
                    if (!number)
                    {
                        return std::unexpected("vrmMaterialOverrides の " + key + " が数値でない");
                    }
                    value[0] = *number;
                }
                else if (entry.is_map() && (entry.has_child("guid") || entry.has_child("fileID")))
                {
                    // テクスチャの参照 {fileID: 0, guid, type: 3}。
                    const auto guid = GetScalar(entry, "guid");
                    if (!guid || guid->empty())
                    {
                        return std::unexpected("vrmMaterialOverrides の " + key + " の guid が読めない");
                    }
                    result.texture_guids[key] = std::string(*guid);
                    continue;
                }
                else if (entry.is_map())
                {
                    constexpr std::array<std::string_view, 4> COMPONENTS = {"r", "g", "b", "a"};
                    for (size_t i = 0; i < COMPONENTS.size(); ++i)
                    {
                        if (const auto text = GetScalar(entry, COMPONENTS[i]))
                        {
                            const auto number = ParseFloat(*text);
                            if (!number)
                            {
                                return std::unexpected("vrmMaterialOverrides の " + key + " が数値でない");
                            }
                            value[i] = *number;
                        }
                    }
                }
                else
                {
                    return std::unexpected("vrmMaterialOverrides の " + key + " の形が違う");
                }
                result.values[key] = value;
            }
            return result;
        }

        Result<MetaFileData, MetaFileError> Parse(std::string_view text)
        {
            const ryml::Tree tree = ryml::parse_in_arena(ToSubstr(text));
            const ryml::ConstNodeRef root = tree.rootref();
            if (!root.is_map())
            {
                return Fail(".meta の最上位がマップでない");
            }

            MetaFileData data;
            const auto version_text = GetScalar(root, FILE_FORMAT_VERSION_KEY);
            const auto version = version_text ? ParseInteger<int32_t>(*version_text) : std::nullopt;
            if (!version)
            {
                return Fail("fileFormatVersion が無い、または整数でない");
            }
            data.file_format_version = *version;

            const auto guid_text = GetScalar(root, GUID_KEY);
            const auto guid = guid_text ? AssetGuid::Parse(*guid_text) : std::nullopt;
            if (!guid)
            {
                return Fail("guid が無い、または 32 桁の小文字の 16 進数でない");
            }
            data.guid = *guid;

            for (const ryml::ConstNodeRef child : root.children())
            {
                if (!child.is_map() || !child.has_key())
                {
                    continue;
                }
                data.importer = std::string(ToView(child.key()));
                if (const auto main_id = GetScalar(child, MAIN_OBJECT_FILE_ID_KEY))
                {
                    data.main_object_file_id = ParseInteger<int64_t>(*main_id);
                }
                if (child.has_child(ToSubstr(SUB_ASSETS_KEY)) && child[ToSubstr(SUB_ASSETS_KEY)].is_seq())
                {
                    for (const ryml::ConstNodeRef item : child[ToSubstr(SUB_ASSETS_KEY)].children())
                    {
                        const auto type = GetScalar(item, "type");
                        const auto name = GetScalar(item, "name");
                        const auto file_id_text = GetScalar(item, "fileID");
                        const auto file_id = file_id_text ? ParseInteger<int64_t>(*file_id_text) : std::nullopt;
                        if (!type || !name || !file_id)
                        {
                            return Fail("subAssets の要素に type、name、fileID が揃っていない");
                        }
                        data.sub_assets.push_back(
                            MetaSubAsset{.type = std::string(*type), .name = std::string(*name), .file_id = *file_id});
                    }
                }
                if (child.has_child(ToSubstr(VRM_MATERIAL_OVERRIDES_KEY)) &&
                    child[ToSubstr(VRM_MATERIAL_OVERRIDES_KEY)].is_seq())
                {
                    for (const ryml::ConstNodeRef item : child[ToSubstr(VRM_MATERIAL_OVERRIDES_KEY)].children())
                    {
                        if (auto parsed = ParseVrmOverride(item); parsed)
                        {
                            data.vrm_material_overrides.push_back(std::move(*parsed));
                        }
                        else
                        {
                            return Fail(std::move(parsed.error()));
                        }
                    }
                }
                break;
            }
            return data;
        }
    }

    Result<MetaFileData, MetaFileError> ReadMetaFile(std::string_view text)
    {
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える。
        try
        {
            return Parse(text);
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail(".meta が YAML として読めない");
        }
    }

    bool HasMeta(std::string_view path) noexcept
    {
        const size_t dot = path.rfind('.');
        if (dot == std::string_view::npos || path.find('/', dot) != std::string_view::npos)
        {
            return false;
        }
        const std::string_view extension = path.substr(dot);
        return std::ranges::any_of(META_EXTENSIONS, [extension](std::string_view candidate) {
            return std::ranges::equal(extension, candidate, [](char left, char right) {
                return std::tolower(static_cast<unsigned char>(left)) == right;
            });
        });
    }
}
