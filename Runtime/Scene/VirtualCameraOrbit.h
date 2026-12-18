#pragma once

#include "Core/Reflection/ValueTypes.h"
#include "Scene/CameraMotionMath.h"

namespace SDEngine::Scene
{
    // Cinemachine の Orbital Follow（Sphere、Binding Mode は World Space）に当たる。仮想カメラに付けると、
    // CameraMotionSystem が Tracking Target の周りの球の上に置く。角度は度、長さは m。
    // スクリプトは軸の値を毎フレーム書き換えてよい。範囲の外の値は、システムが回り込ませるか収める。
    struct VirtualCameraOrbit
    {
        Vector3 target_offset;
        float radius = 5.0f;
        // −180〜180 で、端で回り込む。
        float horizontal_axis = 0.0f;
        // vertical_axis_min〜vertical_axis_max に収める。
        float vertical_axis = 17.5f;
        // 上下の範囲。真上と真下では左右が決まらないので、−90〜90 の内側にする。
        float vertical_axis_min = ORBIT_VERTICAL_MIN;
        float vertical_axis_max = ORBIT_VERTICAL_MAX;
        // 半径に掛ける値。今は 1〜1 なので、いつも 1。
        float radial_axis = 1.0f;
        // 軸ごとに、目標の位置に追いつく秒数の目安（世界の軸）。0 は遅れない。
        Vector3 position_damping{1.0f, 1.0f, 1.0f};
    };
}
