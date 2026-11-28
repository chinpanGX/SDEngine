#pragma once

#include <chrono>
#include <functional>
#include <span>
#include <vector>

#include "Core/Input.h"
#include "Core/Math.h"
#include "EditorLink/InputInjector.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/SceneCameraController.h"
#include "EditorLink/ViewOptions.h"
#include "RenderPipeline/GameViewLayout.h"
#include "EditorLink/ShortcutFilter.h"

namespace SDEngine::EditorLink
{
    struct ViewCameraServiceOptions
    {
        // --test-mode。true のとき、InjectInput を受け付け、フレームの時間でのカメラの移動をやめる
        // （移動は InjectInput の Advance だけで進める。テストが、移動量を CPU の式と 1e-4 以内で比べるため）。
        bool test_mode = false;
    };

    // Scene View のカメラの持ち主（FR-SV-03）。入力（子ウィンドウの Win32 の入力と InjectInput は同じ InputQueue
    // に入る）を SceneCameraController に渡し、SetViewOptions、SetViewCamera、FocusSelection、QueryViewCamera
    // を受け、ViewCamera と、ShortcutFilter が分けたショートカットの Shortcut を送る。ウィンドウも GPU
    // も使わないので、--null-render でも同じように動く。メインスレッドで使う。
    // Game View の設定（FR-GV-01。SetViewOptions の view_id が GAME_VIEW_ID のもの）。
    struct GameViewOptions
    {
        bool show_stats = false;
        RenderPipeline::GameViewAspect aspect = RenderPipeline::GameViewAspect::Free;
        RenderPipeline::GameViewResolution resolution = RenderPipeline::GameViewResolution::Panel;
    };

    class ViewCameraService
    {
      public:
        using SendFunction = std::function<void(const Envelope&)>;
        // 選択物の箱（空なら FocusSelection は何もしない）。
        using SelectionBoundsFunction = std::function<Bounds()>;
        using Clock = std::chrono::steady_clock;
        // 取り出した入力 1 件ごとに、カメラに渡す前に呼ぶ（クリック選択 Picking
        // が、同じ入力からクリックを見つける。FR-SV-04）。
        using InputObserver = std::function<void(const InputEvent&)>;

        ViewCameraService(ViewCameraServiceOptions options, SendFunction send,
                          SelectionBoundsFunction selection_bounds);

        // InjectInput、SetViewOptions、SetViewCamera、FocusSelection、QueryViewCamera なら処理して true。ほかは何もせず
        // false。
        bool HandleMessage(const Envelope& envelope);

        // フレームの先頭（メッセージを処理したあと）で呼ぶ。たまった入力を処理し、右ドラッグ中の移動を進め、
        // 変わっていれば ViewCamera を送る（10 Hz まで。止まったら最後の値）。
        void Update(float delta_seconds, Clock::time_point now);

        void SetInputObserver(InputObserver observer)
        {
            this->input_observer = std::move(observer);
        }

        [[nodiscard]] InputQueue& GetInputQueue() noexcept
        {
            return this->queue;
        }

        // Game View の入力（FR-PLAY-01）。子ウィンドウの入力と、view_id が GAME_VIEW_ID の InjectInput が入る。
        // Scene View の入力（GetInputQueue）とは混ぜない。
        [[nodiscard]] InputQueue& GetGameInputQueue() noexcept
        {
            return this->game_queue;
        }
        // たまった Game View の入力を取り出す。返す範囲は、次に呼ぶまで有効。メインスレッドで、フレームに 1 回呼ぶ。
        [[nodiscard]] std::span<const InputEvent> DrainGameInput();
        [[nodiscard]] SceneCameraController& GetCamera() noexcept
        {
            return this->camera;
        }
        [[nodiscard]] const SceneCameraController& GetCamera() const noexcept
        {
            return this->camera;
        }

        // SetViewOptions の Gizmos の値（FR-SV-06）。毎フレーム、グリッドとアイコンの描画に渡す。
        [[nodiscard]] const ViewOptions& GetViewOptions() const noexcept
        {
            return this->view_options;
        }

        [[nodiscard]] const GameViewOptions& GetGameViewOptions() const noexcept
        {
            return this->game_view_options;
        }

        // 描画モードとデバッグ表示（FR-SV-08。ビューごと）。描画の前に、RenderView に載せる。
        [[nodiscard]] const RenderPipeline::DebugViewSettings& GetDebugViewSettings() const noexcept
        {
            return this->debug_view_settings;
        }
        [[nodiscard]] RenderPipeline::DebugViewSettings& GetDebugViewSettings() noexcept
        {
            return this->debug_view_settings;
        }

        [[nodiscard]] QueryViewCameraResult AnswerQuery() const;

        // ViewCamera を送る間隔の下限（10 Hz）。
        static constexpr std::chrono::milliseconds SEND_INTERVAL{100};

      private:
        void DrainInput();
        void SendViewCameraIfChanged(Clock::time_point now);
        void SendRenderModeIfChanged();
        void Emit(const Envelope& envelope) const;

        ViewCameraServiceOptions options;
        SendFunction send;
        SelectionBoundsFunction selection_bounds;
        InputObserver input_observer;
        InputQueue queue;
        InputInjector injector;
        InputQueue game_queue;
        InputInjector game_injector;
        ShortcutFilter shortcut_filter;
        SceneCameraController camera;
        ViewOptions view_options;
        GameViewOptions game_view_options;
        RenderPipeline::DebugViewSettings debug_view_settings;
        std::vector<InputEvent> drained;
        std::vector<InputEvent> game_drained;
        uint64_t sent_revision = 0;
        // 描画モードとデバッグ表示（debug_view_settings）で、エディタへ送った版。Rendering
        // Debugger（FR-DBG-07）の変更を伝える。
        uint64_t sent_render_mode_revision = 0;
        bool has_sent = false;
        Clock::time_point last_sent;
    };
}
