#include "Common/ReferenceRasterizer.h"

#include <utility>

namespace SDEngine::Tests
{
    namespace
    {
        double Edge(Point a, Point b, Point p)
        {
            return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
        }

        bool InsideEdge(Point a, Point b, Point p)
        {
            const double edge = Edge(a, b, p);
            // 画面では下が正。時計回りの三角形の左辺は上向き、上辺は右向き。
            return edge > 0 || (edge == 0 && (b.y < a.y || (b.y == a.y && b.x > a.x)));
        }
    }

    bool IsCovered(Point a, Point b, Point c, uint32_t x, uint32_t y)
    {
        const double area = Edge(a, b, c);
        if (area == 0)
        {
            return false;
        }
        if (area < 0)
        {
            std::swap(b, c);
        }
        const Point center{x + 0.5, y + 0.5};
        return InsideEdge(a, b, center) && InsideEdge(b, c, center) && InsideEdge(c, a, center);
    }

    uint32_t CountCoveredPixels(Point a, Point b, Point c, uint32_t width, uint32_t height)
    {
        uint32_t count = 0;
        for (uint32_t y = 0; y < height; ++y)
        {
            for (uint32_t x = 0; x < width; ++x)
            {
                count += IsCovered(a, b, c, x, y);
            }
        }
        return count;
    }
}
