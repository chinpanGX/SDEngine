#include "pch.h"
#include "Scene/SceneWriter.h"

#include "Asset/ComponentYaml.h"
#include "Asset/SceneFile.h"
#include "Core/Reflection/ClassId.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/RenderSettings.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view ENTITY_INFO_TYPE = "EntityInfo";
        constexpr std::string_view TRANSFORM_TYPE = "Transform";
        constexpr int64_t STATIC_ALL_FLAGS = 4294967295;
        constexpr int64_t RENDER_SETTINGS_FILE_ID = 2;

        // 持っていなければ型の既定値。
        nlohmann::json ReadOrDefault(const ComponentTypeInfo& info, const ComponentOps& ops, const Entity& entity)
        {
            return ops.Has(entity) ? ops.ToJson(entity) : info.default_to_json();
        }

        Asset::SceneDocumentData MakeComponentDocument(const Guid& guid, const ComponentTypeInfo& info,
                                                       std::string fields_yaml,
                                                       const ScriptGuidSource& script_guids = {})
        {
            const bool is_script = info.class_id == static_cast<int32_t>(ClassId::Script);
            Asset::SceneDocumentData document;
            document.class_id = info.class_id;
            document.file_id = ComponentFileId(guid, info.type_name);
            document.top_key = is_script ? "MonoBehaviour" : info.type_name;
            document.serialized_version = info.serialized_version;
            document.game_object = EntityFileId(guid);
            if (is_script)
            {
                document.type_name = info.type_name;
                if (script_guids)
                {
                    document.script_guid = script_guids(info.type_name);
                }
            }
            document.fields_yaml = std::move(fields_yaml);
            return document;
        }
    }

    Result<std::string, SceneLoadError> WriteSceneYaml(Scene& scene, const ScriptGuidSource& script_guids)
    {
        const ComponentTypeInfo& entity_info_type = TypeRegistry::Get().FindComponent(ENTITY_INFO_TYPE)->get();
        const ComponentTypeInfo& transform_type = TypeRegistry::Get().FindComponent(TRANSFORM_TYPE)->get();
        const ComponentOps& entity_info_ops = ComponentRegistry::Get().Find(ENTITY_INFO_TYPE)->get();
        const ComponentOps& transform_ops = ComponentRegistry::Get().Find(TRANSFORM_TYPE)->get();

        Asset::YamlEntityIds entity_ids;
        entity_ids.to_file_id = [](const Guid& guid) { return std::optional<int64_t>(EntityFileId(guid)); };

        Asset::SceneFileData file;

        // RenderSettings は GameObject より前に置く。既定値のままなら書かない（C# の SceneYaml と同じ）。
        if (const RenderSettings& settings = scene.GetRenderSettings(); !(settings == RenderSettings{}))
        {
            const auto format_float = [](float value) {
                std::array<char, 64> buffer{};
                const auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
                Check(error == std::errc{}, "float を文字列にできない");
                return std::string(buffer.data(), end);
            };
            Asset::SceneDocumentData document;
            document.class_id = static_cast<int32_t>(ClassId::RenderSettings);
            document.file_id = RENDER_SETTINGS_FILE_ID;
            document.top_key = "RenderSettings";
            document.serialized_version = 1;
            document.fields_yaml = std::format(
                "m_Sun: {{fileID: {}}}\nm_AmbientIntensity: {}\nm_ReflectionIntensity: {}\n", settings.sun_file_id,
                format_float(settings.ambient_intensity), format_float(settings.reflection_intensity));
            file.documents.push_back(std::move(document));
        }

        std::vector<Guid> pending(scene.GetRootGuids().rbegin(), scene.GetRootGuids().rend());
        while (!pending.empty())
        {
            const Guid guid = pending.back();
            pending.pop_back();
            const Entity entity = *scene.FindEntity(guid);

            const auto fail = [&guid](std::string_view type_name, FieldError error) {
                return std::unexpected(SceneLoadError{
                    .line = 0,
                    .entity = guid.ToString(),
                    .message =
                        std::format("{} を書けない（{}）", type_name,
                                    error == FieldError::UnknownField ? "型情報に無い項目" : "値が型に合わない")});
            };

            // GameObject: m_StaticEditorFlags だけは項目ではなく、全ビットか 0 で書く。
            nlohmann::json info_fields = ReadOrDefault(entity_info_type, entity_info_ops, entity);
            const bool is_static = info_fields.at("staticEditorFlags").get<bool>();
            info_fields.erase("staticEditorFlags");
            auto info_yaml = Asset::WriteComponentYaml(entity_info_type, info_fields);
            if (!info_yaml)
            {
                return fail(ENTITY_INFO_TYPE, info_yaml.error());
            }

            // ランタイムは、Transform の無いエンティティも既定の Transform として書く（C# の SceneYaml と同じ）。
            std::vector<Asset::SceneDocumentData> components;
            auto transform_yaml =
                Asset::WriteComponentYaml(transform_type, ReadOrDefault(transform_type, transform_ops, entity));
            if (!transform_yaml)
            {
                return fail(TRANSFORM_TYPE, transform_yaml.error());
            }
            Asset::SceneDocumentData transform =
                MakeComponentDocument(guid, transform_type, std::move(*transform_yaml));
            std::vector<Guid> children;
            if (entity.Has<Children>())
            {
                children = entity.Read<Children>().children;
            }
            transform.children.emplace();
            for (const Guid& child : children)
            {
                transform.children->push_back(ComponentFileId(child, TRANSFORM_TYPE));
            }
            transform.father = entity.Has<Parent>() ? ComponentFileId(entity.Read<Parent>().parent, TRANSFORM_TYPE) : 0;
            components.push_back(std::move(transform));

            for (const ComponentOps& ops : ComponentRegistry::Get().GetAll())
            {
                const std::string_view type_name = ops.GetTypeName();
                const auto info = TypeRegistry::Get().FindComponent(type_name);
                if (!info || info->get().runtime_only || type_name == ENTITY_INFO_TYPE || type_name == TRANSFORM_TYPE ||
                    !ops.Has(entity))
                {
                    continue;
                }
                auto yaml = Asset::WriteComponentYaml(info->get(), ops.ToJson(entity), entity_ids);
                if (!yaml)
                {
                    return fail(type_name, yaml.error());
                }
                components.push_back(MakeComponentDocument(guid, info->get(), std::move(*yaml), script_guids));
            }

            Asset::SceneDocumentData game_object;
            game_object.class_id = static_cast<int32_t>(ClassId::GameObject);
            game_object.file_id = EntityFileId(guid);
            game_object.top_key = "GameObject";
            game_object.serialized_version = entity_info_type.serialized_version;
            game_object.entity_guid = guid.ToString();
            game_object.fields_yaml = std::move(*info_yaml);
            game_object.static_editor_flags = is_static ? STATIC_ALL_FLAGS : 0;
            game_object.components.emplace();
            for (const Asset::SceneDocumentData& component : components)
            {
                game_object.components->push_back(component.file_id);
            }

            file.documents.push_back(std::move(game_object));
            for (Asset::SceneDocumentData& component : components)
            {
                file.documents.push_back(std::move(component));
            }
            pending.insert(pending.end(), children.rbegin(), children.rend());
        }
        return Asset::EmitSceneYaml(file);
    }
}
