#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/GameViewLayout.h"
#include "Scene/UI/UiInputRect.h"
#include "RenderPipeline/RenderScene.h"
#include "Scene/UI/UiScreenSize.h"

namespace SDEngine::App
{
    // 単体の窓に描くもの。
    enum class FrameContent
    {
        Scene,
        // 背景の色でクリアするだけ。
        Black,
        Triangle
    };

    struct FrameContentInput
    {
        bool is_player = false;
        bool has_editor = false;
        // glTF の表示でなく、scene_view がある。
        bool can_draw_scene = false;
        bool has_camera = false;
        bool has_meshes = false;
        // 描く Image か Text が 1 つ以上ある。
        bool has_ui = false;
    };

    // GPU を使わずに決める（単体テストで確かめるため、記録の処理から分けてある）。
    [[nodiscard]] FrameContent ChooseFrameContent(const FrameContentInput& input);

    struct UiScreenSizeInput
    {
        // エディタの Game View の入れ物がある。
        bool has_game_surface = false;
        // Game View が開いていなければ空。
        std::optional<RenderPipeline::GameViewLayout> game_view;
        // 窓のバックバッファの大きさ。
        Scene::UiScreenSize back_buffer;
        // 最後に選んだ大きさ。
        Scene::UiScreenSize last;
    };

    // UI を置く画面の大きさ。エディタでは Game View の描く大きさ、ほかは窓のバックバッファの大きさ。
    // Game View が閉じているときと、大きさが 0 のときは、最後の大きさを保つ（UI が潰れないため）。
    [[nodiscard]] Scene::UiScreenSize ChooseUiScreenSize(const UiScreenSizeInput& input);

    // 入力の座標の中で、UI を置く画面を出している範囲。Game View の子ウィンドウの中の、絵の四角。
    // Game View が無いとき（プレイヤー、ヘッドレス）は 0 で、入力の座標が画面の px と同じになる。
    [[nodiscard]] Scene::UiInputRect ChooseUiInputRect(const std::optional<RenderPipeline::GameViewLayout>& game_view);

    // World Space の UI を、ゲームの絵に描くか。camera は、その絵を描くカメラ。
    // Main Camera で描く絵だけ真。カメラが無いとき、Main Camera の代わりのカメラのときは偽。
    // is_scene_view は、UI を板として出す検証の絵のとき真で、結果は偽。エディタの Scene View は IsSceneUiShown
    // で決める。
    [[nodiscard]] bool ShouldDrawWorldUi(const std::optional<RenderPipeline::RenderCamera>& camera, bool is_scene_view);

    // Scene View に UI を描き、クリックで選ばせる表示か。Shaded でデバッグ表示が無いときだけ真。
    // ほかの表示では UI が見えないので、選ばせない。
    [[nodiscard]] bool IsSceneUiShown(RenderPipeline::DrawMode draw_mode,
                                      RenderPipeline::DebugViewMode debug_view_mode);

    // Game View の状態（メインカメラの名前と、UI を置く画面の大きさ）を、エディタに送り直すか。
    // sent が偽（まだ送っていない、子ウィンドウが付け直された）か、送った値と違えば真。
    [[nodiscard]] bool NeedsGameViewState(bool sent, std::string_view name, std::string_view sent_name,
                                          Scene::UiScreenSize screen, Scene::UiScreenSize sent_screen);
} // namespace SDEngine::App
