#include "pch.h"
#include "RenderPipeline/Volume/VolumeStack.h"

#include <ranges>

#include "Core/Assert.h"
#include "Core/Hash64.h"

namespace SDEngine::RenderPipeline
{
    VolumeStack::VolumeStack()
    {
        const VolumeComponentRegistry& registry = VolumeComponentRegistry::Get();
        for (const auto& info : registry.GetAll())
        {
            this->components.push_back(registry.Create(*info));
            this->defaults.push_back(registry.Create(*info));
        }
    }

    uint64_t VolumeStack::ComputeHash() const
    {
        const auto combine = [](uint64_t hash, uint64_t value) { return Mix64(hash * 0x9E3779B97F4A7C15ULL + value); };
        uint64_t hash = 0;
        for (const auto& component : this->components)
        {
            hash = combine(hash, component->active ? 1 : 2);
            for (uint32_t parameter = 0; parameter < component->GetParameterCount(); ++parameter)
            {
                const VolumeParameterBase& base = component->GetParameter(parameter);
                hash = combine(hash, base.override_state ? 1 : 2);
                hash = combine(hash, base.HashValue());
            }
        }
        return hash;
    }

    void VolumeStack::Reset()
    {
        for (const auto& [index, component] : std::views::enumerate(this->components))
        {
            const VolumeComponent& source = *this->defaults[static_cast<uint32_t>(index)];
            component->active = source.active;
            for (uint32_t parameter = 0; parameter < component->GetParameterCount(); ++parameter)
            {
                component->GetParameter(parameter).Assign(source.GetParameter(parameter));
            }
        }
    }

    VolumeComponent& VolumeStack::GetComponent(const VolumeComponentInfo& info)
    {
        for (const auto& component : this->components)
        {
            if (&component->GetInfo() == &info)
            {
                return *component;
            }
        }
        Check(false, "VolumeStack にない型の VolumeComponent を読んだ");
        return *this->components.front();
    }

    const VolumeComponent& VolumeStack::GetComponent(const VolumeComponentInfo& info) const
    {
        return const_cast<VolumeStack&>(*this).GetComponent(info);
    }

    std::span<const std::unique_ptr<VolumeComponent>> VolumeStack::GetComponents() const
    {
        return this->components;
    }
}
