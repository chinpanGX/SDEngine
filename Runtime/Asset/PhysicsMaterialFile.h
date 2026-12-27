#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "Core/Result.h"

namespace SDEngine::Asset
{
    // Physics Material（.physicMaterial）の値。既定の値は、新しく作ったアセットと、Material が空の Collider の値。
    // 混ぜ方は番号で持つ（0 Average、1 Multiply、2 Minimum、3 Maximum）。エディタの PhysicsMaterialData と同じ。
    struct PhysicsMaterialData
    {
        float dynamic_friction = 0.6f;
        float static_friction = 0.6f;
        float bounciness = 0.0f;
        int32_t friction_combine = 0;
        int32_t bounce_combine = 0;

        bool operator==(const PhysicsMaterialData&) const = default;
    };

    struct PhysicsMaterialError
    {
        std::string message;
    };

    // Physics Material の YAML を読む。無い項目と空の項目は既定の値。負の摩擦は 0、Bounciness は 0〜1 に収める。
    // 次のときは PhysicsMaterialError。最上位の鍵が PhysicsMaterial でない、YAML として読めない、
    // 値が有限の数でない、混ぜ方が 0〜3 の整数でない。m_Name は使わない。
    // 決まりは、エディタの PhysicsMaterialSerializer と同じにする（違うと、エディタの表示と動きが違うため）。
    [[nodiscard]] Result<PhysicsMaterialData, PhysicsMaterialError> LoadPhysicsMaterial(std::string_view yaml);

    [[nodiscard]] Result<PhysicsMaterialData, PhysicsMaterialError> LoadPhysicsMaterialFile(
        const std::filesystem::path& path);
}
