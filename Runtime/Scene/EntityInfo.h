#pragma once

#include <cstdint>
#include <string>

namespace SDEngine::Scene
{
    // 名前、有効、Tag、Layer、Static（20_ECS §3.3「手書きの窓口」）。
    // シーンのファイルでは GameObject のドキュメントに書く。
    // メンバ名は、YAML の項目の名前に自動で変わるものにする。
    // 例: name -> m_Name、tag_string -> m_TagString（D-ENG-61 (6)）。
    // static_editor_flags は、ファイルでは m_StaticEditorFlags
    // （入は全ビット、切は 0。D-ENG-62 (6)）。型は bool で、ビットごとの意味は今は持たない。
    struct EntityInfo
    {
        std::string name;
        bool is_active = true;
        std::string tag_string = "Untagged";
        int32_t layer = 0;
        bool static_editor_flags = false;
    };
}
