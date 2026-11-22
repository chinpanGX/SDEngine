#pragma once

#include <DirectXMath.h>

namespace SDEngine::Scene
{
    // ワールド行列。行ベクトルの並び（v * M）で、ローカルは S * R * T（02_規約 §3.1）。UpdateTransforms が書く。
    struct LocalToWorld
    {
        DirectX::XMFLOAT4X4 matrix{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                   0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    };
}
