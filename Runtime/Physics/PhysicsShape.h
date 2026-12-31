#pragma once

#include <cstdint>
#include <memory>

#include "Core/Reflection/ValueTypes.h"
#include "Physics/SurfaceMaterial.h"

namespace SDEngine::Physics
{
    enum class ShapeType : uint8_t
    {
        Box,
        Sphere,
        Capsule,
        // 体の形にだけ使える。検索に渡す形には使えない。
        Mesh
    };

    class MeshShape;

    // 拡大を掛けたあとの形。単位はメートル。position と rotation は、体から見た値。
    // 長さは、type が使うものだけを見る（Box は half_extents、Sphere は radius、Capsule は radius と half_height、
    // Mesh は mesh）。
    struct ShapeDesc
    {
        ShapeType type = ShapeType::Box;
        Vector3 half_extents{0.5f, 0.5f, 0.5f};
        float radius = 0.5f;
        // Capsule の円柱の部分の半分。軸はローカルの Y。0 のときは球になる。
        float half_height = 0.0f;
        // 拡大を掛けてある、共有する形。空の Mesh は InvalidShape になる。
        std::shared_ptr<const MeshShape> mesh;
        Vector3 position;
        // 長さが 1 でなくてもよい。長さで割って使う。全部が 0 なら、回転なしにする。
        Quaternion rotation;
        // 0〜31。32 以上は、呼ぶ側のバグとして止める。
        uint32_t layer = 0;
        // 範囲の外の値は、呼ぶ側のバグとして止める。
        SurfaceMaterial surface;
        // 真の形は、ほかの形を押さずに通す。検索には当たる。質量と重心には入れない。
        bool is_trigger = false;
    };
}
