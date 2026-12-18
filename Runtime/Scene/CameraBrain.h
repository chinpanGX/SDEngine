#pragma once

#include "Scene/CameraBlendMath.h"

namespace SDEngine::Scene
{
    // Cinemachine Brain に当たる。Camera のエンティティに付ける。使う仮想カメラが替わったら、Default Blend の形と
    // 時間（秒）で、前の位置と向きから補間する。Cinemachine の m_DefaultBlend（m_Style、m_Time）は入れ子だが、
    // シーンのファイルの読み書きが入れ子の構造体を持たないので、2 つの項目に分ける。
    struct CameraBrain
    {
        CameraBlendStyle default_blend_style = CameraBlendStyle::EaseInOut;
        float default_blend_time = 2.0f;
    };
}
