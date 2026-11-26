#pragma once

#include <cstdint>
#include <vector>

#include <DirectXMath.h>

namespace SDEngine::Scene
{
    // 結び直した skin（ランタイム専用。保存しない。FR-TOON-05、Q-ECS-02）。
    struct SkinBinding
    {
        // skin の joints と同じ並びの逆バインド行列（行ベクトル）。
        std::vector<DirectX::XMFLOAT4X4> inverse_bind_matrices;
        // 今のボーン行列（逆バインド行列 × ボーンのワールド行列 × メッシュのワールド行列の逆）。
        std::vector<DirectX::XMFLOAT4X4> bone_matrices;
        // 前に行列を作ったときのボーンのワールド行列とメッシュのワールド行列（変わったかの比較用）。
        std::vector<DirectX::XMFLOAT4X4> last_bone_worlds;
        DirectX::XMFLOAT4X4 last_mesh_world{};
        // 行列を作り直すたびに 1 進む。0 は未計算。
        uint32_t pose_version = 0;
    };
}
