#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Result.h"

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class Device;
    class TimestampQuery;
}

namespace SDEngine::RenderGraph
{
    struct PassTiming
    {
        std::string name;
        double milliseconds = 0.0;
    };

    // パスごとと、フレームの最初と最後の GPU のタイムスタンプ（FR-RG-05）。フレームを持つ側が 1 つ持つ。
    // 呼ぶ順番は、BeginFrame、（RenderGraph::Execute が BeginPass / EndPass を呼ぶ）、EndFrame。
    // 結果は frame_count フレーム遅れて読める。BeginFrame が、これから使う区画の前の結果を読む。
    // frame_count は FrameResources と同じにする（FrameResources::BeginFrame が GPU の完了を待ってから使い回すため）。
    class GpuTimer
    {
      public:
        // 1 フレームで測れるパスの数の上限。足りなければ Check で止める。
        static constexpr uint32_t MAX_PASS_COUNT = 1024;

        [[nodiscard]] static Result<std::unique_ptr<GpuTimer>> Create(RenderHardwareInterface::Device& device,
                                                                      uint32_t frame_count);

        ~GpuTimer();
        GpuTimer(const GpuTimer&) = delete;
        GpuTimer& operator=(const GpuTimer&) = delete;

        // フレームの最初の命令の前に呼ぶ。
        [[nodiscard]] Result<void> BeginFrame(RenderHardwareInterface::CommandList& commands);
        // フレームの最後の命令（Present のためのバリアの後）に呼ぶ。解決も記録する。
        void EndFrame(RenderHardwareInterface::CommandList& commands);
        // パスの始まりと終わり。BeginFrame と EndFrame のあいだで、組で呼ぶ。
        void BeginPass(RenderHardwareInterface::CommandList& commands, std::string_view name);
        void EndPass(RenderHardwareInterface::CommandList& commands);

        // 最後に EndFrame したフレームの結果を、今読む。そのフレームを GPU が終えてから呼ぶ（ExecuteAndWait
        // のあとなど）。
        [[nodiscard]] Result<void> CollectLatest();

        // 最新の読めた結果。次の BeginFrame か CollectLatest を呼ぶまで有効。
        [[nodiscard]] std::span<const PassTiming> GetPassTimings() const noexcept;
        [[nodiscard]] double GetFrameMilliseconds() const noexcept;
        // GetPassTimings の値のフレームの番号（BeginFrame の呼び出しの通し番号。1 から。まだ読めていなければ 0）。
        [[nodiscard]] uint64_t GetTimingsFrame() const noexcept;
        // 最後に BeginFrame したフレームの番号。
        [[nodiscard]] uint64_t GetRecordedFrame() const noexcept;
        [[nodiscard]] uint64_t GetFrequency() const noexcept;

      private:
        GpuTimer();

        // フレームごとの区画。名前は、読めるまでのあいだ（グラフが空になったあと）も残すために持つ。
        struct Slot
        {
            uint64_t frame = 0;
            uint32_t pass_count = 0;
            bool is_pending = false;
            std::vector<std::string> pass_names;
        };

        [[nodiscard]] Result<void> ReadSlot(uint32_t slot_index);

        std::unique_ptr<RenderHardwareInterface::TimestampQuery> query;
        std::vector<Slot> slots;
        std::vector<uint64_t> ticks;
        std::vector<PassTiming> timings;
        double frame_milliseconds = 0.0;
        uint64_t timings_frame = 0;
        uint64_t frame_counter = 0;
        uint32_t current_slot = 0;
        bool is_pass_open = false;
        bool is_frame_open = false;
    };
}
