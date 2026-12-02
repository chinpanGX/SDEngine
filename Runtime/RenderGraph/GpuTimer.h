#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Result.h"
#include "RenderGraph/QueueType.h"
#include "RenderHardwareInterface/QueueKind.h"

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
        // パスを実行したキューと、キューをまたいで共通の時間軸（CPU の時計。µs）の始まりと終わり。
        QueueType queue = QueueType::Graphics;
        double begin_us = 0.0;
        double end_us = 0.0;
    };

    // キューの GPU の時計と CPU の時計を、同じ瞬間に読んだ値。RHI の Device::GetClockCalibration が返す。
    using ClockCalibration = RenderHardwareInterface::QueueClockSample;

    // キューの GPU のタイムスタンプを、CPU の時計の時間軸（µs）へ移す。
    [[nodiscard]] double ToCommonTimeline(const ClockCalibration& calibration, uint64_t gpu_tick) noexcept;

    // Graphics のパスと Compute のパスが同時に動いた時間（µs）。同じキューの重なりは数えず、重なった時間は 1 回だけ
    // 数える。
    [[nodiscard]] double MeasureQueueOverlap(std::span<const PassTiming> timings);

    // パスごとと、フレームの最初と最後の GPU のタイムスタンプ。フレームを持つ側が 1 つ持つ。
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
        // queue は commands を実行するキュー。Compute のパスは、コンピュートのキューのリストを渡す（同じヒープに書き、
        // EndFrame の解決は合流のあとのグラフィックスのリストで行う）。
        void BeginPass(RenderHardwareInterface::CommandList& commands, std::string_view name,
                       QueueType queue = QueueType::Graphics);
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
        // 最後に読んだフレームで、キューの時計の較正（GetClockCalibration）ができたか。できなければ PassTiming の
        // begin_us と end_us は 0 で、重なりは測れない。
        [[nodiscard]] bool IsClockCalibrated() const noexcept;

      private:
        GpuTimer();

        // フレームごとの区画。名前は、読めるまでのあいだ（グラフが空になったあと）も残すために持つ。
        struct Slot
        {
            uint64_t frame = 0;
            uint32_t pass_count = 0;
            bool is_pending = false;
            std::vector<std::string> pass_names;
            std::vector<QueueType> pass_queues;
        };

        [[nodiscard]] Result<void> ReadSlot(uint32_t slot_index);

        RenderHardwareInterface::Device* device = nullptr;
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
        bool is_clock_calibrated = false;
    };
}
