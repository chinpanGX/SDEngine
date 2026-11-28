#pragma once

#include <string_view>

#include "Core/Result.h"
#include "EditorLink/Protocol/Envelope.h"
#include "Scene/SceneError.h"

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine::EditorLink
{
    // エディタから届いたドキュメントの命令（CreateEntity、DestroyEntity、Reparent、AddComponent、RemoveComponent、
    // SetFields、Batch）を、Scene に反映する。
    // Scene の公開の関数と、型の名前でコンポーネントを触る ComponentRegistry だけを使う。
    //
    // Scene& を持たない。全体送りが Scene を持ち替えるので、呼ぶ側がその時の Scene を渡す。
    class SceneCommandApplier
    {
      public:
        // ドキュメントの命令の type か（Batch を含む）。SetSelection、SetTool などの制御のコマンドは false。
        [[nodiscard]] static bool IsDocumentCommand(std::string_view type);

        // 命令 1 つを scene に反映する。失敗したときのコードは、ack の rejected と同じ名前。
        // 失敗した命令は、scene を変えない（CreateEntity は、作りかけのエンティティを消す）。
        // Batch は、並びの順に全部反映し、失敗があっても続ける。返すのは最初の失敗。
        // 命令を処理する所は例外を捕まえる境目。例外は、ログに書いて Internal にする。
        [[nodiscard]] Result<void, Scene::SceneError> Apply(Scene::Scene& scene, const Envelope& envelope) const;
    };
}
