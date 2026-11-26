#include "pch.h"

#include "Asset/ModelData.h"

namespace SDEngine::Asset
{
    uint32_t ModelData::CountMeshes() const noexcept
    {
        return static_cast<uint32_t>(this->meshes.size());
    }

    uint32_t ModelData::CountMaterials() const noexcept
    {
        return static_cast<uint32_t>(this->materials.size());
    }

    uint64_t ModelData::CountTriangles() const noexcept
    {
        uint64_t triangles = 0;
        for (const MeshData& mesh : this->meshes)
        {
            for (const MeshPrimitive& primitive : mesh.primitives)
            {
                triangles += primitive.indices.size() / 3;
            }
        }
        return triangles;
    }

    std::vector<Matrix4x4> ModelData::ComputeWorldMatrices() const
    {
        std::vector<Matrix4x4> world(this->nodes.size());
        std::vector<bool> done(this->nodes.size(), false);
        // 親が子より後ろにあっても求められるよう、親をたどって積む。
        for (size_t start = 0; start < this->nodes.size(); ++start)
        {
            std::vector<size_t> chain;
            size_t current = start;
            while (!done[current])
            {
                chain.push_back(current);
                const int32_t parent = this->nodes[current].parent;
                if (parent < 0 || static_cast<size_t>(parent) >= this->nodes.size() ||
                    chain.size() > this->nodes.size())
                {
                    break;
                }
                current = static_cast<size_t>(parent);
            }
            for (auto it = chain.rbegin(); it != chain.rend(); ++it)
            {
                const NodeData& node = this->nodes[*it];
                const bool has_parent = node.parent >= 0 && static_cast<size_t>(node.parent) < this->nodes.size();
                world[*it] = has_parent ? Multiply(node.local, world[static_cast<size_t>(node.parent)]) : node.local;
                done[*it] = true;
            }
        }
        return world;
    }

    Bounds ModelData::ComputeBounds() const
    {
        std::vector<Bounds> local_bounds(this->meshes.size());
        for (size_t mesh = 0; mesh < this->meshes.size(); ++mesh)
        {
            for (const MeshPrimitive& primitive : this->meshes[mesh].primitives)
            {
                for (const Vertex& vertex : primitive.vertices)
                {
                    local_bounds[mesh].Expand(vertex.position);
                }
            }
        }
        const std::vector<Matrix4x4> world = this->ComputeWorldMatrices();
        Bounds scene;
        for (size_t node = 0; node < this->nodes.size(); ++node)
        {
            const int32_t mesh = this->nodes[node].mesh;
            if (mesh < 0 || static_cast<size_t>(mesh) >= this->meshes.size())
            {
                continue;
            }
            scene.Expand(TransformBounds(local_bounds[static_cast<size_t>(mesh)], world[node]));
        }
        return scene;
    }

    std::vector<SubAsset> ListSubAssets(const ModelData& model)
    {
        std::vector<SubAsset> result;
        result.reserve(model.meshes.size() + model.materials.size() + model.textures.size());
        for (size_t i = 0; i < model.meshes.size(); ++i)
        {
            result.push_back({SubAssetKind::Mesh, static_cast<uint32_t>(i), model.meshes[i].name});
        }
        for (size_t i = 0; i < model.materials.size(); ++i)
        {
            result.push_back({SubAssetKind::Material, static_cast<uint32_t>(i), model.materials[i].name});
        }
        for (size_t i = 0; i < model.textures.size(); ++i)
        {
            result.push_back({SubAssetKind::Texture, static_cast<uint32_t>(i), model.textures[i].name});
        }
        return result;
    }

    std::vector<NodeHierarchyEntry> GetNodeHierarchy(const ModelData& model)
    {
        std::vector<NodeHierarchyEntry> result;
        result.reserve(model.nodes.size());
        for (size_t i = 0; i < model.nodes.size(); ++i)
        {
            const NodeData& node = model.nodes[i];
            result.push_back({static_cast<uint32_t>(i), node.name, node.parent, node.mesh, node.translation,
                              node.rotation, node.scale, node.skin});
        }
        return result;
    }

    void DecomposeMatrix(const Matrix4x4& matrix, Float3& translation, Float4& rotation, Float3& scale) noexcept
    {
        const auto& m = matrix.m;
        translation = {m[3][0], m[3][1], m[3][2]};
        const auto row_length = [&m](int row) {
            return std::sqrt(m[row][0] * m[row][0] + m[row][1] * m[row][1] + m[row][2] * m[row][2]);
        };
        scale = {row_length(0), row_length(1), row_length(2)};
        const float determinant = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                                  m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                                  m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
        if (determinant < 0)
        {
            scale.x = -scale.x;
        }
        float r[3][3] = {};
        const float factors[3] = {scale.x, scale.y, scale.z};
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
            {
                r[row][column] = factors[row] != 0 ? m[row][column] / factors[row] : (row == column ? 1.0f : 0.0f);
            }
        }
        const float trace = r[0][0] + r[1][1] + r[2][2];
        if (trace > 0)
        {
            const float s = std::sqrt(trace + 1) * 2;
            rotation = {(r[1][2] - r[2][1]) / s, (r[2][0] - r[0][2]) / s, (r[0][1] - r[1][0]) / s, s / 4};
        }
        else if (r[0][0] > r[1][1] && r[0][0] > r[2][2])
        {
            const float s = std::sqrt(1 + r[0][0] - r[1][1] - r[2][2]) * 2;
            rotation = {s / 4, (r[0][1] + r[1][0]) / s, (r[0][2] + r[2][0]) / s, (r[1][2] - r[2][1]) / s};
        }
        else if (r[1][1] > r[2][2])
        {
            const float s = std::sqrt(1 + r[1][1] - r[0][0] - r[2][2]) * 2;
            rotation = {(r[0][1] + r[1][0]) / s, s / 4, (r[1][2] + r[2][1]) / s, (r[2][0] - r[0][2]) / s};
        }
        else
        {
            const float s = std::sqrt(1 + r[2][2] - r[0][0] - r[1][1]) * 2;
            rotation = {(r[0][2] + r[2][0]) / s, (r[1][2] + r[2][1]) / s, s / 4, (r[0][1] - r[1][0]) / s};
        }
    }
}
