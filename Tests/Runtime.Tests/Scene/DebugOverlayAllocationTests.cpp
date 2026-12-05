#include <array>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>

#include "Common/AllocationCounter.h"
#include "Core/DebugPanel.h"
#include "RenderPipeline/ImGui/DebugOverlay.h"

// ゲーム画面のオーバーレイを出したままの定常状態で、ヒープを確保しないこと。
// operator new と ImGui の確保（SetAllocatorFunctions）の両方を数える。
namespace
{
    using SDEngine::DebugPanelBuilder;
    using SDEngine::DebugValueWriter;
    using SDEngine::RenderPipeline::DebugOverlay;

    constexpr int WARMUP_FRAMES = 60;
    constexpr int MEASURE_FRAMES = 600;

    uint64_t g_imgui_allocations = 0;
    int g_write_count = 0;
    int g_allocating_write_count = 0;

    void* CountingAlloc(size_t size, void* user_data)
    {
        static_cast<void>(user_data);
        ++g_imgui_allocations;
        return std::malloc(size);
    }

    void CountingFree(void* ptr, void* user_data)
    {
        static_cast<void>(user_data);
        std::free(ptr);
    }

    // 読み取り専用の値、表、グラフ、Float、Enum を持ち、読まれるたびに値が変わるパネル。
    // 値は、確保しない書き方（数、SetText、SetFormat、BeginTable、SetLineGraph）だけで書く。
    class SteadyPanel final : public SDEngine::IDebugPanel
    {
      public:
        void Describe(DebugPanelBuilder& builder) override
        {
            constexpr std::array<std::string_view, 2> MODES = {"Off", "On"};
            builder.SetName("Steady");
            builder.AddEnum("mode", "Mode", MODES);
            builder.AddFloat("scale");
            builder.AddReadOnlyValue("frame", "int");
            builder.AddReadOnlyValue("total", "string");
            builder.AddTable("rows", {{.name = "name", .ftype = "string"}, {.name = "ms", .ftype = "float"}});
            builder.AddLineGraph("history", 4);
        }

        void WriteValues(DebugValueWriter& writer) override
        {
            ++g_write_count;
            const auto value = static_cast<float>(g_write_count);
            const std::array<float, 4> history = {value, value + 1.0f, value + 2.0f, value + 3.0f};
            if (writer.CanAllocate())
            {
                ++g_allocating_write_count;
            }
            writer.SetText("mode", "On");
            writer.Set("scale", value * 0.5f);
            writer.Set("frame", g_write_count);
            writer.SetFormat("total", "{} ms（フレーム {} / {}）", SDEngine::DebugFixed{value}, g_write_count,
                             1234567890123ULL);
            writer.BeginTable("rows");
            writer.AddTextCell("shadow pass with a name longer than the small string buffer");
            writer.AddCell(value);
            writer.EndRow();
            writer.AddTextCell("lit");
            writer.AddCell(value * 2.0f);
            writer.EndRow();
            writer.SetLineGraph("history", history);
        }
    };

    // ImGui の確保関数を数えるものに差し替え、コンテキストを作る。消すときに元へ戻す。
    struct CountingImGuiScope
    {
        CountingImGuiScope()
        {
            ImGui::GetAllocatorFunctions(&this->alloc, &this->free, &this->user_data);
            ImGui::SetAllocatorFunctions(CountingAlloc, CountingFree, nullptr);
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
            io.Fonts->AddFontDefault();
            io.DisplaySize = ImVec2(1280.0f, 720.0f);
            io.DeltaTime = 1.0f / 60.0f;
        }
        ~CountingImGuiScope()
        {
            ImGui::DestroyContext();
            ImGui::SetAllocatorFunctions(this->alloc, this->free, this->user_data);
        }
        CountingImGuiScope(const CountingImGuiScope&) = delete;
        CountingImGuiScope& operator=(const CountingImGuiScope&) = delete;

        ImGuiMemAllocFunc alloc = nullptr;
        ImGuiMemFreeFunc free = nullptr;
        void* user_data = nullptr;
    };

    void RunFrame(DebugOverlay& overlay)
    {
        overlay.BeforeFrame(1280, 720);
        ImGui::NewFrame();
        overlay.DrawWindows();
        ImGui::Render();
    }
}

TEST_CASE("overlay steady state re-reads values at an interval and allocates nothing for 600 frames")
{
    CountingImGuiScope scope;
    g_write_count = 0;
    g_allocating_write_count = 0;
    const std::vector<SDEngine::DebugPanelEntry> entries = {SDEngine::MakeDebugPanelEntry<SteadyPanel>()};
    SDEngine::DebugPanels panels(entries);
    DebugOverlay overlay(panels);
    overlay.SetVisible(true);

    for (int i = 0; i < WARMUP_FRAMES; ++i)
    {
        RunFrame(overlay);
    }
    REQUIRE(g_write_count > 0);

    const uint64_t new_before = SDEngine::Tests::GetThreadAllocationCount();
    const uint64_t imgui_before = g_imgui_allocations;
    const int writes_before = g_write_count;
    const int allocating_writes_before = g_allocating_write_count;
    for (int i = 0; i < MEASURE_FRAMES; ++i)
    {
        RunFrame(overlay);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - new_before == 0);
    CHECK(g_imgui_allocations - imgui_before == 0);
    // 定常状態でも値を一定の間隔で読み直す（600 フレーム = 10 秒なので、何度も読む）。
    // そのあいだ、パネルには確保しない書き方だけを求める。
    CHECK(g_write_count >= writes_before + 10);
    CHECK(g_allocating_write_count == allocating_writes_before);
}
