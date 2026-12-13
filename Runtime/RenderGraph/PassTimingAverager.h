#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "RenderGraph/GpuTimer.h"

namespace SDEngine::RenderGraph
{
    // PassTiming（1 フレームのパスの時間）と名前がぶつかるので、平均の結果は別の名前にする。
    struct PassTimingAverage
    {
        std::string name;
        double average_milliseconds = 0.0;
        // カリングされたパスは時間を持たない。
        bool is_culled = false;
    };

    // パスごとに、直近 window フレームの GPU 時間の平均を出す。GpuTimer が読み戻した 1 フレームの値を
    // 受け取る。パスの集まりが変わったときだけ SetPasses で入れ物を作り直し、同じグラフを回している間は
    // 確保しない。
    class PassTimingAverager
    {
      public:
        explicit PassTimingAverager(uint32_t window);

        // 実行するパスの名前（グラフの登録の順）と、カリングされたパスの名前。サンプルは捨てる。
        void SetPasses(std::vector<std::string> names, std::vector<std::string> culled_names);

        // GpuTimer の GetPassTimings() と GetFrameMilliseconds() の値を 1 フレーム分足す。SetPasses に無い名前は
        // 無視する。timings_frame（GpuTimer::GetTimingsFrame()）が前に足したものと同じか 0（まだ読めていない）
        // のときは、同じ読み戻しを 2 回数えないよう何もしない。
        void AddFrame(uint64_t timings_frame, std::span<const PassTiming> timings, double frame_milliseconds);
        // 同じフレームかの判定をしない版。
        void AddFrame(std::span<const PassTiming> timings, double frame_milliseconds);

        // 名前の無いパスは Check で止める。
        [[nodiscard]] const PassTimingAverage& Get(std::string_view name) const;
        [[nodiscard]] std::span<const PassTimingAverage> GetAverages() const noexcept;
        // カリングされていないパスの平均の合計。
        [[nodiscard]] double GetTotalMilliseconds() const noexcept;
        // フレームの最初と最後のタイムスタンプの差の平均。
        [[nodiscard]] double GetFrameMilliseconds() const noexcept;
        // 合計 / フレームの差。フレームの差が 0 のときは 0。
        [[nodiscard]] double GetRatio() const noexcept;
        // 窓に入っているフレームの数（window まで）。
        [[nodiscard]] uint32_t GetSampleCount() const noexcept;

      private:
        struct Series
        {
            std::vector<double> values;
        };

        void Recompute();

        uint32_t window;
        uint32_t next_index = 0;
        uint32_t sample_count = 0;
        uint64_t last_timings_frame = 0;
        std::vector<PassTimingAverage> averages;
        std::vector<Series> series;
        Series frame_series;
        double total_milliseconds = 0.0;
        double frame_milliseconds = 0.0;
    };

    enum class JudgeKind
    {
        Pass,
        Fail,
        Skip,
    };

    struct JudgeResult
    {
        JudgeKind kind = JudgeKind::Fail;
        // 日本語の理由。
        std::string reason;
    };

    struct PassTimingResult
    {
        std::vector<PassTimingAverage> passes;
        double frame_milliseconds = 0.0;
    };

    // 受け入れの基準: (a) カリングされないすべてのパスが、0 より大きい有限の時間を持つ。
    // (b) パスの合計とフレームの差が ±10% 以内。アダプタ名に RTX Spark N1X が含まれないときは、
    // (a)(b) の結果によらず Skip（PASS に数えない）。
    [[nodiscard]] JudgeResult JudgePassTimings(const PassTimingResult& result, std::string_view adapter_name);

    // 最初の discard_frames フレームを捨てたあとに平均するフレームの数。残りをすべて平均するので、回す
    // フレームの数で決まる。捨てる数以下のときは 0。
    [[nodiscard]] constexpr uint32_t GetAveragedFrameCount(uint32_t frame_count, uint32_t discard_frames) noexcept
    {
        return frame_count > discard_frames ? frame_count - discard_frames : 0;
    }

    // 基準機の名前か。
    [[nodiscard]] bool IsReferenceAdapter(std::string_view adapter_name) noexcept;

    // 「Render Graph」パネルの Pass timings が値を読む元を渡す。nullptr は表を出さない。
    // 渡したものは、解除するまで生かしておく。メインスレッドだけで呼ぶ。
    void SetPassTimingPanelSource(const PassTimingAverager* averager);

    // 合計の欄の文字（例: "3.000 ms（フレーム 3.200 ms）"）。
    [[nodiscard]] std::string FormatPassTimingTotal(const PassTimingAverager& averager);
}
