#pragma once

#include <DirectXMath.h>

namespace SDEngine::Scene
{
    // ワールド行列。行ベクトルの並び（v * M）で、ローカルは S * R * T（02_規約 §3.1）。UpdateTransforms が書く。
    struct LocalToWorld
    {
        // 保存も digest もしない値なので、書き換えても Entity の世代番号を進めない（Component.h の DIGEST_TRACKED）。
        static constexpr bool DIGEST_UNTRACKED = true;

        DirectX::XMFLOAT4X4 matrix{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                   0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    };
}
