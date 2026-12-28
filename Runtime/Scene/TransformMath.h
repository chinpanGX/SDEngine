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

    // 鏡写しの親の下では、回転の向きが軸ごとに逆になる。2 回掛けると元に戻る。
    [[nodiscard]] Quaternion MirrorRotation(const Quaternion& rotation, const Vector3& sign);

    // ComposeLocalMatrix と同じ正規化。全部が 0 の回転は、行列の側が「回転なし」として扱うので、合わせる。
    [[nodiscard]] Quaternion NormalizeRotation(const Quaternion& rotation);

    // ローカルの回転と、親のワールドの回転から、ワールドの回転を求める。parent_sign は、親の拡大の符号（1 か -1）。
    [[nodiscard]] Quaternion ToWorldRotation(const Quaternion& local_rotation, const Quaternion& parent_rotation,
                                             const Vector3& parent_sign);
}
