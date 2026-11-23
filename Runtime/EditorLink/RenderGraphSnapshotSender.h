#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "EditorLink/Protocol/Envelope.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/RenderGraphSnapshot.h"

namespace SDEngine::EditorLink
{
    // Render Graph Viewer（FR-DBG-04）へ、グラフの情報（RenderGraphSnapshot イベント）を送る（FR-RG-06）。
    // 毎フレーム Update に Compile 済みのグラフを渡す。GetStructureHash を前のフレームと比べ、構成が変わったときだけ
    // CaptureSnapshot して送る（Q-DBG-02）。SetRenderGraphLive で Paused にされたあいだは、構成が変わっても送らない。
    // Paused にしたときと Live に戻したときは、そのときの情報を 1 回送る。メインスレッドだけで使う。
    // 送る先は関数で受け取るので、接続が無くてもテストできる。
    class RenderGraphSnapshotSender
    {
      public:
        using SendFunction = std::function<void(const Envelope&)>;

        explicit RenderGraphSnapshotSender(SendFunction send);

        // SetRenderGraphLive なら処理して true。ほかのメッセージは何もせず false。壊れた本文は、ログを書いて捨てる。
        bool HandleMessage(const Envelope& envelope);

        // メインループから毎フレーム呼ぶ。graph は Compile のあとのもの。送ったら true。
        bool Update(const RenderGraph::RenderGraph& graph);

        [[nodiscard]] bool IsLive() const noexcept;

        // 送ったときにログへ書く 1 行。UI 自動化が、ランタイムのパス名の並びをここから読む。
        // 形: "Render Graph のスナップショットを送った:
        // パス=GBuffer,Lighting,Output"（登録の順。カリングされたパスも含む）。
        [[nodiscard]] static std::string FormatLogLine(const RenderGraph::RenderGraphSnapshot& snapshot);

        static constexpr const char* LOG_LINE_PREFIX = "Render Graph のスナップショットを送った: パス=";

      private:
        SendFunction send;
        std::optional<uint64_t> last_hash;
        bool live = true;
        // Live の切り替えで 1 回送る印。
        bool send_requested = false;
    };
}
