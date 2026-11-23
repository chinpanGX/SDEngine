#include "pch.h"
#include "RenderPipeline/Volume/VolumeProfileDigest.h"

#include "Core/Reflection/DigestBytes.h"
#include "Core/Reflection/TypeRegistry.h"

namespace SDEngine::RenderPipeline
{
    uint64_t ComputeVolumeProfileDigest(const VolumeProfile& profile)
    {
        DigestBytes bytes;
        const auto components = profile.GetComponents();
        bytes.AppendU32(static_cast<uint32_t>(components.size()));
        for (const auto& component : components)
        {
            const VolumeComponentInfo& volume_info = component->GetInfo();
            const auto type_info = TypeRegistry::Get().FindVolumeOverride(volume_info.type_name);
            Check(type_info.has_value(), "登録した Volume のオーバーライドの型情報が見つからない");
            bytes.AppendRaw(volume_info.type_name);
            bytes.AppendU8(0);
            bytes.AppendU8(component->active ? 1 : 0);
            const nlohmann::json values = type_info->get().ToJson(component.get());
            for (const FieldInfo& field : type_info->get().fields)
            {
                const nlohmann::json& parameter = values.at(field.name);
                bytes.AppendU8(parameter.at("override").get<bool>() ? 1 : 0);
                if (!bytes.AppendField(field, parameter.at("value")))
                {
                    bytes.AppendU8(0xFF);
                }
            }
        }
        return HashDocument(VOLUME_PROFILE_KIND, bytes.GetBytes());
    }
}
