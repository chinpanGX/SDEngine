#pragma once

#include <cstdint>
#include <unordered_map>

#include "RenderPipeline/Debug/DrawMode.h"

namespace SDEngine::RenderPipeline
{
    // 今の描画モードとデバッグ表示（FR-SV-08）。ビューごと（viewId ごと）に持つ。Scene View のツールバーと
    // Rendering Debugger のどちらから変えても、同じ値を書き換える（Q-DBG-04）。値が変わったときだけ
    // GetRevision() を増やす。記録するスレッド 1 本から使う。
    class DebugViewSettings
    {
      public:
        // 設定の無いビューは、Shaded と None（既定の Lit）。
        [[nodiscard]] DrawMode GetDrawMode(int32_t view_id) const noexcept;
        [[nodiscard]] DebugViewMode GetDebugViewMode(int32_t view_id) const noexcept;

        // 値が変わったとき true（変わらないときは revision を増やさない）。
        bool SetDrawMode(int32_t view_id, DrawMode mode);
        bool SetDebugViewMode(int32_t view_id, DebugViewMode mode);

        [[nodiscard]] uint64_t GetRevision() const noexcept
        {
            return this->revision;
        }

      private:
        struct Entry
        {
            DrawMode draw_mode = DrawMode::Shaded;
            DebugViewMode debug_view_mode = DebugViewMode::None;
        };

        std::unordered_map<int32_t, Entry> entries;
        uint64_t revision = 0;
    };
}
