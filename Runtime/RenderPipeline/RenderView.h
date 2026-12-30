#pragma once

#include <cstdint>
#include <optional>

#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderHardwareInterface
{
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    struct TemporalHistory;
    struct UiDrawList;
    class ParticleMaterialCache;

    // 1 つのビューの描画の入力（Scene View、Game View、ヘッドレスで同じ形）。
    struct RenderView
    {
        // 描くカメラ。無いときは、深度のクリアだけをする。
        std::optional<Camera> camera;
        // 前のフレームのカメラ（モーションベクトル用）。無いときは camera と同じ。
        // 無いフレーム（最初のフレーム、カメラの切り替え）は、TAA の履歴を捨てる。
        std::optional<Camera> previous_camera;
        // 出力の大きさ。深度のテクスチャと同じ。
        uint32_t width = 0;
        uint32_t height = 0;
        // 深度とステンシル（Texture::CreateDepthStencil）。呼び出し側が持ち、描画のあとも Editor Overlay が使う。
        // DeferredRenderer が、最初に使うときに、シェーダから読む SRV（CreateDepthSrv）を作る。
        RenderHardwareInterface::Texture* depth = nullptr;
        // 描画モードとデバッグ表示（DebugViewSettings の、このビューの値）。
        DrawMode draw_mode = DrawMode::Shaded;
        DebugViewMode debug_view_mode = DebugViewMode::None;
        // true なら、Post / TAA パネルで有効にした露出のヒストグラムを重ねてよい（Scene View とヘッドレス。Game View は
        // false）。
        bool overlay_exposure_histogram = false;
        // true なら、登録された Render Feature（Toon Forward など）を足さない。Deferred Lighting 直後の Scene Color を
        // 確かめるテスト用。
        bool skip_render_features = false;
        // true なら、Scene Color にプリエクスポージャを掛けず（係数 1）、露出と Post Process のパスを足さない。
        // Reflection Probe の撮影用。撮った値は露出を掛けない輝度で持ち、使う側のライティングが掛ける。
        // メインのビューの露出の状態（適応の履歴）も書き換えない。出力のテクスチャには何も書かない。
        bool skip_exposure_and_post = false;
        // 既定は None（C++ で組むテストの RenderView の絵を変えないため）。
        AntiAliasingMode anti_aliasing = AntiAliasingMode::None;
        // このビューの TAA の履歴。持ち主は呼ぶ側（Scene View、Game View、ヘッドレスのビューがそれぞれ 1 つ持つ）。
        // 無いときは、anti_aliasing が TAA でも TAA を掛けない。
        TemporalHistory* temporal_history = nullptr;
        // 出力の大きさ（FR-RND-08）。0 なら width と height と同じ（アップスケールしない）。width と height
        // より大きければ、GBuffer から TAA の手前までを width x height（内部解像度）で描き、TAA の代わりに
        // アップスケーラ（TAAU）で出力の大きさにする。アップスケール中は temporal_history が要り、常にジッタを掛ける。
        uint32_t output_width = 0;
        uint32_t output_height = 0;
        // 重ねるゲーム内 UI。nullptr か空なら重ねない。持ち主は呼ぶ側で、グラフの実行の終わりまで変えない。
        // 位置は、出力の大きさ（アップスケール中は output_width x output_height）の px。
        const UiDrawList* ui = nullptr;
        // 真のときだけ、ui の World Space の UI を、半透明の物と一緒に Scene Color へ描く。
        // Main Camera で描くゲームの絵と、Scene View で真にする。
        bool draw_world_ui = false;
        // ui の px からクリップ空間への行列。nullptr なら、画面にそのまま重ねる。Scene View は、板の行列を渡す。
        // 持ち主は呼ぶ側で、Render の呼び出しのあいだだけ生かせばよい（登録のときに写す）。
        const Matrix4x4* ui_pixel_to_clip = nullptr;
        // 粒の材質の表。nullptr なら、このビューに粒を描かない。持ち主は呼ぶ側で、Render の呼び出しのあいだだけ
        // 生かせばよい（登録のときに引く）。
        ParticleMaterialCache* particle_materials = nullptr;

        [[nodiscard]] bool IsUpscaling() const noexcept
        {
            return output_width != 0 && output_height != 0 && (output_width != width || output_height != height);
        }
    };

    // RenderScene のカメラから、ビューを作る。
    [[nodiscard]] inline RenderView MakeRenderView(const RenderScene& scene, uint32_t width, uint32_t height,
                                                   RenderHardwareInterface::Texture* depth)
    {
        RenderView view;
        if (scene.camera)
        {
            view.camera = scene.camera->camera;
            view.previous_camera = scene.camera->previous_camera;
            view.anti_aliasing = scene.camera->anti_aliasing;
        }
        view.width = width;
        view.height = height;
        view.depth = depth;
        return view;
    }
}
