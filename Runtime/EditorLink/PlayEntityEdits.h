#pragma once

#include "Scene/PlayState.h"

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine::EditorLink
{
    struct EditPlayEntity;

    // 実行中だけのエンティティへの編集を、scene に当てる。
    // 停止中、対象が無い、値が合わないときは、何も変えない。失敗は返さず、警告も出さない。
    // 断ると、エディタが全体を送り直し、実行中の状態が消えるため。
    // SetFields、AddComponent、RemoveComponent でない命令は、警告を出して捨てる。木の形を変えさせないため。
    void ApplyPlayEntityEdit(Scene::Scene& scene, const EditPlayEntity& message, Scene::PlayState state);
}
