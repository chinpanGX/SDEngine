#include "pch.h"

#include "Asset/Vrm/VrmImporter.h"

#include <fstream>
#include <optional>

#include "Asset/GltfInternal.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Core/TerminateHandler.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view VRM_EXTENSION = "VRMC_vrm";
        constexpr std::string_view MTOON_EXTENSION = "VRMC_materials_mtoon";
        constexpr std::string_view CONSTRAINT_EXTENSION = "VRMC_node_constraint";

        std::unexpected<VrmImportError> Fail(HRESULT code, std::string reason)
        {
            LogError(std::format("VRM を読めない: {}", reason));
            return std::unexpected(VrmImportError{code, std::move(reason)});
        }

        std::unexpected<VrmImportError> BadFormat(std::string reason)
        {
            return Fail(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT), std::move(reason));
        }

        // 読み飛ばす拡張（spring bone、表情）の名前を、1 つずつログに書く。
        void LogSkippedExtensions(const nlohmann::json& root, const nlohmann::json& vrm)
        {
            const auto used = root.find("extensionsUsed");
            if (used != root.end() && used->is_array())
            {
                for (const nlohmann::json& name : *used)
                {
                    if (name.is_string())
                    {
                        const std::string text = name.get<std::string>();
                        if (text.starts_with("VRMC_") && text != VRM_EXTENSION && text != MTOON_EXTENSION &&
                            text != CONSTRAINT_EXTENSION)
                        {
                            LogInfo(std::format("VRM の拡張 {} は読み飛ばす", text));
                        }
                    }
                }
            }
            if (vrm.contains("expressions"))
            {
                LogInfo("VRM の表情（VRMC_vrm.expressions）は読み飛ばす");
            }
        }

        // glTF の texture の添字から、image の添字（ModelData::textures）への表。
        std::vector<int32_t> MapTexturesToImages(const cgltf_data& data)
        {
            std::vector<int32_t> images(data.textures_count, -1);
            for (cgltf_size i = 0; i < data.textures_count; ++i)
            {
                if (data.textures[i].image != nullptr)
                {
                    images[i] = static_cast<int32_t>(data.textures[i].image - data.images);
                }
            }
            return images;
        }

        Result<std::vector<HumanoidBone>, VrmImportError> ReadHumanoidBones(const nlohmann::json& vrm,
                                                                            uint32_t node_count)
        {
            const auto humanoid = vrm.find("humanoid");
            if (humanoid == vrm.end() || !humanoid->is_object() || !humanoid->contains("humanBones") ||
                !(*humanoid)["humanBones"].is_object())
            {
                return BadFormat("VRMC_vrm.humanoid.humanBones が無い");
            }
            std::vector<HumanoidBone> bones;
            for (const auto& [name, bone] : (*humanoid)["humanBones"].items())
            {
                const auto node = bone.is_object() ? bone.find("node") : bone.end();
                if (!bone.is_object() || node == bone.end() || !node->is_number_integer())
                {
                    return BadFormat(std::format("humanBones.{} の node が整数ではない", name));
                }
                const int64_t index = node->get<int64_t>();
                if (index < 0 || index >= static_cast<int64_t>(node_count))
                {
                    return BadFormat(std::format("humanBones.{} の node {} が nodes の範囲の外", name, index));
                }
                bones.push_back({name, static_cast<uint32_t>(index)});
            }
            return bones;
        }

        Result<VrmModel, VrmImportError> ReadVrm(const cgltf_data& data, const std::filesystem::path& directory,
                                                 std::string_view source_name)
        {
            if (data.json == nullptr)
            {
                return BadFormat("glTF の JSON を取れない");
            }
            const nlohmann::json root = nlohmann::json::parse(data.json, data.json + data.json_size);

            const auto extensions = root.find("extensions");
            const auto vrm_found =
                extensions != root.end() && extensions->is_object() ? extensions->find(VRM_EXTENSION) : root.end();
            if (extensions == root.end() || !extensions->is_object() || vrm_found == extensions->end())
            {
                if (extensions != root.end() && extensions->is_object() && extensions->contains("VRM"))
                {
                    return Fail(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED), "VRM 0.x は読まない");
                }
                return BadFormat("VRMC_vrm の拡張が無い（VRM 1.0 ではない）");
            }
            const nlohmann::json& vrm = *vrm_found;
            if (!vrm.is_object())
            {
                return BadFormat("VRMC_vrm がオブジェクトではない");
            }

            VrmModel result;
            const auto spec_version = vrm.find("specVersion");
            if (spec_version == vrm.end() || !spec_version->is_string())
            {
                return BadFormat("VRMC_vrm.specVersion が文字列ではない");
            }
            result.spec_version = spec_version->get<std::string>();
            if (result.spec_version != "1.0")
            {
                return Fail(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED),
                            std::format("VRMC_vrm.specVersion {} は読まない（1.0 だけ）", result.spec_version));
            }

            auto bones = ReadHumanoidBones(vrm, static_cast<uint32_t>(data.nodes_count));
            if (!bones)
            {
                return std::unexpected(std::move(bones.error()));
            }
            result.humanoid_bones = std::move(*bones);

            const std::vector<int32_t> texture_images = MapTexturesToImages(data);
            const auto materials = root.find("materials");
            if (materials != root.end() && materials->is_array())
            {
                result.materials.reserve(materials->size());
                for (const nlohmann::json& material : *materials)
                {
                    auto desc = ReadMToonMaterial(material, texture_images);
                    if (!desc)
                    {
                        return BadFormat(std::move(desc.error()));
                    }
                    result.materials.push_back(std::move(*desc));
                }
            }

            LogSkippedExtensions(root, vrm);
            result.model = BuildModelData(data, directory, source_name);
            std::vector<int32_t> parents;
            parents.reserve(result.model.nodes.size());
            for (const NodeData& node : result.model.nodes)
            {
                parents.push_back(node.parent);
            }
            result.node_constraints = ReadNodeConstraints(root, parents);
            return result;
        }

        // 読めないときは空を返す。失敗の理由は、あとで cgltf が同じファイルを読むときにログに書く。
        std::vector<std::byte> ReadFileBytes(const std::filesystem::path& file)
        {
            std::ifstream stream(file, std::ios::binary | std::ios::ate);
            const std::streamsize length = stream.good() ? static_cast<std::streamsize>(stream.tellg()) : 0;
            std::vector<std::byte> bytes(length > 0 ? static_cast<size_t>(length) : 0);
            if (!bytes.empty() && !stream.seekg(0).read(reinterpret_cast<char*>(bytes.data()), length))
            {
                bytes.clear();
            }
            return bytes;
        }

        // 例外は、ここで失敗に変える（bad_alloc は捕まえず、プロセスを終える）。
        Result<VrmModel, VrmImportError> ReadVrmCatching(const cgltf_data& data, const std::filesystem::path& directory,
                                                         std::string_view source_name)
        {
            try
            {
                return ReadVrm(data, directory, source_name);
            }
            catch (const nlohmann::json::exception& exception)
            {
                return BadFormat(std::format("JSON の形が違う: {}", exception.what()));
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                const std::string reason = DescribeException(std::current_exception());
                LogError(std::format("VRM を読むときに例外が出た: {}", reason));
                return BadFormat(std::format("例外が出た: {}", reason));
            }
        }
    }

    Result<VrmModel, VrmImportError> ImportVrm(std::string_view path)
    {
        const std::filesystem::path file(ToWide(path));
        // cgltf は渡したバイト列を指し続けるので、cleaned は parsed より長く生かす。
        const std::optional<std::vector<std::byte>> cleaned = RemoveNonObjectConstraintExtensions(ReadFileBytes(file));
        Result<ParsedGltf> parsed = cleaned ? ParseGltfMemory(*cleaned) : ParseGltfFile(path);
        if (!parsed)
        {
            return std::unexpected(VrmImportError{parsed.error(), std::format("glTF として読めない: {}", path)});
        }
        return ReadVrmCatching(parsed->Get(), file.parent_path(), path);
    }

    Result<VrmModel, VrmImportError> ImportVrmFromMemory(std::span<const std::byte> bytes)
    {
        // cgltf は渡したバイト列を指し続けるので、cleaned は parsed より長く生かす。
        const std::optional<std::vector<std::byte>> cleaned = RemoveNonObjectConstraintExtensions(bytes);
        Result<ParsedGltf> parsed = ParseGltfMemory(cleaned ? std::span<const std::byte>(*cleaned) : bytes);
        if (!parsed)
        {
            return std::unexpected(VrmImportError{parsed.error(), "glTF として読めない"});
        }
        return ReadVrmCatching(parsed->Get(), std::filesystem::path(), "（メモリ上）");
    }
}
