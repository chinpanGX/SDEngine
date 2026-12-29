#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Core/Result.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/SwapChain.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/GameViewLayout.h"
#include "Runtime/App/DebugTools.h"
#include "Runtime/App/EditorConnection.h"
#include "Runtime/App/GraphicsContext.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/App/SceneViewTools.h"
#include "Runtime/App/TextInputBridge.h"
#include "Runtime/CommandLine.h"
#include "Scene/UI/UiScreenSize.h"

namespace SDEngine::App
{
    using FrameClock = std::chrono::steady_clock;

    // メインループが 1 フレームのあいだ使うもの。部品は参照で持つ（持ち主は RunApp）。
    // std::optional<int32_t> を返す関数は、値があれば、その終了コードで終える。
    struct FrameContext
    {
        const CommandLineOptions& options;
        SceneSource& scene;
        EditorConnection& connection;
        GraphicsContext& graphics;
        SceneViewTools& view_tools;
        DebugTools& debug;
        SceneRender& render;

        uint32_t frame = 0;
        FrameClock::time_point previous_frame = FrameClock::now();
        // エディタに接続を断られたとき（HelloReject）に入る。後片付けをして、この終了コードで終わる。
        std::optional<int32_t> exit_request;
        // HDR Output の切り替えに失敗したスワップチェーンと色空間。同じ警告をくり返さない。
        RenderHardwareInterface::SwapChain* hdr_failed_target = nullptr;
        RenderHardwareInterface::OutputColorSpace hdr_failed_space = RenderHardwareInterface::OutputColorSpace::Sdr;
        // 1 フレームのあいだだけ持つもの。
        std::vector<std::string> reloaded_guids;
        bool capture_in_flight = false;
        // 配ったゲームとして動いている（player.json で起動した）。窓には、シーンか黒だけを描く。
        bool is_player = false;
        // 描くカメラが無い警告を書いたか。毎フレームくり返さない。
        bool missing_camera_logged = false;
        // 最後に選んだ UI の画面の大きさ。毎フレーム Scene に入れる（全体送りで Scene が替わっても消えないため）。
        Scene::UiScreenSize ui_screen_size;
        // 描画の履歴を最後に捨てたときの、シーンの切り替えの回数。
        uint32_t seen_switch_count = 0;
        // 文字の入力の頼みを、最後に渡した窓と、その頼み。
        TextInputBridge text_input_bridge;

        RenderHardwareInterface::SwapChain& ActiveSwapChain()
        {
            return view_tools.ActiveSwapChain(*graphics.swap_chain);
        }
    };

    // メインループ。値があれば、その終了コードで終える。
    std::optional<int32_t> RunFrameLoop(FrameContext& context);

    // フレームの先頭: エディタのメッセージの処理、Render Pipeline Asset の変更の反映。true なら、ループを終える。
    bool ReceiveEditorCommands(FrameContext& context, FrameClock::time_point frame_start);

    // Render Pipeline Asset の変更（Shadows、Default Volume Profile）と HDR Output を反映する。FrameSetup.cpp。
    void ApplyPipelineAssetChange(FrameContext& context);

    // シーンを描くもの（Deferred、マテリアルの表、グラフのプール、簡易描画、深度）を scene_view に作る。
    // 値があれば、その終了コードで終える。FrameSetup.cpp。
    std::optional<int32_t> CreateSceneRenderer(FrameContext& context, RenderHardwareInterface::Texture& back_buffer);

    // 文字を入力する部品の頼み（日本語入力を使うか、候補の窓の位置）を、ゲームを見せている窓に渡す。
    // 部品がこのフレームに書いた頼みを渡すので、システムを回したあとに呼ぶ。FrameSetup.cpp。
    void SendTextInput(FrameContext& context);
    // システムの実行と、Scene View のカメラの取り出し。
    void UpdateScene(FrameContext& context);

    // コマンドの記録（クリア、Scene View、キャプチャ、遅れの測定）。FrameRecord.cpp。
    std::optional<int32_t> RecordFrame(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                                       RenderHardwareInterface::Texture& back_buffer);

    // CaptureFrame の依頼が view_id のビューのものなら、描き終えた絵を読み戻しのバッファに写す。FrameRecord.cpp。
    void RecordCapture(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                       RenderHardwareInterface::Texture& target, int32_t view_id);

    // Game View の描く大きさと、絵を出す範囲。Game View の入れ物が無いか、つながっていなければ空。
    // GameViewRecord.cpp。
    [[nodiscard]] std::optional<RenderPipeline::GameViewLayout> GetGameViewLayout(FrameContext& context);

    // Game View の記録。RecordFrame が呼ぶ。GameViewRecord.cpp。
    std::optional<int32_t> DrawGameView(FrameContext& context, RenderHardwareInterface::CommandList& commands);

    // 記録のあとの仕上げ（Present、AssetReloaded、PIX、読み戻し、統計）。値があれば、その終了コードで終える。
    std::optional<int32_t> FinishFrame(FrameContext& context, RenderHardwareInterface::SwapChain& output,
                                       Result<void> recorded, FrameClock::time_point frame_start);
} // namespace SDEngine::App
