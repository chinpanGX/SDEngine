#pragma once

#include <optional>

#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // 自分を group に指す Toggle のうち、1 つだけをオンにする。
    struct ToggleGroup
    {
        bool enabled = true;
        // 偽なら、オンの Toggle を押してもオフにならず、再生中はいつも 1 つがオンになる。
        bool allow_switch_off = false;
    };

    // toggle が入っているグループのエンティティ。toggle は Toggle を持つこと。
    // グループが無いとき、グループか Toggle が無効のとき、Toggle が見えないときは、入っていないとみなす。
    // 見えるかは、前のフレームの配置の値で決める。
    [[nodiscard]] std::optional<Entity> FindToggleGroup(Scene& scene, Entity toggle);
}
