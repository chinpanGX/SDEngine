#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "Core/Guid.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // 音を聞く部品（データだけ）。有効なものが無いシーンでは、音は出ない（位置は進む）。
    struct AudioListener
    {
        bool enabled = true;
    };

    // 自分と祖先が、すべてアクティブか。EntityInfo の無いエンティティは、アクティブとみなす。
    [[nodiscard]] bool IsActiveInHierarchy(Scene& scene, Entity entity);

    struct AudioListenerSearch
    {
        // 有効でアクティブなもののうち、Hierarchy の順（深さ優先）で最初のもの。
        std::optional<Entity> first;
        // 有効でアクティブなものの数。
        uint32_t count = 0;
    };

    // walk_stack は作業用。毎フレーム呼ぶ側が持ち続ければ、容量を使い回す。
    [[nodiscard]] AudioListenerSearch SearchAudioListeners(Scene& scene, std::vector<Guid>& walk_stack);

    // 有効でアクティブな Audio Listener のうち、Hierarchy の順（深さ優先）で最初のもの。
    [[nodiscard]] std::optional<Entity> FindAudioListener(Scene& scene);
}
