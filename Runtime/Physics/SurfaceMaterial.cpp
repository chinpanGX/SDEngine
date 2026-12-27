#include "pch.h"

#include "Physics/SurfaceMaterial.h"

#include <algorithm>

namespace SDEngine::Physics
{
    namespace
    {
        // 番号の大小は優先の順と違うので、表で引く。
        [[nodiscard]] uint32_t GetPriority(CombineMode mode) noexcept
        {
            switch (mode)
            {
            case CombineMode::Maximum:
                return 3;
            case CombineMode::Multiply:
                return 2;
            case CombineMode::Minimum:
                return 1;
            case CombineMode::Average:
                break;
            }
            return 0;
        }
    }

    CombineMode SelectCombineMode(CombineMode a, CombineMode b) noexcept
    {
        return GetPriority(b) > GetPriority(a) ? b : a;
    }

    float CombineValues(float a, float b, CombineMode mode) noexcept
    {
        switch (mode)
        {
        case CombineMode::Multiply:
            return a * b;
        case CombineMode::Minimum:
            return std::min(a, b);
        case CombineMode::Maximum:
            return std::max(a, b);
        case CombineMode::Average:
            break;
        }
        return (a + b) * 0.5f;
    }
}
