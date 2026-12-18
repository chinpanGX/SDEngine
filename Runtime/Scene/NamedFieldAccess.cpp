#include "pch.h"
#include "Scene/NamedFieldAccess.h"

#include <span>

#include <nlohmann/json.hpp>

#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        const FieldInfo* FindFloatField(std::string_view type_name, std::string_view field_name)
        {
            const auto info = TypeRegistry::Get().FindComponent(type_name);
            if (!info.has_value())
            {
                return nullptr;
            }
            const auto field = info->get().FindField(field_name);
            if (!field.has_value() || field->get().type != FieldType::Float)
            {
                return nullptr;
            }
            return &field->get();
        }

        // エンティティが持つ型の操作と、float のフィールド。どちらかが無ければ、ops は nullptr。
        struct FloatFieldTarget
        {
            const ComponentOps* ops = nullptr;
            const FieldInfo* field = nullptr;
        };

        FloatFieldTarget FindTarget(const Entity& entity, std::string_view type_name, std::string_view field_name)
        {
            const auto ops = ComponentRegistry::Get().Find(type_name);
            const FieldInfo* field = FindFloatField(type_name, field_name);
            if (!ops.has_value() || field == nullptr || !ops->get().Has(entity))
            {
                return {};
            }
            return {.ops = &ops->get(), .field = field};
        }
    }

    std::optional<Entity> FindFirstWithComponent(Scene& scene, std::string_view type_name, std::vector<Guid>& stack)
    {
        const auto ops = ComponentRegistry::Get().Find(type_name);
        if (!ops.has_value())
        {
            return std::nullopt;
        }
        std::optional<Entity> first;
        stack.clear();
        stack.reserve(scene.GetEntityCount());
        const std::span<const Guid> roots = scene.GetRootGuids();
        for (auto it = roots.rbegin(); it != roots.rend(); ++it)
        {
            stack.push_back(*it);
        }
        while (!stack.empty() && !first.has_value())
        {
            const Guid guid = stack.back();
            stack.pop_back();
            const std::optional<Entity> found = scene.FindEntity(guid);
            if (!found.has_value())
            {
                continue;
            }
            if (ops->get().Has(*found))
            {
                first = found;
                break;
            }
            if (found->Has<Children>())
            {
                const std::vector<Guid>& children = found->Read<Children>().children;
                for (auto it = children.rbegin(); it != children.rend(); ++it)
                {
                    stack.push_back(*it);
                }
            }
        }
        return first;
    }

    void CollectWithComponent(Scene& scene, std::string_view type_name, std::vector<Entity>& out)
    {
        out.clear();
        if (const auto ops = ComponentRegistry::Get().Find(type_name))
        {
            ops->get().Collect(scene, out);
        }
    }

    std::optional<float> ReadFloatField(const Entity& entity, std::string_view type_name, std::string_view field_name)
    {
        const FloatFieldTarget target = FindTarget(entity, type_name, field_name);
        if (target.ops == nullptr)
        {
            return std::nullopt;
        }
        // 数の JSON は、ヒープを確保しない。
        return target.field->read(target.ops->ReadPointer(entity)).get<float>();
    }

    bool WriteFloatField(const Entity& entity, std::string_view type_name, std::string_view field_name, float value)
    {
        const FloatFieldTarget target = FindTarget(entity, type_name, field_name);
        if (target.ops == nullptr)
        {
            return false;
        }
        return target.field->write(target.ops->WritePointer(entity), nlohmann::json(value)).has_value();
    }

    std::optional<float> FindFloatFieldMin(std::string_view type_name, std::string_view field_name)
    {
        const FieldInfo* field = FindFloatField(type_name, field_name);
        return field != nullptr ? field->meta.min : std::nullopt;
    }

    void SetFixedFloatField(Scene& scene, std::string_view type_name, std::string_view field_name, float value)
    {
        std::vector<Entity> entities;
        CollectWithComponent(scene, type_name, entities);
        for (const Entity& entity : entities)
        {
            WriteFloatField(entity, type_name, field_name, value);
        }
        scene.SetFixedFloatField(type_name, field_name, value);
    }
}
