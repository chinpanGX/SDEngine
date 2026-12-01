#pragma once

#include <cstdint>
#include <vector>
#include "Core/ImageCompare.h"

// SCGI の精度の測り方（FR-GI-04 の SurfaceCacheAccuracyTests と FR-DEMO-02 の DemoGiTests で共有する）。
// どちらも、露出前（pre-exposure）を割って放射輝度に戻した線形 RGB の画像を受け取る。

namespace PathTracerTestSupport
{
    // 正解が 0 の画素（空）を除いた RGB を並べ、相対平均誤差 Σ|a − b| / Σ|b| を返す（D-TST-04 の SCGI の行）。
    // 大きさが違う、または比べる画素が無いときは負の値を返す。
    [[nodiscard]] double MeasureIndirectDiffuseError(const SDEngine::FloatRgbImage& image,
                                                     const SDEngine::FloatRgbImage& reference);

    // 静止カメラの時間方向のゆらぎ。フレームを Add で積み、Measure で、画素ごとの輝度の標準偏差 / 平均の平均を返す。
    class TemporalStability
    {
      public:
        TemporalStability(uint32_t frame_width, uint32_t frame_height);

        // 大きさが違うフレームは積まずに false を返す。
        [[nodiscard]] bool Add(const SDEngine::FloatRgbImage& frame);

        // 黒い画素（平均が 1e-6 以下）は比の分母が 0 になるので除く。数えた画素が無いときは負の値を返す。
        [[nodiscard]] double Measure() const;

      private:
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t frames = 0;
        std::vector<double> sum;
        std::vector<double> sum_squared;
    };
}
