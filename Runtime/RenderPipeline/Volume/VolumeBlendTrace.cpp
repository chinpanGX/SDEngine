#include "pch.h"
#include "RenderPipeline/Volume/VolumeBlendTrace.h"

namespace SDEngine::RenderPipeline
{
    void VolumeBlendTrace::Clear()
    {
        this->steps.clear();
    }

    void VolumeBlendTrace::RecordDefaults(const VolumeStack& stack)
    {
        for (const auto& source : stack.GetComponents())
        {
            VolumeComponent& target = this->defaults.GetComponent(source->GetInfo());
            target.active = source->active;
            for (uint32_t index = 0; index < source->GetParameterCount(); ++index)
            {
                target.GetParameter(index).Assign(source->GetParameter(index));
            }
        }
    }

    void VolumeBlendTrace::RecordStep(uint32_t volume_index, float influence)
    {
        this->steps.push_back({.volume_index = volume_index, .influence = influence});
    }

    std::span<const VolumeBlendStep> VolumeBlendTrace::GetSteps() const
    {
        return this->steps;
    }

    const VolumeStack& VolumeBlendTrace::GetDefaults() const
    {
        return this->defaults;
    }
}
