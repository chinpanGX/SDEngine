#include <array>
#include <string_view>

#include "Core/DebugPanel.h"

// 受け入れ条件 2（FR-DBG-01）。テスト専用のダミーのパネル。パネルを足すのに、このファイル 1 つだけで足りる
// （.vcxproj の 1 行は数えない。D-EDT-17）。ほかのファイルは、このダミーの型を知らない（名前 "Dummy" で引く）。
namespace
{
    class DummyDebugPanel final : public SDEngine::IDebugPanel
    {
      public:
        void Describe(SDEngine::DebugPanelBuilder& builder) override
        {
            builder.SetName("Dummy");
            builder.AddFloat("exposure", {.min = 0.0f, .max = 4.0f});
            builder.AddButton("reset");
            builder.AddLineGraph("history", /*length=*/8);
        }

        void WriteValues(SDEngine::DebugValueWriter& writer) override
        {
            writer.Set("exposure", this->exposure);
            std::array<float, 8> points{};
            for (uint32_t i = 0; i < points.size(); ++i)
            {
                points[i] = static_cast<float>(i) * 0.5f;
            }
            writer.SetLineGraph("history", points);
        }

        bool SetWidget(std::string_view widget_id, const nlohmann::json& value) override
        {
            if (widget_id != "exposure" || !value.is_number())
            {
                return false;
            }
            this->exposure = value.get<float>();
            return true;
        }

        bool Invoke(std::string_view widget_id) override
        {
            if (widget_id != "reset")
            {
                return false;
            }
            this->exposure = 1.0f;
            return true;
        }

      private:
        float exposure = 1.0f;
    };

    SDENGINE_DEBUG_PANEL(DummyDebugPanel);
}
