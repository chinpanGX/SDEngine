#include "pch.h"
#include "EditorLink/NodeTreeService.h"

#include <cctype>

#include "Asset/FbxImporter.h"
#include "Asset/GltfImporter.h"
#include "Asset/Vrm/VrmImporter.h"
#include "Core/Log.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        std::filesystem::path FromUtf8(std::string_view text)
        {
            return std::filesystem::path(std::u8string(text.begin(), text.end()));
        }

        std::string ToLowerExtension(std::string_view path)
        {
            std::string extension = FromUtf8(path).extension().string();
            for (char& character : extension)
            {
                character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
            }
            return extension;
        }

        QueryNodeTreeResult Failure(std::string error)
        {
            QueryNodeTreeResult result;
            result.found = false;
            result.error = std::move(error);
            return result;
        }
    }

    NodeTreeService::NodeTreeService(SendFunction send_, const Asset::AssetRegistry& registry_,
                                     std::filesystem::path project_root_)
        : send(std::move(send_)), registry(registry_), project_root(std::move(project_root_))
    {
    }

    QueryNodeTreeResult NodeTreeService::BuildResult(const Asset::ModelData& model)
    {
        QueryNodeTreeResult result;
        result.found = true;
        for (const Asset::NodeHierarchyEntry& entry : Asset::GetNodeHierarchy(model))
        {
            result.nodes.push_back(
                {{"index", entry.index},
                 {"name", entry.name},
                 {"parent", entry.parent},
                 {"mesh", entry.mesh},
                 {"skin", entry.skin},
                 {"translation", {entry.translation.x, entry.translation.y, entry.translation.z}},
                 {"rotation", {entry.rotation.x, entry.rotation.y, entry.rotation.z, entry.rotation.w}},
                 {"scale", {entry.scale.x, entry.scale.y, entry.scale.z}}});
        }
        for (const Asset::SkinData& skin : model.skins)
        {
            nlohmann::json joints = nlohmann::json::array();
            for (const int32_t joint : skin.joints)
            {
                joints.push_back(joint);
            }
            result.skins.push_back({{"joints", std::move(joints)}});
        }
        for (size_t index = 0; index < model.meshes.size(); ++index)
        {
            const Asset::MeshData& mesh = model.meshes[index];
            nlohmann::json materials = nlohmann::json::array();
            for (const Asset::MeshPrimitive& primitive : mesh.primitives)
            {
                materials.push_back(
                    primitive.material == Asset::NO_MATERIAL ? -1 : static_cast<int64_t>(primitive.material));
            }
            result.meshes.push_back({{"index", index}, {"name", mesh.name}, {"materials", std::move(materials)}});
        }
        for (size_t index = 0; index < model.materials.size(); ++index)
        {
            result.materials.push_back({{"index", index}, {"name", model.materials[index].name}});
        }
        return result;
    }

    QueryNodeTreeResult NodeTreeService::Query(const std::string& guid_text) const
    {
        const auto path = this->registry.FindPath(guid_text);
        if (!path)
        {
            return Failure("GUID の表に無いアセット");
        }
        const std::filesystem::path full_path = this->project_root / FromUtf8(*path);
        const std::u8string utf8 = full_path.generic_u8string();
        const std::string full_utf8(utf8.begin(), utf8.end());
        const std::string extension = ToLowerExtension(*path);
        Result<Asset::ModelData> imported = std::unexpected(E_FAIL);
        if (extension == ".gltf" || extension == ".glb")
        {
            imported = Asset::ImportGltf(full_utf8);
        }
        else if (extension == ".vrm")
        {
            auto vrm = Asset::ImportVrm(full_utf8);
            imported = vrm ? Result<Asset::ModelData>(std::move(vrm->model)) : std::unexpected(vrm.error().code);
        }
        else if (extension == ".fbx")
        {
            imported = Asset::ImportFbx(full_utf8);
        }
        else
        {
            return Failure(std::format("{} はノード構成を持つモデルではない", std::string(*path)));
        }
        if (!imported)
        {
            return Failure(
                std::format("{} を読めない: 0x{:08X}", std::string(*path), static_cast<uint32_t>(imported.error())));
        }
        return BuildResult(*imported);
    }

    bool NodeTreeService::HandleMessage(const Envelope& envelope)
    {
        if (envelope.kind != MessageKind::Query || envelope.type != QueryNodeTree::TYPE_NAME)
        {
            return false;
        }
        QueryNodeTreeResult result;
        if (const auto message = ReadMessage<QueryNodeTree>(envelope))
        {
            result = this->Query(message->guid);
            if (!result.found)
            {
                LogWarning(std::format("[EditorLink] QueryNodeTree に答えられない: {}", result.error));
            }
        }
        else
        {
            result = Failure("QueryNodeTree の本文を読めない");
        }
        Envelope response = MakeEnvelope(result);
        response.corr = envelope.corr;
        response.ok = true;
        if (this->send)
        {
            this->send(response);
        }
        return true;
    }
}
