#include <cstdint>
#include <string_view>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/GpuMarkers.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;

    constexpr std::string_view PASS_NAMES[] = {"Opaque", "Transparent", "Post"};

    void RecordFrame(Rhi::GpuMarkers& markers, Rhi::CommandList& commands)
    {
        for (const std::string_view name : PASS_NAMES)
        {
            markers.Begin(commands, name);
            markers.End(commands);
        }
    }
}

// コマンドリストには記録するが、実行はしない。
TEST_CASE("GpuMarkers records Begin and End with the pass name")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto commands = Rhi::CommandList::Create(**device);
    REQUIRE(commands.has_value());
    REQUIRE((*commands)->Begin().has_value());

    Rhi::GpuMarkers markers;
    markers.Begin(**commands, "Opaque");
    markers.End(**commands);

    const auto records = markers.GetRecords();
    REQUIRE(records.size() == 2);
    CHECK(records[0].kind == Rhi::GpuMarkerKind::Begin);
    CHECK(records[0].name == "Opaque");
    CHECK(records[1].kind == Rhi::GpuMarkerKind::End);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("ClearRecords reuses the storage without allocating")
{
    // Debug Layer は、マーカーの文字列を自分で確保して持つので、数え上げの対象から外すために有効にしない。
    const auto device = Rhi::Device::Create({});
    REQUIRE(device.has_value());
    const auto commands = Rhi::CommandList::Create(**device);
    REQUIRE(commands.has_value());
    REQUIRE((*commands)->Begin().has_value());

    Rhi::GpuMarkers markers;
    RecordFrame(markers, **commands);
    CHECK(markers.GetRecords().size() == 6);

    markers.ClearRecords();
    CHECK(markers.GetRecords().empty());
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    RecordFrame(markers, **commands);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    CHECK(markers.GetRecords().size() == 6);
    CHECK(after - before == 0);
}
