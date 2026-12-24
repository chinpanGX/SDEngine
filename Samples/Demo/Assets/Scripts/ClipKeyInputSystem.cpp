#include "ClipKeyInputSystem.h"

#include <array>
#include <cstdint>
#include <optional>

// 仮想キーコード（VK_NUMPAD1 など）のため。
#include <Windows.h>

#include "ClipKeyInput.h"
#include "Scene/Animator.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(ClipKeyInputSystem, FrameTiming::Simulation, .before = {"AnimatorSystem"})

    namespace
    {
        struct ClipKeyBinding
        {
            // Windows の仮想キーコード。
            int32_t key;
            // Animator::current_clip に書く番号。
            int32_t clip;
        };

        // キーと番号の対応。同じフレームに複数押したら、後ろの行を使う。キーを増やすときは行を足す。
        constexpr std::array<ClipKeyBinding, 4> kClipKeyBindings = {{
            {'1', 0},
            {VK_NUMPAD1, 0},
            {'2', 1},
            {VK_NUMPAD2, 1},
        }};
    }

    void ClipKeyInputSystem::Update(SystemContext& context)
    {
        if (context.play_input == nullptr)
        {
            return;
        }
        std::optional<int32_t> clip;
        for (const ClipKeyBinding& binding : kClipKeyBindings)
        {
            if (context.play_input->WasKeyPressed(binding.key))
            {
                clip = binding.clip;
            }
        }
        if (!clip.has_value())
        {
            return;
        }
        context.scene.ForEach<ClipKeyInput>([&](Entity entity) {
            // 同じ番号なら Get しない（世代番号を進めない）。
            if (entity.Has<Animator>() && entity.Read<Animator>().current_clip != *clip)
            {
                entity.Get<Animator>().current_clip = *clip;
            }
        });
    }
}
