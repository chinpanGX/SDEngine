#include "pch.h"
#include "Scene/SceneAssetReferences.h"

#include <algorithm>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "Core/Guid.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view VOLUME_TYPE_NAME = "Volume";
        constexpr std::string_view VOLUME_PROFILE_FIELD = "profile";

        void AddReference(std::vector<AssetRef>& out, const AssetRef& reference)
        {
            if (reference != AssetRef{} && std::ranges::find(out, reference) == out.end())
            {
                out.push_back(reference);
            }
        }

        [[nodiscard]] bool HasAssetRef(const FieldInfo& field)
        {
            switch (field.type)
            {
            case FieldType::Ref:
                return field.ref.has_value() && field.ref->kind == RefKind::Asset;
            case FieldType::List:
                return field.element != nullptr && HasAssetRef(*field.element);
            case FieldType::Struct: {
                const auto info = TypeRegistry::Get().FindStruct(field.struct_name);
                return info.has_value() && std::ranges::any_of(info->get().fields, HasAssetRef);
            }
            default:
                return false;
            }
        }

        void CollectFromValue(const FieldInfo& field, const nlohmann::json& value, std::vector<AssetRef>& out)
        {
            if (!HasAssetRef(field) || value.is_null())
            {
                return;
            }
            if (field.type == FieldType::List)
            {
                for (const nlohmann::json& element : value)
                {
                    CollectFromValue(*field.element, element, out);
                }
            }
            else if (field.type == FieldType::Struct)
            {
                for (const FieldInfo& member : TypeRegistry::Get().FindStruct(field.struct_name)->get().fields)
                {
                    if (const auto found = value.find(member.name); found != value.end())
                    {
                        CollectFromValue(member, *found, out);
                    }
                }
            }
            else if (AssetRef reference; FieldFromJson(value, reference).has_value())
            {
                AddReference(out, reference);
            }
        }
    }

    std::vector<AssetRef> CollectAssetReferences(Scene& scene)
    {
        std::vector<AssetRef> references;
        std::vector<Entity> entities;
        for (const ComponentOps& ops : ComponentRegistry::Get().GetAll())
        {
            const auto type = TypeRegistry::Get().FindComponent(ops.GetTypeName());
            if (!type.has_value())
            {
                continue;
            }
            const bool is_volume = ops.GetTypeName() == VOLUME_TYPE_NAME;
            const auto is_wanted = [is_volume](const FieldInfo& field) {
                return HasAssetRef(field) || (is_volume && field.name == VOLUME_PROFILE_FIELD);
            };
            if (std::ranges::none_of(type->get().fields, is_wanted))
            {
                continue;
            }
            entities.clear();
            ops.Collect(scene, entities);
            for (const Entity& entity : entities)
            {
                for (const FieldInfo& field : type->get().fields)
                {
                    if (!is_wanted(field))
                    {
                        continue;
                    }
                    const nlohmann::json value = field.read(ops.ReadPointer(entity));
                    if (is_volume && field.name == VOLUME_PROFILE_FIELD && value.is_string())
                    {
                        if (const auto guid = Guid::Parse(value.get_ref<const std::string&>()); guid.has_value())
                        {
                            AddReference(references, AssetRef{.guid = *guid, .file_id = 0});
                        }
                        continue;
                    }
                    CollectFromValue(field, value, references);
                }
            }
        }
        return references;
    }
}
