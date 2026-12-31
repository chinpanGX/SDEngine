#pragma once

#include "Core/Reflection/TrackedBool.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // スクリプトから動かす、ワールドの Y に立つカプセル（データだけ）。動かす入口は CharacterControl。
    // 長さはメートル、slope_limit は度。height は、両端の半球を含む全体の長さ。
    // 拡大は、Y の絶対値を height に、X と Z の絶対値の大きいほうを radius に掛ける。center には、拡大と回転を掛ける。
    // step_offset、skin_width、min_move_distance には、拡大を掛けない。
    // 壁と床には、skin_width だけ離れて止まる。物理の検索、Trigger、Dynamic の体には、0.8
    // 倍の大きさのカプセルで当たる。 数でない値、負の値、0 以下の skin_width と大きさのあいだは、使わない。
    struct CharacterController
    {
        // 変えると、物理の検索が世界と合わせ直す。
        static constexpr bool PHYSICS_TRACKED = true;

        TrackedBool enabled = true;
        // 上れる坂の角度の上限。
        float slope_limit = 45.0f;
        // 上れる段の高さ。
        float step_offset = 0.3f;
        float skin_width = 0.08f;
        // これより短い動きは、動かさない。
        float min_move_distance = 0.001f;
        Vector3 center;
        float radius = 0.5f;
        float height = 2.0f;
    };
}
