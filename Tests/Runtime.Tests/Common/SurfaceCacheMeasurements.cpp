#include "Common/SurfaceCacheMeasurements.h"

#include <algorithm>
#include <cmath>

namespace PathTracerTestSupport
{
    double MeasureIndirectDiffuseError(const SDEngine::FloatRgbImage& image, const SDEngine::FloatRgbImage& reference)
    {
        if (image.width != reference.width || image.height != reference.height ||
            image.rgb.size() != reference.rgb.size())
        {
            return -1.0;
        }
        std::vector<float> measured;
        std::vector<float> expected;
        for (size_t base = 0; base + 2 < reference.rgb.size(); base += 3)
        {
            if (reference.rgb[base] + reference.rgb[base + 1] + reference.rgb[base + 2] <= 0.0f)
            {
                continue;
            }
            for (size_t c = 0; c < 3; ++c)
            {
                measured.push_back(image.rgb[base + c]);
                expected.push_back(reference.rgb[base + c]);
            }
        }
        if (expected.empty())
        {
            return -1.0;
        }
        return SDEngine::ComputeRelativeMeanError(measured, expected);
    }

    TemporalStability::TemporalStability(uint32_t frame_width, uint32_t frame_height)
        : width(frame_width), height(frame_height), sum(static_cast<size_t>(frame_width) * frame_height, 0.0),
          sum_squared(static_cast<size_t>(frame_width) * frame_height, 0.0)
    {
    }

    bool TemporalStability::Add(const SDEngine::FloatRgbImage& frame)
    {
        if (frame.width != this->width || frame.height != this->height || frame.rgb.size() != this->sum.size() * 3)
        {
            return false;
        }
        for (size_t index = 0; index < this->sum.size(); ++index)
        {
            const double luminance =
                0.2126 * frame.rgb[index * 3] + 0.7152 * frame.rgb[index * 3 + 1] + 0.0722 * frame.rgb[index * 3 + 2];
            this->sum[index] += luminance;
            this->sum_squared[index] += luminance * luminance;
        }
        ++this->frames;
        return true;
    }

    double TemporalStability::Measure() const
    {
        if (this->frames == 0)
        {
            return -1.0;
        }
        double total = 0.0;
        size_t counted = 0;
        for (size_t index = 0; index < this->sum.size(); ++index)
        {
            const double mean = this->sum[index] / this->frames;
            if (mean <= 1.0e-6)
            {
                continue;
            }
            const double variance = std::max(0.0, this->sum_squared[index] / this->frames - mean * mean);
            total += std::sqrt(variance) / mean;
            ++counted;
        }
        return counted > 0 ? total / static_cast<double>(counted) : -1.0;
    }
}
