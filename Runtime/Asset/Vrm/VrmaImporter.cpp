#include "pch.h"

#include "Asset/Vrm/VrmaImporter.h"

#include "Asset/GltfInternal.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view VRMA_EXTENSION = "VRMC_vrm_animation";

        std::unexpected<VrmaImportError> Fail(HRESULT code, std::string reason)
        {
            LogError(std::format("VRMA を読めない: {}", reason));
            return std::unexpected(VrmaImportError{code, std::move(reason)});
        }

        std::unexpected<VrmaImportError> BadFormat(std::string reason)
        {
            return Fail(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT), std::move(reason));
        }

        // humanoid.humanBones を、ノードの番号からボーン名への対応にする。
        Result<std::unordered_map<uint32_t, std::string>, VrmaImportError> ReadHumanoidNodes(const nlohmann::json& root,
                                                                                             size_t node_count)
        {
            const auto extensions = root.find("extensions");
            const auto found =
                extensions != root.end() && extensions->is_object() ? extensions->find(VRMA_EXTENSION) : root.end();
            if (extensions == root.end() || !extensions->is_object() || found == extensions->end() ||
                !found->is_object())
            {
                return BadFormat("VRMC_vrm_animation の拡張が無い（.vrma ではない）");
            }
            const auto humanoid = found->find("humanoid");
            if (humanoid == found->end() || !humanoid->is_object() || !humanoid->contains("humanBones") ||
                !(*humanoid)["humanBones"].is_object())
            {
                return BadFormat("VRMC_vrm_animation.humanoid.humanBones がオブジェクトではない");
            }
            std::unordered_map<uint32_t, std::string> nodes;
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
                nodes.emplace(static_cast<uint32_t>(index), name);
            }
            return nodes;
        }

        const char* InterpolationName(cgltf_interpolation_type type)
        {
            switch (type)
            {
            case cgltf_interpolation_type_linear:
                return "LINEAR";
            case cgltf_interpolation_type_step:
                return "STEP";
            case cgltf_interpolation_type_cubic_spline:
                return "CUBICSPLINE";
            default:
                return "不明";
            }
        }

        BoneTrack& FindOrAddTrack(AnimationClip& clip, const std::string& bone, const cgltf_node& node)
        {
            for (BoneTrack& track : clip.tracks)
            {
                if (track.bone == bone)
                {
                    return track;
                }
            }
            BoneTrack& track = clip.tracks.emplace_back();
            track.bone = bone;
            // 右手系から左手系へ（D-CNV-01）。ノードの読み込み（ReadNode）と同じ変換。
            if (node.has_rotation)
            {
                track.rest_rotation = {-node.rotation[0], -node.rotation[1], node.rotation[2], node.rotation[3]};
            }
            if (node.has_translation)
            {
                track.rest_translation = {node.translation[0], node.translation[1], -node.translation[2]};
            }
            return track;
        }

        Result<AnimationClip, VrmaImportError> ReadVrma(const cgltf_data& data)
        {
            if (data.json == nullptr)
            {
                return BadFormat("glTF の JSON を取れない");
            }
            const nlohmann::json root = nlohmann::json::parse(data.json, data.json + data.json_size);
            auto humanoid_nodes = ReadHumanoidNodes(root, data.nodes_count);
            if (!humanoid_nodes)
            {
                return std::unexpected(std::move(humanoid_nodes.error()));
            }
            if (data.animations_count == 0)
            {
                return BadFormat("animations が無い");
            }

            AnimationClip clip;
            const cgltf_animation& animation = data.animations[0];
            for (cgltf_size i = 0; i < animation.channels_count; ++i)
            {
                const cgltf_animation_channel& channel = animation.channels[i];
                if (channel.target_node == nullptr || channel.sampler == nullptr)
                {
                    continue;
                }
                const bool is_rotation = channel.target_path == cgltf_animation_path_type_rotation;
                const bool is_translation = channel.target_path == cgltf_animation_path_type_translation;
                const auto node_index = static_cast<uint32_t>(channel.target_node - data.nodes);
                const auto bone = humanoid_nodes->find(node_index);
                // Humanoid のボーンではないノードと、回転と移動以外のチャンネル（scale、weights）は読まない。
                if (bone == humanoid_nodes->end() || (!is_rotation && !is_translation))
                {
                    continue;
                }
                const cgltf_animation_sampler& sampler = *channel.sampler;
                if (sampler.interpolation != cgltf_interpolation_type_linear)
                {
                    return BadFormat(std::format("{} のチャンネルの補間 {} は読まない（LINEAR だけ。Q-ANIM-02）",
                                                 bone->second, InterpolationName(sampler.interpolation)));
                }
                if (sampler.input == nullptr || sampler.output == nullptr ||
                    sampler.input->count != sampler.output->count)
                {
                    return BadFormat(std::format("{} のチャンネルの入力と出力のキーの数が合わない", bone->second));
                }
                const size_t count = sampler.input->count;
                const size_t components = is_rotation ? 4 : 3;
                std::vector<float> times(count);
                std::vector<float> values(count * components);
                if (count > 0 && (!cgltf_accessor_unpack_floats(sampler.input, times.data(), times.size()) ||
                                  !cgltf_accessor_unpack_floats(sampler.output, values.data(), values.size())))
                {
                    return BadFormat(std::format("{} のチャンネルのキーを読めない", bone->second));
                }

                BoneTrack& track = FindOrAddTrack(clip, bone->second, *channel.target_node);
                if (is_rotation)
                {
                    track.rotation_keys.reserve(count);
                    for (size_t key = 0; key < count; ++key)
                    {
                        const float* v = &values[key * 4];
                        track.rotation_keys.push_back({times[key], {-v[0], -v[1], v[2], v[3]}});
                    }
                }
                else
                {
                    track.translation_keys.reserve(count);
                    for (size_t key = 0; key < count; ++key)
                    {
                        const float* v = &values[key * 3];
                        track.translation_keys.push_back({times[key], {v[0], v[1], -v[2]}});
                    }
                }
            }
            return clip;
        }

        // nlohmann/json の例外は、ここで失敗に変える（D-ENG-24）。
        Result<AnimationClip, VrmaImportError> ReadVrmaCatching(const cgltf_data& data)
        {
            try
            {
                return ReadVrma(data);
            }
            catch (const nlohmann::json::exception& exception)
            {
                return BadFormat(std::format("JSON の形が違う: {}", exception.what()));
            }
        }
    }

    Result<AnimationClip, VrmaImportError> ImportVrma(std::string_view path)
    {
        Result<ParsedGltf> parsed = ParseGltfFile(path);
        if (!parsed)
        {
            return std::unexpected(VrmaImportError{parsed.error(), std::format("glTF として読めない: {}", path)});
        }
        return ReadVrmaCatching(parsed->Get());
    }

    Result<AnimationClip, VrmaImportError> ImportVrmaFromMemory(std::span<const std::byte> bytes)
    {
        Result<ParsedGltf> parsed = ParseGltfMemory(bytes);
        if (!parsed)
        {
            return std::unexpected(VrmaImportError{parsed.error(), "glTF として読めない"});
        }
        return ReadVrmaCatching(parsed->Get());
    }
}
