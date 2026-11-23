#include "pch.h"

#include "Core/DebugPanel.h"

// 「Render Graph」パネル（FR-DBG-04）。Rendering Debugger の登録の仕組み（FR-DBG-01）に、このファイル 1 つで足す。
// Render Graph Viewer のウィジェット（renderGraphMatrix）を 1 つ持つ。グラフの情報は、パネルの値ではなく
// RenderGraphSnapshot イベント（FR-RG-06）で届くので、WriteValues は何も書かない。
// パスごとの GPU 時間の表（S-07 の Pass timings）は、FR-DBG-03 で同じパネルに足す。
namespace
{
    class RenderGraphPanel final : public SDEngine::IDebugPanel
    {
      public:
        void Describe(SDEngine::DebugPanelBuilder& builder) override
        {
            builder.SetName("Render Graph");
            builder.AddRenderGraphMatrix("graph");
        }

        void WriteValues(SDEngine::DebugValueWriter& writer) override
        {
            static_cast<void>(writer);
        }
    };

    SDENGINE_DEBUG_PANEL(RenderGraphPanel);
}
