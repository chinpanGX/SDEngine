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
    // スクリプトがシーンを切り替えたあとは、file を読み終えたシーンから引く。今のシーンなら target の値を変える。
    // 読み終えたほかのシーンなら、そのシーンの控えを変える。絵は変わらず、今のシーンにしたときに使う。
    // 読んでいないファイルへの編集と、どのファイルの物か分からない編集は捨てる。
    // 当てたか、切り替えたあとに捨てたら真。値か項目の名前が誤りなら偽。切り替えていなくて file が空のときも偽。
    [[nodiscard]] bool ApplySceneDocumentPatch(Scene::Scene& target, Scene::SceneManager& scene_manager,
                                               std::optional<std::string_view> file, const EditorLink::DocPatch& patch);
} // namespace SDEngine::App
