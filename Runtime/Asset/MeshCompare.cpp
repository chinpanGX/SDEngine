#include "pch.h"

#include "Asset/MeshCompare.h"

#include <meshoptimizer.h>

namespace SDEngine::Asset
{
    uint64_t CountUniqueVertices(const ModelData& model)
    {
        static_assert(sizeof(Vertex) == 32, "頂点に詰め物（padding）があると、ビット比較が揺れる");
        uint64_t unique = 0;
        for (const MeshData& mesh : model.meshes)
        {
            for (const MeshPrimitive& primitive : mesh.primitives)
            {
                if (primitive.vertices.empty())
                {
                    continue;
                }
                std::vector<unsigned int> remap(primitive.vertices.size());
                unique +=
                    meshopt_generateVertexRemap(remap.data(), nullptr, primitive.vertices.size(),
                                                primitive.vertices.data(), primitive.vertices.size(), sizeof(Vertex));
            }
        }
        return unique;
    }
}
