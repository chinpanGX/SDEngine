#include "pch.h"
#include "Scene/SceneLoader.h"

#include "Asset/ComponentYaml.h"
#include "Core/Hash64.h"
#include "Core/Log.h"
#include "Core/Reflection/ClassId.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Core/TerminateHandler.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/RenderSettings.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view ENTITY_INFO_TYPE = "EntityInfo";
        constexpr std::string_view TRANSFORM_TYPE = "Transform";

        // RenderSettings のドキュメントの項目（`m_Sun: {fileID: N}` など。1 行 1 項目）を読む。
        // 項目が無ければ既定値のまま。値が読めなければ空。
        std::optional<RenderSettings> ParseRenderSettings(std::string_view fields)
        {
            RenderSettings settings;
            while (!fields.empty())
            {
                const auto end = fields.find('\n');
                const std::string_view line = fields.substr(0, end);
                fields = end == std::string_view::npos ? std::string_view() : fields.substr(end + 1);
                const auto colon = line.find(": ");
                if (colon == std::string_view::npos)
                {
                    continue;
                }
                const std::string_view key = line.substr(0, colon);
                std::string_view value = line.substr(colon + 2);
                if (key == "m_Sun")
                {
                    constexpr std::string_view PREFIX = "{fileID: ";
                    if (!value.starts_with(PREFIX) || !value.ends_with('}'))
                    {
                        return std::nullopt;
                    }
                    value = value.substr(PREFIX.size(), value.size() - PREFIX.size() - 1);
                    const auto [pointer, error] =
                        std::from_chars(value.data(), value.data() + value.size(), settings.sun_file_id);
                    if (error != std::errc{} || pointer != value.data() + value.size())
                    {
                        return std::nullopt;
                    }
                }
                else if (key == "m_AmbientIntensity" || key == "m_ReflectionIntensity")
                {
                    float& target =
                        key == "m_AmbientIntensity" ? settings.ambient_intensity : settings.reflection_intensity;
                    const auto [pointer, error] = std::from_chars(value.data(), value.data() + value.size(), target);
                    if (error != std::errc{} || pointer != value.data() + value.size() || !std::isfinite(target))
                    {
                        return std::nullopt;
                    }
                }
            }
            return settings;
        }

        std::unexpected<SceneLoadError> Fail(uint32_t line, const Guid* entity, std::string message)
        {
            return std::unexpected(SceneLoadError{.line = line,
                                                  .entity = entity != nullptr ? entity->ToString() : std::string(),
                                                  .message = std::move(message)});
        }

        std::string DescribeFieldError(FieldError error)
        {
            return error == FieldError::UnknownField ? "型情報に無い項目がある" : "項目の値が型に合わない";
        }

        const std::vector<int64_t>& ChildrenOf(const Asset::SceneDocumentData& document)
        {
            static const std::vector<int64_t> NO_CHILDREN;
            return document.children ? *document.children : NO_CHILDREN;
        }

        // このランタイムに登録の無い型は、nullptr。
        const ComponentTypeInfo* FindTypeForDocument(const Asset::SceneDocumentData& document)
        {
            if (document.class_id == static_cast<int32_t>(ClassId::Transform))
            {
                return &TypeRegistry::Get().FindComponent(TRANSFORM_TYPE)->get();
            }
            if (document.class_id == static_cast<int32_t>(ClassId::Script))
            {
                const auto info = TypeRegistry::Get().FindComponent(document.type_name.value_or(std::string()));
                return info ? &info->get() : nullptr;
            }
            for (const ComponentTypeInfo& info : TypeRegistry::Get().GetComponents())
            {
                if (info.class_id == document.class_id && !info.runtime_only && info.type_name != ENTITY_INFO_TYPE &&
                    info.type_name != TRANSFORM_TYPE)
                {
                    return &info;
                }
            }
            return nullptr;
        }
    }

    int64_t EntityFileId(const Guid& guid) noexcept
    {
        uint64_t value = 0;
        for (const uint8_t byte : guid.GetBytes().subspan(8))
        {
            value = (value << 8) | byte;
        }
        return static_cast<int64_t>(value);
    }

    int64_t ComponentFileId(const Guid& guid, std::string_view type_name)
    {
        std::vector<std::byte> bytes;
        bytes.reserve(Guid::BYTE_COUNT + type_name.size());
        for (const uint8_t byte : guid.GetBytes())
        {
            bytes.push_back(static_cast<std::byte>(byte));
        }
        for (const char character : type_name)
        {
            bytes.push_back(static_cast<std::byte>(character));
        }
        return static_cast<int64_t>(Hash64(bytes));
    }

    Result<void, SceneLoadError> BuildWorld(Scene& scene, const Asset::SceneFileData& file)
    {
        const ComponentTypeInfo& entity_info_type = TypeRegistry::Get().FindComponent(ENTITY_INFO_TYPE)->get();
        const ComponentOps& entity_info_ops = ComponentRegistry::Get().Find(ENTITY_INFO_TYPE)->get();

        // GameObject の fileID から GUID を引く表。エンティティ参照の値を読むのに要る。
        std::unordered_map<int64_t, Guid> guids;
        for (const Asset::SceneDocumentData& document : file.documents)
        {
            if (document.class_id != static_cast<int32_t>(ClassId::GameObject))
            {
                continue;
            }
            const auto guid = Guid::Parse(document.entity_guid.value_or(std::string()));
            if (!guid)
            {
                return Fail(document.line, nullptr, "GameObject の m_EntityGuid が GUID の形でない");
            }
            if (!guids.emplace(document.file_id, *guid).second)
            {
                return Fail(document.line, &*guid, "GameObject の fileID が重なっている");
            }
            const auto created = scene.CreateEntity(*guid);
            if (!created)
            {
                return Fail(document.line, &*guid, "同じ GUID のエンティティがある");
            }
            if (document.serialized_version != entity_info_type.serialized_version)
            {
                return Fail(document.line, &*guid, "GameObject の serializedVersion が現行の版と違う");
            }

            auto fields = Asset::ReadComponentYaml(entity_info_type, document.fields_yaml);
            if (!fields)
            {
                return Fail(document.line, &*guid, "GameObject: " + DescribeFieldError(fields.error()));
            }
            // m_StaticEditorFlags は 0 以外を入として読む（D-ENG-62 (6)）。
            (*fields)["staticEditorFlags"] = document.static_editor_flags.value_or(0) != 0;
            if (const auto added = entity_info_ops.AddFromJson(*created, *fields); !added)
            {
                return Fail(document.line, &*guid, "GameObject: " + DescribeFieldError(added.error()));
            }
        }

        Asset::YamlEntityIds entity_ids;
        entity_ids.to_file_id = [](const Guid& guid) { return std::optional<int64_t>(EntityFileId(guid)); };
        entity_ids.from_file_id = [&guids](int64_t file_id) -> std::optional<Guid> {
            const auto found = guids.find(file_id);
            return found == guids.end() ? std::nullopt : std::optional<Guid>(found->second);
        };

        for (const Asset::SceneDocumentData& document : file.documents)
        {
            if (document.class_id != static_cast<int32_t>(ClassId::RenderSettings))
            {
                continue;
            }
            const auto settings = ParseRenderSettings(document.fields_yaml);
            if (!settings)
            {
                return Fail(document.line, nullptr, "RenderSettings の値を読めない");
            }
            scene.SetRenderSettings(*settings);
        }

        std::unordered_map<int64_t, const Asset::SceneDocumentData*> transforms;
        std::unordered_map<int64_t, Guid> transform_owners;
        for (const Asset::SceneDocumentData& document : file.documents)
        {
            if (document.class_id == static_cast<int32_t>(ClassId::GameObject) ||
                document.class_id == static_cast<int32_t>(ClassId::RenderSettings))
            {
                continue;
            }
            const auto owner = guids.find(document.game_object.value_or(0));
            if (owner == guids.end())
            {
                return Fail(document.line, nullptr, "m_GameObject が指す GameObject が無い");
            }
            const ComponentTypeInfo* info = FindTypeForDocument(document);
            if (info == nullptr)
            {
                continue;
            }
            if (document.serialized_version != info->serialized_version)
            {
                return Fail(document.line, &owner->second,
                            info->type_name + " の serializedVersion が現行の版と違う（X-05）");
            }

            const Entity entity = *scene.FindEntity(owner->second);
            const ComponentOps& ops = ComponentRegistry::Get().Find(info->type_name)->get();
            if (ops.Has(entity))
            {
                return Fail(document.line, &owner->second, info->type_name + " が 2 つある");
            }
            const auto fields = Asset::ReadComponentYaml(*info, document.fields_yaml, entity_ids);
            if (!fields)
            {
                return Fail(document.line, &owner->second, info->type_name + ": " + DescribeFieldError(fields.error()));
            }
            if (const auto added = ops.AddFromJson(entity, *fields); !added)
            {
                return Fail(document.line, &owner->second, info->type_name + ": " + DescribeFieldError(added.error()));
            }
            if (info->type_name == TRANSFORM_TYPE)
            {
                transforms.emplace(document.file_id, &document);
                transform_owners.emplace(document.file_id, owner->second);
            }
        }

        for (const auto& [file_id, guid] : guids)
        {
            const Entity entity = *scene.FindEntity(guid);
            if (!entity.Has<Transform>())
            {
                entity.Add(Transform{});
            }
        }

        for (const Asset::SceneDocumentData& document : file.documents)
        {
            if (!transforms.contains(document.file_id) || transforms.at(document.file_id) != &document)
            {
                continue;
            }
            const Guid& parent_guid = transform_owners.at(document.file_id);
            for (const auto& [index, child_file_id] : std::views::enumerate(ChildrenOf(document)))
            {
                const auto child = transform_owners.find(child_file_id);
                if (child == transform_owners.end() || transforms.at(child_file_id)->father != document.file_id)
                {
                    return Fail(document.line, &parent_guid, "m_Children と、子の m_Father が合わない");
                }
                const auto result = scene.SetParent(*scene.FindEntity(child->second), *scene.FindEntity(parent_guid),
                                                    static_cast<uint32_t>(index));
                if (!result)
                {
                    return Fail(document.line, &parent_guid, "親子が輪になる");
                }
            }
            if (document.father.value_or(0) != 0)
            {
                const auto parent = transforms.find(*document.father);
                if (parent == transforms.end() || !std::ranges::contains(ChildrenOf(*parent->second), document.file_id))
                {
                    return Fail(document.line, &parent_guid, "m_Father と、親の m_Children が合わない");
                }
            }
        }
        return {};
    }

    Result<void, SceneLoadError> LoadSceneYaml(Scene& scene, std::string_view text)
    {
        // ファイルを読む関数の境目。想定外の例外（ryml、nlohmann、標準ライブラリ）は、ここで捕まえて Result
        // に変える（D-ENG-24、D-ENG-41）。
        try
        {
            const auto file = Asset::ParseSceneYaml(text);
            if (!file)
            {
                return Fail(file.error().line, nullptr, file.error().message);
            }
            return BuildWorld(scene, *file);
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            const std::string description = DescribeException(std::current_exception());
            LogError(std::format("シーンファイルを読めない: {}", description));
            return Fail(0, nullptr, "シーンファイルを読む途中で例外が起きた: " + description);
        }
    }
}
