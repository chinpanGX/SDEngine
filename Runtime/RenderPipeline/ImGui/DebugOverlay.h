#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "Core/DebugPanel.h"
#include "Core/Input.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderPipeline/ImGui/DebugOverlayLayout.h"

namespace SDEngine::RenderPipeline
{
    // ゲーム画面に重ねる Rendering Debugger。登録のパネルごとに ImGui のウィンドウを 1 つ描く。
    // 値の変更は ApplyDebugSetWidget / ApplyDebugInvoke を通し、エディタからの変更と同じ登録の値を変える。
    // 値は 2 通りに読み直す。表示の切り替え、定義の変更、値の変更（DebugPanels::GetValueRevision）の直後は、
    // 確保してよい読み直しですべての値を読む。表示中は一定の間隔で、確保しない書き方の値
    // （数、SetText、SetFormat、BeginTable、SetLineGraph）だけを読み直すので、定常状態ではヒープを確保しない。
    // 「Volume」パネルの表も、型ごとに登録した確保しない書き方で文字にして、間隔の読み直しで書く。
    // 呼ぶのはメインスレッドだけ。
    class DebugOverlay final : public IImGuiClient
    {
      public:
        explicit DebugOverlay(DebugPanels& panels);

        [[nodiscard]] bool IsVisible() const;
        void SetVisible(bool shown);

        // Game View の入力を振り分ける（play の中身は捨てる）。Ctrl+Backspace で表示を切り替え、切り替えたら true。
        // 表示中は ImGui に渡す分をためる。ImGui が入力を取っているあいだ（前のフレームの WantCaptureKeyboard と
        // WantCaptureMouse）は、その種類の入力を play に入れない。日本語入力から来た文字と変換中の文字は、
        // いつも play に入れる。
        bool FilterInput(std::span<const InputEvent> events, std::vector<InputEvent>& play);

        // 前のフレームの ImGui が、キーボードを取っているか。真の間は、日本語入力を無効にする。
        [[nodiscard]] bool WantsKeyboard() const;

        // ためた入力を ImGuiIO に渡す（ImGui の NewFrame の前）。
        void BeforeFrame(uint32_t width, uint32_t height) override;
        void Draw(const RenderScene& scene, uint32_t width, uint32_t height) override;

        // Draw の中身。ImGui の NewFrame と Render のあいだで呼ぶ。
        void DrawWindows();

        // 要素 1 つの、最後に読んだ値。種類に合う欄だけを使う（.cpp の読み取りの関数が使うので public）。
        struct CachedValue
        {
            bool flag = false;
            int32_t integer = 0;
            float number = 0.0f;
            int32_t enum_index = -1;
            std::string text;
            std::vector<float> points;
            // Table のセル（行優先。列の数は max(1, columns.size())）。
            std::vector<std::string> cells;
            uint32_t row_count = 0;
            bool has_value = false;
        };

      private:
        // can_allocate が false なら、パネルは確保しない書き方の値だけを書く（一定の間隔の読み直し）。
        void Refresh(bool can_allocate);
        void DrawElement(const DebugOverlayElement& element, CachedValue& value);

        DebugPanels& panels;
        DebugOverlayLayout layout;
        // layout.panels と同じ並び。
        std::vector<std::vector<CachedValue>> values;
        std::vector<InputEvent> pending_input;
        // 最後に読み直したときの panels.GetValueRevision()。
        uint32_t read_value_revision = 0;
        // 最後に読み直してからの時間（秒）。
        float since_refresh_seconds = 0.0f;
        bool refresh_requested = true;
        bool visible = false;
        bool focus_requested = false;
        bool release_requested = false;
        bool want_keyboard = false;
        bool want_mouse = false;
    };
}
