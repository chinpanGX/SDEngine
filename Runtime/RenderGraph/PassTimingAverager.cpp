#include "pch.h"

#include "RenderGraph/PassTimingAverager.h"

#include <format>
#include <numeric>
#include <ranges>

#include "Core/Assert.h"

namespace SDEngine::RenderGraph
{
    namespace
    {
        // パスごとの時間の合計が、フレーム全体の時間から外れてよい割合。
        constexpr double TOTAL_TOLERANCE = 0.10;
        // 性能を判定する基準機。アダプタ名にこの文字列を含むかで見る。
        constexpr std::string_view REFERENCE_ADAPTER_NAME = "RTX Spark N1X";

        double Average(std::span<const double> values, uint32_t count)
        {
            if (count == 0)
            {
                return 0.0;
            }
            return std::accumulate(values.begin(), values.begin() + count, 0.0) / static_cast<double>(count);
        }
    }

    PassTimingAverager::PassTimingAverager(uint32_t window_in) : window(window_in)
    {
        Check(window_in > 0, "平均の窓が 0 フレーム");
        this->frame_series.values.assign(window_in, 0.0);
    }

    void PassTimingAverager::SetPasses(std::vector<std::string> names, std::vector<std::string> culled_names)
    {
        this->averages.clear();
        this->series.clear();
        this->averages.reserve(names.size() + culled_names.size());
        this->series.reserve(names.size() + culled_names.size());
        for (std::string& name : names)
        {
            this->averages.push_back({.name = std::move(name)});
            this->series.push_back({.values = std::vector<double>(this->window, 0.0)});
        }
        for (std::string& name : culled_names)
        {
            this->averages.push_back({.name = std::move(name), .is_culled = true});
            this->series.push_back({});
        }
        std::ranges::fill(this->frame_series.values, 0.0);
        this->next_index = 0;
        this->sample_count = 0;
        this->last_timings_frame = 0;
        this->total_milliseconds = 0.0;
        this->frame_milliseconds = 0.0;
    }

    void PassTimingAverager::AddFrame(uint64_t timings_frame, std::span<const PassTiming> timings,
                                      double frame_milliseconds_in)
    {
        if (timings_frame == 0 || timings_frame == this->last_timings_frame)
        {
            return;
        }
        this->last_timings_frame = timings_frame;
        this->AddFrame(timings, frame_milliseconds_in);
    }

    void PassTimingAverager::AddFrame(std::span<const PassTiming> timings, double frame_milliseconds_in)
    {
        for (auto&& [index, average] : std::views::enumerate(this->averages))
        {
            if (average.is_culled)
            {
                continue;
            }
            // 無いパスは 0 を入れる。窓の位置をほかのパスとそろえるため。
            double milliseconds = 0.0;
            for (const PassTiming& timing : timings)
            {
                if (timing.name == average.name)
                {
                    milliseconds = timing.milliseconds;
                    break;
                }
            }
            this->series[static_cast<uint32_t>(index)].values[this->next_index] = milliseconds;
        }
        this->frame_series.values[this->next_index] = frame_milliseconds_in;
        this->next_index = (this->next_index + 1) % this->window;
        this->sample_count = std::min(this->sample_count + 1, this->window);
        this->Recompute();
    }

    void PassTimingAverager::Recompute()
    {
        this->total_milliseconds = 0.0;
        for (auto&& [index, average] : std::views::enumerate(this->averages))
        {
            if (average.is_culled)
            {
                continue;
            }
            average.average_milliseconds =
                Average(this->series[static_cast<uint32_t>(index)].values, this->sample_count);
            this->total_milliseconds += average.average_milliseconds;
        }
        this->frame_milliseconds = Average(this->frame_series.values, this->sample_count);
    }

    const PassTimingAverage& PassTimingAverager::Get(std::string_view name) const
    {
        for (const PassTimingAverage& average : this->averages)
        {
            if (average.name == name)
            {
                return average;
            }
        }
        Check(false, "平均を持たないパスの名前を引いた");
        return this->averages.front();
    }

    std::span<const PassTimingAverage> PassTimingAverager::GetAverages() const noexcept
    {
        return this->averages;
    }

    double PassTimingAverager::GetTotalMilliseconds() const noexcept
    {
        return this->total_milliseconds;
    }

    double PassTimingAverager::GetFrameMilliseconds() const noexcept
    {
        return this->frame_milliseconds;
    }

    double PassTimingAverager::GetRatio() const noexcept
    {
        return this->frame_milliseconds > 0.0 ? this->total_milliseconds / this->frame_milliseconds : 0.0;
    }

    uint32_t PassTimingAverager::GetSampleCount() const noexcept
    {
        return this->sample_count;
    }

    bool IsReferenceAdapter(std::string_view adapter_name) noexcept
    {
        return adapter_name.find(REFERENCE_ADAPTER_NAME) != std::string_view::npos;
    }

    JudgeResult JudgePassTimings(const PassTimingResult& result, std::string_view adapter_name)
    {
        double total = 0.0;
        std::string bad_passes;
        for (const PassTimingAverage& pass : result.passes)
        {
            if (pass.is_culled)
            {
                continue;
            }
            total += pass.average_milliseconds;
            if (!(std::isfinite(pass.average_milliseconds) && pass.average_milliseconds > 0.0))
            {
                bad_passes += std::format(" {}（{} ms）", pass.name, pass.average_milliseconds);
            }
        }

        JudgeResult judged;
        const double ratio = result.frame_milliseconds > 0.0 ? total / result.frame_milliseconds : 0.0;
        if (!bad_passes.empty())
        {
            judged = {JudgeKind::Fail, std::format("(a) 時間が 0 より大きい有限の値でないパス:{}", bad_passes)};
        }
        else if (!std::isfinite(ratio) || std::abs(ratio - 1.0) > TOTAL_TOLERANCE)
        {
            judged = {JudgeKind::Fail,
                      std::format("(b) パスの合計 {:.3f} ms とフレームの差 {:.3f} ms の比 {:.3f} が ±10% の外", total,
                                  result.frame_milliseconds, ratio)};
        }
        else
        {
            judged = {JudgeKind::Pass, std::format("合計 {:.3f} ms、フレームの差 {:.3f} ms、比 {:.3f}", total,
                                                   result.frame_milliseconds, ratio)};
        }

        if (!IsReferenceAdapter(adapter_name))
        {
            // 数値は残すので、(a)(b) の判定の中身も理由に足す。
            const std::string detail = std::move(judged.reason);
            return {JudgeKind::Skip,
                    std::format("基準機（RTX Spark N1X）でないので SKIP（アダプタ: {}。判定の中身: {}）", adapter_name,
                                detail)};
        }
        return judged;
    }
}
