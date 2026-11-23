#include "pch.h"
#include "RenderPipeline/Volume/VolumeProfile.h"

namespace SDEngine::RenderPipeline
{
    VolumeComponent& VolumeProfile::Add(const VolumeComponentInfo& info)
    {
        Check(!this->Has(info), "VolumeProfile がすでに持っている型を追加した");
        this->components.push_back(VolumeComponentRegistry::Get().Create(info));
        return *this->components.back();
    }

    void VolumeProfile::Remove(const VolumeComponentInfo& info)
    {
        std::erase_if(this->components,
                      [&info](const std::unique_ptr<VolumeComponent>& item) { return &item->GetInfo() == &info; });
    }

    std::optional<std::reference_wrapper<VolumeComponent>> VolumeProfile::Find(const VolumeComponentInfo& info)
    {
        for (const auto& component : this->components)
        {
            if (&component->GetInfo() == &info)
            {
                return std::ref(*component);
            }
        }
        return std::nullopt;
    }

    std::optional<std::reference_wrapper<const VolumeComponent>> VolumeProfile::Find(
        const VolumeComponentInfo& info) const
    {
        for (const auto& component : this->components)
        {
            if (&component->GetInfo() == &info)
            {
                return std::cref(*component);
            }
        }
        return std::nullopt;
    }

    bool VolumeProfile::Has(const VolumeComponentInfo& info) const
    {
        return this->Find(info).has_value();
    }

    std::span<const std::unique_ptr<VolumeComponent>> VolumeProfile::GetComponents() const
    {
        return this->components;
    }
}
