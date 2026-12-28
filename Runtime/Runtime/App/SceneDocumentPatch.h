#pragma once

#include <optional>
#include <string_view>

#include "EditorLink/Protocol/Messages.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"

namespace SDEngine::App
{
    // .scene への DocPatch（RenderSettings）を target に当てる。
    // file は、patch の GUID から引いた .scene のパス。GUID が表に無ければ空。
    // スクリプトがシーンを切り替えたあとは、実行中のシーンと違うファイルへの編集と、
    // どのファイルの物か分からない編集を捨てる。別のシーンの環境の設定を変えないため。
    // 当てたか、切り替えたあとに捨てたら真。値か項目の名前が誤りなら偽。切り替えていなくて file が空のときも偽。
    [[nodiscard]] bool ApplySceneDocumentPatch(Scene::Scene& target, const Scene::SceneManager& scene_manager,
                                               std::optional<std::string_view> file, const EditorLink::DocPatch& patch);
} // namespace SDEngine::App
