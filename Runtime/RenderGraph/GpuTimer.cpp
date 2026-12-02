#include "pch.h"

#include "RenderGraph/GpuTimer.h"

#include "Core/Assert.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/TimestampQuery.h"

namespace SDEngine::RenderGraph
{
    namespace
    {
        // 区画の中の番号: 0 がフレームの最初、1 がフレームの最後、そのあとにパスごとの始まりと終わり。
        constexpr uint32_t FRAME_BEGIN_INDEX = 0;
        constexpr uint32_t FRAME_END_INDEX = 1;
        constexpr uint32_t FIRST_PASS_INDEX = 2;

        double ToMilliseconds(uint64_t begin_ticks, uint64_t end_ticks, uint64_t frequency)
        {
            if (end_ticks <= begin_ticks)
            {
                return 0.0;
            }
            return static_cast<double>(end_ticks - begin_ticks) * 1000.0 / static_cast<double>(frequency);
        }
    }

    GpuTimer::GpuTimer() = default;
    GpuTimer::~GpuTimer() = default;

    Result<std::unique_ptr<GpuTimer>> GpuTimer::Create(RenderHardwareInterface::Device& device, uint32_t frame_count)
    {
        Check(frame_count > 0, "GpuTimer のフレームの数が 0");
        std::unique_ptr<GpuTimer> timer(new GpuTimer());
        timer->device = &device;
        auto query =
            RenderHardwareInterface::TimestampQuery::Create(device, FIRST_PASS_INDEX + 2 * MAX_PASS_COUNT, frame_count);
        if (!query)
        {
            return std::unexpected(query.error());
        }
        timer->query = std::move(*query);
        timer->slots.resize(frame_count);
        for (Slot& slot : timer->slots)
        {
            slot.pass_names.resize(MAX_PASS_COUNT);
            slot.pass_queues.resize(MAX_PASS_COUNT, QueueType::Graphics);
        }
        timer->ticks.resize(timer->query->GetQueriesPerFrame());
        timer->timings.reserve(MAX_PASS_COUNT);
        return timer;
    }

    Result<void> GpuTimer::BeginFrame(RenderHardwareInterface::CommandList& commands)
    {
        Check(!this->is_frame_open, "EndFrame の前に BeginFrame を呼んだ");
        ++this->frame_counter;
        this->current_slot = static_cast<uint32_t>(this->frame_counter % this->slots.size());
        Slot& slot = this->slots[this->current_slot];
        // この区画の前の使い手は、frame_count フレーム前。FrameResources が GPU の完了を待ったあとに呼ぶ前提。
        if (slot.is_pending)
        {
            if (const auto read = this->ReadSlot(this->current_slot); !read)
            {
                return std::unexpected(read.error());
            }
        }
        slot.frame = this->frame_counter;
        slot.pass_count = 0;
        this->is_frame_open = true;
        this->query->Write(commands, this->current_slot, FRAME_BEGIN_INDEX);
        return {};
    }

    void GpuTimer::EndFrame(RenderHardwareInterface::CommandList& commands)
    {
        Check(this->is_frame_open && !this->is_pass_open, "BeginFrame の前か、パスの途中で EndFrame を呼んだ");
        Slot& slot = this->slots[this->current_slot];
        this->query->Write(commands, this->current_slot, FRAME_END_INDEX);
        this->query->Resolve(commands, this->current_slot, FIRST_PASS_INDEX + 2 * slot.pass_count);
        slot.is_pending = true;
        this->is_frame_open = false;
    }

    void GpuTimer::BeginPass(RenderHardwareInterface::CommandList& commands, std::string_view name, QueueType queue)
    {
        Check(this->is_frame_open && !this->is_pass_open, "BeginFrame の前か、パスの途中で BeginPass を呼んだ");
        Slot& slot = this->slots[this->current_slot];
        Check(slot.pass_count < MAX_PASS_COUNT, "1 フレームで測れるパスの数の上限を超えた");
        // 前のフレームの容量を使うので確保しない。
        slot.pass_names[slot.pass_count].assign(name);
        slot.pass_queues[slot.pass_count] = queue;
        this->query->Write(commands, this->current_slot, FIRST_PASS_INDEX + 2 * slot.pass_count);
        this->is_pass_open = true;
    }

    void GpuTimer::EndPass(RenderHardwareInterface::CommandList& commands)
    {
        Check(this->is_frame_open && this->is_pass_open, "BeginPass の前に EndPass を呼んだ");
        Slot& slot = this->slots[this->current_slot];
        this->query->Write(commands, this->current_slot, FIRST_PASS_INDEX + 2 * slot.pass_count + 1);
        ++slot.pass_count;
        this->is_pass_open = false;
    }

    Result<void> GpuTimer::CollectLatest()
    {
        Check(!this->is_frame_open, "EndFrame の前に CollectLatest を呼んだ");
        if (this->frame_counter == 0)
        {
            return {};
        }
        const uint32_t slot_index = static_cast<uint32_t>(this->frame_counter % this->slots.size());
        if (!this->slots[slot_index].is_pending)
        {
            return {};
        }
        return this->ReadSlot(slot_index);
    }

    Result<void> GpuTimer::ReadSlot(uint32_t slot_index)
    {
        Slot& slot = this->slots[slot_index];
        const uint32_t count = FIRST_PASS_INDEX + 2 * slot.pass_count;
        const std::span<uint64_t> read_ticks(this->ticks.data(), count);
        if (const auto read = this->query->ReadTicks(slot_index, read_ticks); !read)
        {
            return std::unexpected(read.error());
        }
        const uint64_t frequency = this->query->GetFrequency();
        this->frame_milliseconds =
            ToMilliseconds(read_ticks[FRAME_BEGIN_INDEX], read_ticks[FRAME_END_INDEX], frequency);
        // キューごとの時計の較正。読むたびに取り直す（時計のずれを小さくするため）。コンピュートのキューの時計は
        // 直接キューと周波数が違うことがあるので、パスの時間もそのキューの周波数で割る。
        const auto graphics_clock = this->device->GetClockCalibration(RenderHardwareInterface::QueueKind::Direct);
        const auto compute_clock = this->device->GetClockCalibration(RenderHardwareInterface::QueueKind::Compute);
        this->is_clock_calibrated = graphics_clock.has_value() && compute_clock.has_value();
        this->timings.resize(slot.pass_count);
        for (uint32_t pass = 0; pass < slot.pass_count; ++pass)
        {
            PassTiming& timing = this->timings[pass];
            timing.name.assign(slot.pass_names[pass]);
            timing.queue = slot.pass_queues[pass];
            const uint64_t begin_tick = read_ticks[FIRST_PASS_INDEX + 2 * pass];
            const uint64_t end_tick = read_ticks[FIRST_PASS_INDEX + 2 * pass + 1];
            const auto& clock = timing.queue == QueueType::Compute ? compute_clock : graphics_clock;
            timing.milliseconds =
                ToMilliseconds(begin_tick, end_tick, clock.has_value() ? clock->gpu_frequency : frequency);
            timing.begin_us = this->is_clock_calibrated ? ToCommonTimeline(*clock, begin_tick) : 0.0;
            timing.end_us = this->is_clock_calibrated ? ToCommonTimeline(*clock, end_tick) : 0.0;
        }
        this->timings_frame = slot.frame;
        slot.is_pending = false;
        return {};
    }

    std::span<const PassTiming> GpuTimer::GetPassTimings() const noexcept
    {
        return this->timings;
    }

    double GpuTimer::GetFrameMilliseconds() const noexcept
    {
        return this->frame_milliseconds;
    }

    uint64_t GpuTimer::GetTimingsFrame() const noexcept
    {
        return this->timings_frame;
    }

    uint64_t GpuTimer::GetRecordedFrame() const noexcept
    {
        return this->frame_counter;
    }

    uint64_t GpuTimer::GetFrequency() const noexcept
    {
        return this->query->GetFrequency();
    }

    bool GpuTimer::IsClockCalibrated() const noexcept
    {
        return this->is_clock_calibrated;
    }

    double ToCommonTimeline(const ClockCalibration& calibration, uint64_t gpu_tick) noexcept
    {
        constexpr double MICROSECONDS = 1'000'000.0;
        // 較正した瞬間からの差は、較正より前のタイムスタンプでは負になる。
        const auto gpu_delta = static_cast<double>(static_cast<int64_t>(gpu_tick - calibration.gpu_ticks));
        return (static_cast<double>(calibration.cpu_ticks) / static_cast<double>(calibration.cpu_frequency) +
                gpu_delta / static_cast<double>(calibration.gpu_frequency)) *
               MICROSECONDS;
    }

    double MeasureQueueOverlap(std::span<const PassTiming> timings)
    {
        // キューごとに区間を始まりの順に並べてつなぎ、つないだ区間どうしの重なりを足す。
        const auto merged = [timings](QueueType queue) {
            std::vector<std::pair<double, double>> intervals;
            for (const PassTiming& timing : timings)
            {
                if (timing.queue == queue && timing.end_us > timing.begin_us)
                {
                    intervals.emplace_back(timing.begin_us, timing.end_us);
                }
            }
            std::ranges::sort(intervals);
            std::vector<std::pair<double, double>> result;
            for (const auto& interval : intervals)
            {
                if (!result.empty() && interval.first <= result.back().second)
                {
                    result.back().second = std::max(result.back().second, interval.second);
                }
                else
                {
                    result.push_back(interval);
                }
            }
            return result;
        };
        const auto graphics = merged(QueueType::Graphics);
        const auto compute = merged(QueueType::Compute);
        double overlap = 0.0;
        for (const auto& [graphics_begin, graphics_end] : graphics)
        {
            for (const auto& [compute_begin, compute_end] : compute)
            {
                overlap += std::max(0.0, std::min(graphics_end, compute_end) - std::max(graphics_begin, compute_begin));
            }
        }
        return overlap;
    }
}
