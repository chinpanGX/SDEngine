#include "pch.h"
#include "Scene/SystemRegistry.h"

#include "Core/Assert.h"

namespace SDEngine::Scene
{
    SystemRegistry& SystemRegistry::Get()
    {
        static SystemRegistry registry;
        return registry;
    }

    void SystemRegistry::Register(SystemDesc desc)
    {
        Check(!this->Find(desc.name).has_value(), "同じ名前のシステムを 2 回登録した");
        this->systems.push_back(std::move(desc));
    }

    std::span<const SystemDesc> SystemRegistry::GetSystems() const
    {
        return this->systems;
    }

    std::optional<std::reference_wrapper<const SystemDesc>> SystemRegistry::Find(std::string_view name) const
    {
        const auto found = std::ranges::find(this->systems, name, &SystemDesc::name);
        if (found == this->systems.end())
        {
            return std::nullopt;
        }
        return std::cref(*found);
    }
}
