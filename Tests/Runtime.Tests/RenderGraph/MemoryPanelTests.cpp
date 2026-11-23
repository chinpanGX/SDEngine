#include <array>
#include <string>

#include <D3D12MemAlloc.h>
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/DebugPanel.h"
#include "RenderGraph/MemoryPanel.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/MemoryAllocator.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    namespace Rg = SDEngine::RenderGraph;
}

TEST_CASE("the Memory panel is registered with five read-only values")
{
    const nlohmann::json definition = SDEngine::WriteDebugPanelDefinition("Memory");
    REQUIRE(definition.is_object());
    const nlohmann::json& widgets = definition["widgets"];
    REQUIRE(widgets.size() == 5);
    for (const nlohmann::json& widget : widgets)
    {
        CHECK(widget["widget"] == "readonly");
    }
    CHECK(widgets[0]["name"] == "local_usage");
    CHECK(widgets[4]["name"] == "aliasing_savings");
}

TEST_CASE("MiB text has one decimal place")
{
    CHECK(Rg::FormatMebibytes(0) == "0.0 MiB");
    CHECK(Rg::FormatMebibytes(1024 * 1024) == "1.0 MiB");
    CHECK(Rg::FormatMebibytes(1024 * 1024 * 3 / 2) == "1.5 MiB");
    CHECK(Rg::FormatMebibytes(4ull * 1024 * 1024 * 1024) == "4096.0 MiB");
}

// FR-DBG-05: パネルが書く値が、同じ時点の D3D12MA の統計と一致する。
TEST_CASE("the Memory panel writes the D3D12MA statistics of the same moment")
{
    auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    auto heap = Rhi::DescriptorHeap::Create(**device);
    REQUIRE(heap.has_value());
    auto pool = Rg::TransientResourcePool::Create(**device, **heap);
    REQUIRE(pool.has_value());
    auto buffer = Rhi::Buffer::Create(**device, {.size_bytes = 4 * 1024 * 1024});
    REQUIRE(buffer.has_value());
    const std::array<Rg::TextureDesc, 2> descs = {
        Rg::TextureDesc{.width = 1024, .height = 1024, .format = Rhi::Format::Rgba8Unorm},
        Rg::TextureDesc{.width = 1024, .height = 1024, .format = Rhi::Format::Rgba8Unorm}};
    const std::array<Rg::TransientLifetime, 2> lifetimes = {Rg::TransientLifetime{.first = 0, .last = 1},
                                                            Rg::TransientLifetime{.first = 2, .last = 3}};
    REQUIRE((*pool)->Prepare(descs, lifetimes).has_value());

    SDEngine::DebugPanels panels;
    SDEngine::IDebugPanel* panel = panels.Find("Memory");
    REQUIRE(panel != nullptr);

    SUBCASE("sources are set")
    {
        Rg::SetMemoryPanelSources(device->get(), pool->get());
        SDEngine::DebugValueWriter writer;
        panel->WriteValues(writer);
        // 間で確保が起きない（このスレッドだけが確保する）ので、直後に取った値と同じ。
        D3D12MA::Budget local = {};
        D3D12MA::Budget non_local = {};
        (*device)->GetMemoryAllocator().GetNativeAllocator().GetBudget(&local, &non_local);

        const nlohmann::json& values = writer.GetValues();
        CHECK(values["local_usage"] == Rg::FormatMebibytes(local.UsageBytes));
        CHECK(values["local_budget"] == Rg::FormatMebibytes(local.BudgetBytes));
        CHECK(values["non_local_usage"] == Rg::FormatMebibytes(non_local.UsageBytes));
        CHECK(values["non_local_budget"] == Rg::FormatMebibytes(non_local.BudgetBytes));
        CHECK(values["aliasing_savings"] == Rg::FormatMebibytes((*pool)->GetAliasingSavingsBytes()));
        Rg::SetMemoryPanelSources(nullptr, nullptr);
    }
    SUBCASE("without sources the panel writes nothing")
    {
        Rg::SetMemoryPanelSources(nullptr, nullptr);
        SDEngine::DebugValueWriter writer;
        panel->WriteValues(writer);
        CHECK(writer.GetValues().empty());
    }
    CHECK((*device)->GetDebugMessageCount() == 0);
}
