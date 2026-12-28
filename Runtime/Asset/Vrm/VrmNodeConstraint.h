#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "Core/Math.h"

namespace SDEngine::Asset
{
    enum class VrmConstraintType : uint8_t
    {
        Roll,
        Aim,
        Rotation,
    };

    // VRMC_node_constraint の制約 1 つ。
    struct VrmNodeConstraint
    {
        VrmConstraintType type = VrmConstraintType::Rotation;
        // ModelData::nodes の添字。node を、source に合わせて動かす。
        uint32_t node = 0;
        uint32_t source = 0;
        // Roll と Aim の軸。左手系。
        Float3 axis = {1, 0, 0};
        float weight = 1.0f;
    };

    // 使える制約だけを、先に計算するものから順に返す。parents は、ノードの親の添字（根は -1）。
    // 形が正しくない制約と、循環する制約は捨てて、1 つに 1 行の警告を書く。JSON の形の誤りで例外を投げない。
    [[nodiscard]] std::vector<VrmNodeConstraint> ReadNodeConstraints(const nlohmann::json& root,
                                                                     std::span<const int32_t> parents);

    // GLB の JSON から、値がオブジェクトでない VRMC_node_constraint を除いた GLB を返す。除くものが無ければ nullopt。
    // cgltf は、値がオブジェクトでない拡張が 1 つでもあると、ファイルごと失敗にする。そのため、cgltf に渡す前に呼ぶ。
    // 除いたノードごとに、警告を 1 行書く。GLB でないものと、JSON として読めないものは nullopt。例外を投げない。
    [[nodiscard]] std::optional<std::vector<std::byte>> RemoveNonObjectConstraintExtensions(
        std::span<const std::byte> glb);
}
