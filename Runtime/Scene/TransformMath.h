#pragma once

#include <DirectXMath.h>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // S * R * T の行列（行ベクトル、左手系）。rotation が単位でなくても、正規化してから使う。
    [[nodiscard]] DirectX::XMFLOAT4X4 ComposeLocalMatrix(const Vector3& scale, const Quaternion& rotation,
                                                         const Vector3& position);

    // a * b（行ベクトルなので、a を先に適用する）。
    [[nodiscard]] DirectX::XMFLOAT4X4 MultiplyMatrices(const DirectX::XMFLOAT4X4& a, const DirectX::XMFLOAT4X4& b);
}
