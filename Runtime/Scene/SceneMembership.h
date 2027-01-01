#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // シーンのファイルから作ったエンティティに付ける、来たシーンの印。実行中に Instantiate
    // で作ったエンティティには付かない（今のシーンの物として扱う）。シーンにも digest にも書かない。
    struct SceneMembership
    {
        static constexpr bool DIGEST_UNTRACKED = true;
        // そのシーンを読んだときの、読み込みの回数（再生を始めてから 1、2、3）。SceneInfo の handle と同じ値。
        // 始めのシーンの番号は 0。始めのシーンのエンティティには、今のシーンを替えるときに付く。
        uint32_t load_index = 0;
    };

    // 切り替えで消さないエンティティの load_index。
    inline constexpr uint32_t PERSISTENT_LOAD_INDEX = UINT32_MAX;
}
