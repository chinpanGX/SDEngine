#pragma once

#include <chrono>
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
    // ゲーム画面に重ねる Rendering Debugger（FR-DBG-12）。登録のパネルごとに ImGui のウィンドウを 1 つ描く。
    // 値の変更は ApplyDebugSetWidget / ApplyDebugInvoke を通し、エディタからの変更と同じ登録の値を変える。
    // 値は REFRESH_INTERVAL ごとと変更の直後にだけ読み直し、そのほかのフレームはヒープを確保しない（NFR-11）。
    // 呼ぶのはメインスレッドだけ。
    class DebugOverlay final : public IImGuiClient
    {
      public:
        // 値を読み直す間隔（エディタへ値を送る間隔と同じ 5 Hz）。
        static constexpr std::chrono::milliseconds REFRESH_INTERVAL{200};

        explicit DebugOverlay(DebugPanels& panels);

        [[nodiscard]] bool IsVisible() const;
        void SetVisible(bool shown);

        // Game View の入力を振り分ける（play の中身は捨てる）。Ctrl+Backspace で表示を切り替え、切り替えたら true。
        // 表示中は ImGui に渡す分をためる。ImGui が入力を取っているあいだ（前のフレームの WantCaptureKeyboard と
        // WantCaptureMouse）は、その種類の入力を play に入れない。
        bool FilterInput(std::span<const InputEvent> events, std::vector<InputEvent>& play);

        // ためた入力を ImGuiIO に渡す（ImGui の NewFrame の前）。
        void BeforeFrame(uint32_t width, uint32_t height) override;
        void Draw(const RenderScene& scene, uint32_t width, uint32_t height) override;

        // Draw の中身。ImGui の NewFrame と Render のあいだで呼ぶ。テストは時刻を渡す。
        void DrawWindows(std::chrono::steady_clock::time_point now);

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
        void Refresh();
        void DrawElement(const DebugOverlayElement& element, CachedValue& value);

        DebugPanels& panels;
        DebugOverlayLayout layout;
        // layout.panels と同じ並び。
        std::vector<std::vector<CachedValue>> values;
        std::vector<InputEvent> pending_input;
        std::chrono::steady_clock::time_point next_refresh{};
        bool refresh_requested = true;
        bool visible = false;
        bool focus_requested = false;
        bool release_requested = false;
        bool want_keyboard = false;
        bool want_mouse = false;
    };
}
