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
}
