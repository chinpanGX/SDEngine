#pragma once

// Jolt の型を使う。このヘッダは Jolt を include しない。読む .cpp が、先に Jolt の Body.h を include する。

#include <vector>

namespace SDEngine::Physics
{
    // 体の番号（BodyID の index）、形の番号の順で引く。値は、末端の形の UserData と同じ作り。
    using ShapeDataTable = std::vector<std::vector<JPH::uint64>>;
    // 複数の体が共有する形の UserData。体ごとの値を形に書けないので、表から引く印にする。
    inline constexpr JPH::uint64 SHARED_SHAPE = ~JPH::uint64{0};

    // user_data は、末端の形の UserData。共有する形なら、体の表から引いた値を返す。ほかは user_data を返す。
    // sub_shape_id は、体の根の形から末端までの番号。
    [[nodiscard]] JPH::uint64 FindShapeData(const ShapeDataTable& shape_data, const JPH::Body& body,
                                            JPH::uint64 user_data, const JPH::SubShapeID& sub_shape_id);
}
