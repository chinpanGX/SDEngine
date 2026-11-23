#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace SDEngine::EditorLink
{
    // 値の変更 1 回分の測定結果。
    struct LatencySample
    {
        // 変更の命令の seq。
        int32_t seq = 0;
        // 命令を反映したフレームの番号（N0）。
        int32_t applied_frame = 0;
        // 変更が出た絵を Present したフレームの番号（N1）。
        int32_t presented_frame = 0;
        // N1 - N0。
        int32_t delay_frames = 0;
    };

    // 値の変更から Scene View の絵に出るまでの遅れ（フレーム数）を測る（NFR-10。`--measure-latency`）。
    // 変更を反映したフレーム N0 と、決まった画素が変更前の色から変わった最初のフレーム N1 を組にして覚える。
    // 入れ物は作るときに確保し、あとは確保しない（D-ENG-37）。メインスレッドだけで使う。
    class LatencyProbe
    {
      public:
        // capacity_count は、測る回数。
        explicit LatencyProbe(uint32_t capacity_count);

        // 変更を反映したフレームで呼ぶ。まだ組が決まっていない変更があるときは、この変更は数えない（GetDroppedCount）。
        void OnChangeApplied(int32_t seq, int32_t frame);

        // 読み戻した画素について、フレームごとに、フレームの順に呼ぶ。changed_from_before
        // は、変更前の色から変わっていたか。 待っている変更が無いとき、その変更より前のフレームのときは、何もしない。
        void OnPixelRead(int32_t frame, bool changed_from_before);

        [[nodiscard]] std::span<const LatencySample> GetSamples() const noexcept;
        [[nodiscard]] bool IsFull() const noexcept;
        // 組が決まっていない変更が残っていれば true。
        [[nodiscard]] bool HasPending() const noexcept;
        // 前の変更の組がまだ決まらないうちに来て、数えなかった変更の数。
        [[nodiscard]] uint32_t GetDroppedCount() const noexcept;

        // 遅れの中央値。標本が無いときは nullopt。
        [[nodiscard]] std::optional<double> GetMedianDelay() const;
        // 並びの中央値（偶数個のときは、真ん中の 2 つの平均）。空のときは nullopt。
        [[nodiscard]] static std::optional<double> ComputeMedian(std::span<const int32_t> values);

        // 標本を JSON にする（{"samples":[{"seq":..,"n0":..,"n1":..,"delay":..}],"median":..,"dropped":..}）。
        [[nodiscard]] std::string ToJson() const;

      private:
        std::vector<LatencySample> samples;
        uint32_t capacity = 0;
        bool pending = false;
        int32_t pending_seq = 0;
        int32_t pending_frame = 0;
        uint32_t dropped = 0;
    };
}
