#pragma once

#include <cstdint>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/CameraBlendMath.h"

namespace SDEngine::Scene
{
    // 仮想カメラが有効になった順（ランタイム専用。保存しない、エディタに送らない）。CameraBrainSystem が付ける。
    struct VirtualCameraState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        // 大きいほど、あとで有効になった。
        uint64_t activation_order = 0;
        bool was_active = false;
    };

    // Brain が今使う仮想カメラと、替わったときの補間（ランタイム専用）。CameraBrainSystem が付ける。
    struct CameraBrainState
    {
        static constexpr bool DIGEST_UNTRACKED = true;

        Guid live;
        // 補間の始まりの位置と向き。替わったときの Camera の Transform を取っておく（補間の途中で替わっても飛ばない）。
        Vector3 from_position;
        Quaternion from_rotation;
        BlendDefinition blend;
        float elapsed_seconds = 0.0f;
        bool blending = false;
    };
}
