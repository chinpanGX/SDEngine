#pragma once

#include <cstdint>
#include <string>

#include "Core/Reflection/TrackedBool.h"

namespace SDEngine::Scene
{
    // 名前、有効、Tag、Layer、Static。
    // シーンのファイルでは GameObject のドキュメントに書く。
    // メンバ名は、YAML の項目の名前に自動で変わるものにする。
    // 例: name -> m_Name、tag_string -> m_TagString。
    // static_editor_flags は、ファイルでは m_StaticEditorFlags
    // （入は全ビット、切は 0）。型は bool で、ビットごとの意味は今は持たない。
    struct EntityInfo
    {
        // 変えると、物理の検索が世界と合わせ直す。
        static constexpr bool PHYSICS_TRACKED = true;

        std::string name;
        TrackedBool is_active = true;
        std::string tag_string = "Untagged";
        int32_t layer = 0;
        bool static_editor_flags = false;
    };
}
