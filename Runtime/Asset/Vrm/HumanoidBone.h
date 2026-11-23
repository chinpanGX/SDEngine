#pragma once

#include <cstdint>
#include <string>

namespace SDEngine::Asset
{
    // VRM 1.0 の Humanoid のボーン名（`hips`、`spine`、`leftUpperArm` など。仕様の名前のまま）。
    // 一覧は仕様側で増えうるので、列挙型にせず文字列で持つ。
    using HumanoidBoneName = std::string;

    // Humanoid のボーン 1 つと、それを指す glTF のノード。アニメーションクリップの読み込み（FR-ANIM-01）と共有する。
    struct HumanoidBone
    {
        HumanoidBoneName name;
        // ModelData::nodes の添字。
        uint32_t node = 0;
        [[nodiscard]] friend bool operator==(const HumanoidBone&, const HumanoidBone&) = default;
    };
}
