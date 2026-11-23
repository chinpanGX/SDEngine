#include "pch.h"
#include "EditorLink/FaultInjector.h"

#include "Core/Log.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Scene.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // 変えられない値（enum、null など）は nullopt。
        std::optional<nlohmann::json> Perturb(const nlohmann::json& value)
        {
            if (value.is_boolean())
            {
                return !value.get<bool>();
            }
            if (value.is_number_integer())
            {
                return value.get<int64_t>() + 1;
            }
            if (value.is_number())
            {
                return value.get<double>() + 1.0;
            }
            if (value.is_array() && !value.empty())
            {
                const auto first = Perturb(value.front());
                if (!first)
                {
                    return std::nullopt;
                }
                nlohmann::json copy = value;
                copy[0] = *first;
                return copy;
            }
            if (value.is_string())
            {
                return value.get<std::string>() + "x";
            }
            return std::nullopt;
        }
    }

    FaultInjector::FaultInjector(Guid target_guid, std::string target_field)
        : guid(target_guid), field(std::move(target_field))
    {
    }

    std::optional<FaultInjector> FaultInjector::ParseCorrupt(std::string_view value)
    {
        const size_t separator = value.find(':');
        if (separator == std::string_view::npos || separator + 1 >= value.size())
        {
            return std::nullopt;
        }
        const auto guid = Guid::Parse(value.substr(0, separator));
        if (!guid)
        {
            return std::nullopt;
        }
        return FaultInjector(*guid, std::string(value.substr(separator + 1)));
    }

    bool FaultInjector::Apply(Scene::Scene& scene)
    {
        if (this->done)
        {
            return false;
        }
        const auto entity = scene.FindEntity(this->guid);
        if (!entity)
        {
            return false;
        }
        for (const Scene::ComponentOps& ops : Scene::ComponentRegistry::Get().GetAll())
        {
            const auto info = TypeRegistry::Get().FindComponent(ops.GetTypeName());
            if (!info || info->get().runtime_only || !ops.Has(*entity) || !info->get().FindField(this->field))
            {
                continue;
            }
            const auto changed = Perturb(ops.ToJson(*entity).at(this->field));
            if (!changed)
            {
                continue;
            }
            if (!ops.SetFromJson(*entity, nlohmann::json{{this->field, *changed}}))
            {
                continue;
            }
            this->done = true;
            LogWarning("EditorLink", std::format("故障を注入した: {} の {}.{} を変えた", this->guid.ToString(),
                                                 ops.GetTypeName(), this->field));
            return true;
        }
        return false;
    }
}
