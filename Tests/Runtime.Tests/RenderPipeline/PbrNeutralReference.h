#pragma once

#include "Core/Math.h"

namespace SDEngine::Tests
{
    // Khronos PBR Neutral の CPU の参照実装（FR-RND-02。受け入れ条件 1 の比較先）。
    // KhronosGroup/ToneMapping の PBR_Neutral/pbrNeutral.glsl の式を、そのまま C++ に写した。
    // 入力は 0 以上の線形 Rec. 709、出力は [0, 1] の線形 Rec. 709。
    [[nodiscard]] Float3 PbrNeutralReference(Float3 color);
}
