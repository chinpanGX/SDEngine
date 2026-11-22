#pragma once
#include <cstdint>

namespace SDEngine::Tests
{
    struct Point
    {
        double x;
        double y;
    };
    bool IsCovered(Point a, Point b, Point c, uint32_t x, uint32_t y);
    uint32_t CountCoveredPixels(Point a, Point b, Point c, uint32_t width, uint32_t height);
}
