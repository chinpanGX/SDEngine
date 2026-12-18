#include "pch.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine
{
    template class SDENGINE_API AutoRegistry<Scene::SystemDesc>;
}

namespace SDEngine::Scene
{
    SystemRegistry& SystemRegistry::Get()
    {
        static SystemRegistry registry;
        return registry;
    }

    void SystemRegistry::Register(SystemDesc desc)
    {
        AutoRegistry<SystemDesc>::Add(std::move(desc));
    }

    std::span<const SystemDesc> SystemRegistry::GetSystems() const
    {
        return AutoRegistry<SystemDesc>::GetEntries();
    }

    std::optional<std::reference_wrapper<const SystemDesc>> SystemRegistry::Find(std::string_view name) const
    {
        const auto entries = AutoRegistry<SystemDesc>::GetEntries();
        const auto found = std::ranges::find(entries, name, &SystemDesc::name);
        if (found == entries.end())
        {
            return std::nullopt;
        }
        return std::cref(*found);
    }
}
