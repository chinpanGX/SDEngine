#pragma once

// Jolt の型を持つ。このヘッダは Jolt を include しない。読む .cpp が、先に Jolt の Shape.h を include する。

#include <vector>

#include "Core/Math.h"
#include "Physics/MeshShape.h"

namespace SDEngine::Physics
{
    class MeshShape::Impl
    {
      public:
        // Trigger の凸の形だけ、密度 0 の形を返す。ほかは shape を返す。
        [[nodiscard]] const JPH::Shape* GetShape(bool is_trigger) const
        {
            return is_trigger && this->trigger_shape != nullptr ? this->trigger_shape.GetPtr() : this->shape.GetPtr();
        }

        JPH::RefConst<JPH::Shape> shape;
        // 密度 0 の凸の形。三角形の形では空。
        JPH::RefConst<JPH::Shape> trigger_shape;
        bool is_convex = false;
        Bounds bounds;
        std::vector<Float3> line_points;
    };
}
