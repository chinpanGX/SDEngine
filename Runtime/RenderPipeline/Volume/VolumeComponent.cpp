#include "pch.h"
#include "RenderPipeline/Volume/VolumeComponent.h"

#include "Core/Assert.h"

namespace SDEngine::RenderPipeline
{
    const VolumeComponentInfo& VolumeComponent::GetInfo() const
    {
        Check(this->info != nullptr, "VolumeComponentRegistry を通さずに作った VolumeComponent の型情報を読んだ");
        return *this->info;
    }

    bool VolumeComponent::HasAnyOverride() const
    {
        for (uint32_t i = 0; i < this->GetParameterCount(); ++i)
        {
            if (this->GetParameter(i).override_state)
            {
                return true;
            }
        }
        return false;
    }

    uint32_t VolumeComponent::GetParameterCount() const
    {
        return static_cast<uint32_t>(this->GetInfo().parameter_accessors.size());
    }

    VolumeParameterBase& VolumeComponent::GetParameter(uint32_t index)
    {
        const auto& accessors = this->GetInfo().parameter_accessors;
        Check(index < accessors.size(), "VolumeComponent のパラメータの番号が範囲の外");
        return *accessors[index](*this);
    }

    const VolumeParameterBase& VolumeComponent::GetParameter(uint32_t index) const
    {
        // アクセサは書き込み用の 1 種類だけ持つ。読むだけでも同じ道を通すため const を外すが、値は変えない。
        return const_cast<VolumeComponent&>(*this).GetParameter(index);
    }

    VolumeComponentRegistry& VolumeComponentRegistry::Get()
    {
        // 静的初期化の順番が決まっていないので、最初に呼ばれたときに作る。
        static VolumeComponentRegistry instance;
        return instance;
    }

    void VolumeComponentRegistry::Register(VolumeComponentInfo info)
    {
        Check(!this->Find(info.type_name).has_value(), "同じ名前の VolumeComponent を 2 回登録した");
        Check(!this->Find(info.type).has_value(), "同じ型の VolumeComponent を 2 回登録した");
        const auto position = std::ranges::lower_bound(
            this->infos, info.type_name, {},
            [](const std::unique_ptr<VolumeComponentInfo>& item) -> const std::string& { return item->type_name; });
        this->infos.insert(position, std::make_unique<VolumeComponentInfo>(std::move(info)));
    }

    std::span<const std::unique_ptr<VolumeComponentInfo>> VolumeComponentRegistry::GetAll() const
    {
        return this->infos;
    }

    std::optional<std::reference_wrapper<const VolumeComponentInfo>> VolumeComponentRegistry::Find(
        std::string_view type_name) const
    {
        for (const auto& info : this->infos)
        {
            if (info->type_name == type_name)
            {
                return std::cref(*info);
            }
        }
        return std::nullopt;
    }

    std::optional<std::reference_wrapper<const VolumeComponentInfo>> VolumeComponentRegistry::Find(
        std::type_index type) const
    {
        for (const auto& info : this->infos)
        {
            if (info->type == type)
            {
                return std::cref(*info);
            }
        }
        return std::nullopt;
    }

    const VolumeComponentInfo& VolumeComponentRegistry::FindRequired(std::type_index type) const
    {
        const auto info = this->Find(type);
        Check(info.has_value(), "登録していない型の VolumeComponent を使った");
        return info->get();
    }

    std::unique_ptr<VolumeComponent> VolumeComponentRegistry::Create(const VolumeComponentInfo& info) const
    {
        std::unique_ptr<VolumeComponent> component = info.create();
        component->info = &info;
        return component;
    }
}
