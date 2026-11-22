#include <doctest/doctest.h>

#include "Asset/MeshCompare.h"
#include "Asset/ModelData.h"

namespace
{
    using SDEngine::Asset::MeshData;
    using SDEngine::Asset::MeshPrimitive;
    using SDEngine::Asset::ModelData;
    using SDEngine::Asset::Vertex;

    Vertex MakeVertex(float x, float y, float u, float v)
    {
        return {.position = {x, y, 0}, .normal = {0, 0, -1}, .uv = {u, v}};
    }
}

TEST_CASE("vertices with the same position, normal and UV are counted once")
{
    // 2 枚の三角形で、2 頂点を共有する四角形。頂点 6 個（共有なし）で作る。
    MeshPrimitive quad;
    quad.vertices = {MakeVertex(0, 0, 0, 0), MakeVertex(0, 1, 0, 1), MakeVertex(1, 1, 1, 1),
                     MakeVertex(0, 0, 0, 0), MakeVertex(1, 1, 1, 1), MakeVertex(1, 0, 1, 0)};
    quad.indices = {0, 1, 2, 3, 4, 5};
    ModelData model;
    model.meshes.push_back(MeshData{.primitives = {quad}, .name = "quad"});
    CHECK(SDEngine::Asset::CountUniqueVertices(model) == 4);
}

TEST_CASE("vertices that differ only in UV are different vertices")
{
    // 位置と法線が同じでも、UV が違えば別の頂点（UV の継ぎ目）。
    MeshPrimitive primitive;
    primitive.vertices = {MakeVertex(0, 0, 0, 0), MakeVertex(0, 0, 1, 0), MakeVertex(1, 0, 0, 0)};
    primitive.indices = {0, 1, 2};
    ModelData model;
    model.meshes.push_back(MeshData{.primitives = {primitive}, .name = "seam"});
    CHECK(SDEngine::Asset::CountUniqueVertices(model) == 3);
}

TEST_CASE("an empty model has no vertices")
{
    CHECK(SDEngine::Asset::CountUniqueVertices(ModelData{}) == 0);
}
