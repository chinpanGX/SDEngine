#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace SDEngine
{
    // 1 フレームの CPU 時間と GPU 時間（ミリ秒）。
    struct FrameSample
    {
        float cpu_milliseconds = 0.0f;
        float gpu_milliseconds = 0.0f;
    };

    // Display Stats（FR-DBG-02）の値。FPS と今のフレーム時間と、その履歴を出す。
    // 履歴は作るときに長さを決めた輪のバッファで持ち、AddFrame はヒープを確保しない（D-ENG-37）。
    class FrameStats
    {
      public:
        // 60 fps で 2 秒。
        static constexpr uint32_t kDefaultHistoryLength = 120;

        explicit FrameStats(uint32_t history_length = kDefaultHistoryLength);

        void AddFrame(const FrameSample& sample);

        // 履歴の CPU 時間の平均の逆数（1000 / 平均ミリ秒）。1 フレームの逆数は揺れて読めないため。履歴が空か平均が 0
        // のときは 0。
        [[nodiscard]] float GetFps() const;
        [[nodiscard]] float GetCpuMilliseconds() const;
        [[nodiscard]] float GetGpuMilliseconds() const;

        [[nodiscard]] uint32_t GetHistoryLength() const;
        // 古いフレームから順。AddFrame を呼ぶまで有効。足したフレームが履歴の長さより少ないあいだは、その数だけ。
        [[nodiscard]] std::span<const float> GetCpuHistory() const;
        [[nodiscard]] std::span<const float> GetGpuHistory() const;

      private:
        // 古い順の連続した並びを span で返せるよう、同じ値を N 離れた 2 か所に書く（長さ 2N のバッファ）。
        struct Ring
        {
            std::vector<float> values;
            uint32_t head = 0;
            uint32_t count = 0;
            double sum = 0.0;
        };

        void Push(Ring& ring, float value) const;
        [[nodiscard]] std::span<const float> Ordered(const Ring& ring) const;

        uint32_t history_length;
        Ring cpu;
        Ring gpu;
        float last_cpu = 0.0f;
        float last_gpu = 0.0f;
    };
}
