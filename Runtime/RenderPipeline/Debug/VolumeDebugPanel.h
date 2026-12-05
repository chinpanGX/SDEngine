#pragma once

#include <functional>
#include <string_view>

#include "Core/Guid.h"

namespace SDEngine::RenderPipeline
{
    struct RenderScene;
    class VolumeProfile;

    // 「Volume」パネルが読む元。scene の cameras が Camera の候補、volumes が Volume の入力。
    // default_profile は Render Pipeline Asset の Default Profile（無いときは null）。
    // on_definition_changed は、Camera の候補の一覧が変わって、パネルの定義を作り直してほしいときに呼ぶ
    // （DebugPanels::MarkChanged をつなぐ）。null でもよい。
    struct VolumeDebugPanelSource
    {
        const RenderScene* scene = nullptr;
        const VolumeProfile* default_profile = nullptr;
        // 実行中に Default Profile が差し替わるとき（DocPatch）の引き先。あれば default_profile
        // より先に使う。
        std::function<const VolumeProfile*()> default_profile_provider;
        // エンティティの GUID から名前を返す（カメラと Volume の名前。無いときは空の文字）。RenderScene
        // は名前の文字列を 持たない（毎フレームの確保を避ける）ので、パネルが値を書くときだけ引く。null
        // でもよい。パネルは一定の間隔で呼ぶので、文字列を作らずに、エンティティが持つ名前をそのまま指して返す
        // （返した文字は、パネルが値を書き終わるまで有効にしておく）。
        std::function<std::string_view(const Guid&)> entity_name;
        std::function<void()> on_definition_changed;
    };

    // 渡したものは、解除（空の VolumeDebugPanelSource を渡す）まで生かしておく。メインスレッドだけで呼ぶ。
    void SetVolumeDebugPanelSource(VolumeDebugPanelSource source);
}
