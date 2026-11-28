#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;

    enum class GpuMarkerKind : uint8_t
    {
        Begin,
        End,
    };

    // End の name は空。
    struct GpuMarkerRecord
    {
        GpuMarkerKind kind = GpuMarkerKind::Begin;
        std::string name;
    };

    // PIX のマーカーのラッパ。呼び出しを、PIX の有無にかかわらず CPU にも記録する（テストと Render Graph
    // 情報のデバッガ連携が使う）。 記録の枠は使い回し、毎フレームの始めに ClearRecords()
    // で空にする（定常状態で確保しない）。
    class GpuMarkers
    {
      public:
        GpuMarkers();

        void Begin(CommandList& commands, std::string_view name);
        void End(CommandList& commands);

        // 次の ClearRecords か Begin / End を呼ぶまで有効。
        [[nodiscard]] std::span<const GpuMarkerRecord> GetRecords() const noexcept;
        void ClearRecords() noexcept;

      private:
        // 枠は壊さずに数だけ戻す（std::string の容量を、次のフレームで使うため）。
        std::vector<GpuMarkerRecord> records;
        uint32_t record_count = 0;
    };
}
