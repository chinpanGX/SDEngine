#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ModelData.h"
#include "Asset/Vrm/VrmImporter.h"
#include "Common/TestData.h"
#include "Core/Log.h"
#include "RenderPipeline/Skinning/SkinningPass.h"

namespace
{
    using SDEngine::Matrix4x4;
    using SDEngine::Tests::AssetsPath;

    constexpr const char* SAMPLE_VRM = "Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm";

    // ノードのワールド行列（左手系、行ベクトル: ワールド = ローカル × 親のワールド）。
    Matrix4x4 NodeWorld(const SDEngine::Asset::ModelData& model, int32_t index)
    {
        Matrix4x4 world = model.nodes[static_cast<size_t>(index)].local;
        for (int32_t parent = model.nodes[static_cast<size_t>(index)].parent; parent >= 0;
             parent = model.nodes[static_cast<size_t>(parent)].parent)
        {
            world = SDEngine::Multiply(world, model.nodes[static_cast<size_t>(parent)].local);
        }
        return world;
    }
}

TEST_CASE("VRM のスキン: バインドポーズで CPU のスキンが元の頂点と 1e-5 m 以内で一致する (FR-TOON-05)")
{
    const auto vrm = SDEngine::Asset::ImportVrm(AssetsPath(SAMPLE_VRM));
    REQUIRE(vrm.has_value());
    const SDEngine::Asset::ModelData& model = vrm->model;
    REQUIRE_FALSE(model.skins.empty());

    size_t skinned_nodes = 0;
    size_t bad_weight_sum = 0;
    size_t total_vertices = 0;
    double max_error = 0.0;
    double max_authored_pose_deviation = 0.0;
    for (const SDEngine::Asset::NodeData& node : model.nodes)
    {
        if (node.mesh < 0 || node.skin < 0)
        {
            continue;
        }
        ++skinned_nodes;
        const SDEngine::Asset::SkinData& skin = model.skins[static_cast<size_t>(node.skin)];
        REQUIRE(skin.joints.size() == skin.inverse_bind_matrices.size());
        // バインドポーズ: 各ボーンのワールド行列が、逆バインド行列の逆と等しい姿勢。ボーンの行列は単位行列になる。
        const std::vector<Matrix4x4> bones(skin.joints.size(), Matrix4x4{});
        // 参考: ファイルに書かれたノードの姿勢と逆バインド行列のずれ（サンプルは完全なバインドポーズではない）。
        for (size_t i = 0; i < skin.joints.size(); ++i)
        {
            const Matrix4x4 authored =
                SDEngine::Multiply(skin.inverse_bind_matrices[i], NodeWorld(model, skin.joints[i]));
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    max_authored_pose_deviation = std::max(
                        max_authored_pose_deviation,
                        static_cast<double>(std::abs(authored.m[row][column] - (row == column ? 1.0f : 0.0f))));
                }
            }
        }
        for (const SDEngine::Asset::MeshPrimitive& primitive : model.meshes[static_cast<size_t>(node.mesh)].primitives)
        {
            REQUIRE(primitive.skin_vertices.size() == primitive.vertices.size());
            for (const SDEngine::Asset::SkinVertex& vertex : primitive.skin_vertices)
            {
                const float sum = vertex.weights[0] + vertex.weights[1] + vertex.weights[2] + vertex.weights[3];
                bad_weight_sum += std::abs(sum - 1.0f) > 1e-4f ? 1 : 0;
                for (const uint16_t joint : vertex.joints)
                {
                    CHECK(joint < skin.joints.size());
                }
            }
            const auto skinned =
                SDEngine::RenderPipeline::SkinVerticesOnCpu(primitive.vertices, primitive.skin_vertices, bones);
            REQUIRE(skinned.size() == primitive.vertices.size());
            for (size_t i = 0; i < skinned.size(); ++i)
            {
                const auto& original = primitive.vertices[i].position;
                max_error = std::max({max_error, static_cast<double>(std::abs(skinned[i].x - original.x)),
                                      static_cast<double>(std::abs(skinned[i].y - original.y)),
                                      static_cast<double>(std::abs(skinned[i].z - original.z))});
            }
            total_vertices += skinned.size();
        }
    }
    REQUIRE(skinned_nodes > 0);
    SDEngine::LogInfo("VRM skin: vertices=" + std::to_string(total_vertices) + " weight_sum_not_1=" +
                      std::to_string(bad_weight_sum) + " max_error=" + std::to_string(max_error) +
                      " authored_pose_deviation=" + std::to_string(max_authored_pose_deviation));
    CHECK(bad_weight_sum == 0);
    CHECK(max_error <= 1e-5);
}
