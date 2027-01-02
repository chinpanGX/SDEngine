#include "pch.h"

#include "Physics/MeshShape.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>

#pragma warning(push, 0)
#include <Jolt/Jolt.h>

#include <Jolt/Geometry/AABox.h>
#include <Jolt/Geometry/IndexedTriangle.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#pragma warning(pop)

#include "Physics/JoltRuntime.h"
#include "Physics/MeshShapeImpl.h"
#include "Physics/ShapeData.h"

namespace SDEngine::Physics
{
    namespace
    {
        // 凸の形の外接の箱が、頂点の外接の箱からこれより離れたら、点を選び直す。メートル。
        constexpr float HULL_BOUNDS_TOLERANCE = 0.005f;

        using PositionKey = std::array<float, 3>;

        [[nodiscard]] bool IsFiniteValue(const Float3& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        [[nodiscard]] Float3 ScaleVertex(const Float3& value, const Vector3& scale)
        {
            // 0 を足して、-0 を 0 にする。同じ位置の頂点を、1 つにまとめるため。
            return {value.x * scale.x + 0.0f, value.y * scale.y + 0.0f, value.z * scale.z + 0.0f};
        }

        [[nodiscard]] Bounds ToBounds(const JPH::Shape& shape)
        {
            // Jolt の外接の箱は、重心から見た値。
            const JPH::AABox box = shape.GetLocalBounds();
            const JPH::Vec3 min = box.mMin + shape.GetCenterOfMass();
            const JPH::Vec3 max = box.mMax + shape.GetCenterOfMass();
            return {{min.GetX(), min.GetY(), min.GetZ()}, {max.GetX(), max.GetY(), max.GetZ()}};
        }

        [[nodiscard]] bool IsNear(const Bounds& a, const Bounds& b, float tolerance)
        {
            return std::abs(a.min.x - b.min.x) <= tolerance && std::abs(a.min.y - b.min.y) <= tolerance &&
                   std::abs(a.min.z - b.min.z) <= tolerance && std::abs(a.max.x - b.max.x) <= tolerance &&
                   std::abs(a.max.y - b.max.y) <= tolerance && std::abs(a.max.z - b.max.z) <= tolerance;
        }

        thread_local uint32_t create_count = 0;

        void AppendSegment(std::vector<Float3>& line_points, const Float3& a, const Float3& b)
        {
            line_points.push_back(a);
            line_points.push_back(b);
        }

        // 同じ位置の頂点に、同じ番号を付ける。positions には、番号の順に位置が入る。
        [[nodiscard]] std::vector<uint32_t> Weld(std::span<const Float3> vertices, const Vector3& scale,
                                                 std::vector<Float3>& positions)
        {
            std::map<PositionKey, uint32_t> ids;
            std::vector<uint32_t> result(vertices.size());
            for (size_t i = 0; i < vertices.size(); ++i)
            {
                const Float3 position = ScaleVertex(vertices[i], scale);
                const auto [found, is_new] =
                    ids.try_emplace(PositionKey{position.x, position.y, position.z}, static_cast<uint32_t>(ids.size()));
                if (is_new)
                {
                    positions.push_back(position);
                }
                result[i] = found->second;
            }
            return result;
        }

        [[nodiscard]] JPH::Ref<JPH::Shape> CreateHull(const JPH::Array<JPH::Vec3>& points, float density)
        {
            JPH::ConvexHullShapeSettings settings(points);
            // スタックに置いた設定を、参照の数が 0 になったときに delete させない。
            settings.SetEmbedded();
            settings.mUserData = SHARED_SHAPE;
            settings.SetDensity(density);
            const JPH::ShapeSettings::ShapeResult result = settings.Create();
            return result.HasError() ? nullptr : result.Get();
        }

        // 6 つの向きの端の点を先に選ぶ。残りは、選んだ点からいちばん遠い点を 1 つずつ足す。
        // 端の点を落とさずに、全体に散らばった点を残すため。
        [[nodiscard]] JPH::Array<JPH::Vec3> SelectHullPoints(const JPH::Array<JPH::Vec3>& points, size_t max_count)
        {
            std::array<size_t, 6> extremes{};
            for (size_t i = 1; i < points.size(); ++i)
            {
                for (JPH::uint axis = 0; axis < 3; ++axis)
                {
                    if (points[i][axis] < points[extremes[axis * 2]][axis])
                    {
                        extremes[axis * 2] = i;
                    }
                    if (points[i][axis] > points[extremes[axis * 2 + 1]][axis])
                    {
                        extremes[axis * 2 + 1] = i;
                    }
                }
            }
            constexpr float SELECTED = -1.0f;
            std::vector<float> distances(points.size(), std::numeric_limits<float>::max());
            JPH::Array<JPH::Vec3> selected;
            selected.reserve(max_count);
            const auto select = [&](size_t index) {
                selected.push_back(points[index]);
                distances[index] = SELECTED;
                for (size_t i = 0; i < points.size(); ++i)
                {
                    if (distances[i] != SELECTED)
                    {
                        distances[i] = std::min(distances[i], (points[i] - points[index]).LengthSq());
                    }
                }
            };
            for (const size_t index : extremes)
            {
                if (distances[index] != SELECTED)
                {
                    select(index);
                }
            }
            while (selected.size() < max_count)
            {
                const auto farthest = std::ranges::max_element(distances);
                if (*farthest <= 0.0f)
                {
                    break;
                }
                select(static_cast<size_t>(farthest - distances.begin()));
            }
            return selected;
        }

        [[nodiscard]] bool BuildConvex(MeshShape::Impl& impl, std::span<const Float3> vertices,
                                       std::span<const uint32_t> indices, const Vector3& scale)
        {
            std::vector<bool> is_used(vertices.size(), false);
            for (const uint32_t index : indices)
            {
                is_used[index] = true;
            }
            std::set<PositionKey> unique;
            JPH::Array<JPH::Vec3> points;
            Bounds vertex_bounds;
            for (size_t i = 0; i < vertices.size(); ++i)
            {
                const Float3 position = ScaleVertex(vertices[i], scale);
                if (is_used[i] && unique.insert(PositionKey{position.x, position.y, position.z}).second)
                {
                    points.push_back(JPH::Vec3(position.x, position.y, position.z));
                    vertex_bounds.min = {std::min(vertex_bounds.min.x, position.x),
                                         std::min(vertex_bounds.min.y, position.y),
                                         std::min(vertex_bounds.min.z, position.z)};
                    vertex_bounds.max = {std::max(vertex_bounds.max.x, position.x),
                                         std::max(vertex_bounds.max.y, position.y),
                                         std::max(vertex_bounds.max.z, position.z)};
                }
            }
            if (points.size() < 3)
            {
                return false;
            }
            JPH::Ref<JPH::Shape> shape = CreateHull(points, 1.0f);
            // Jolt は、頂点の上限を超えると、途中までの凸の形を成功として返す。端の点が入っていないことがある。
            if (shape == nullptr || !IsNear(ToBounds(*shape), vertex_bounds, HULL_BOUNDS_TOLERANCE))
            {
                points = SelectHullPoints(points, JPH::ConvexHullShape::cMaxPointsInHull);
                shape = CreateHull(points, 1.0f);
            }
            if (shape == nullptr)
            {
                return false;
            }
            // Trigger を、体の質量と重心に入れないための形。共有する形は、体ごとに密度を変えられない。
            const JPH::Ref<JPH::Shape> trigger_shape = CreateHull(points, 0.0f);
            if (trigger_shape == nullptr)
            {
                return false;
            }
            impl.bounds = ToBounds(*shape);

            const JPH::ConvexHullShape& hull = static_cast<const JPH::ConvexHullShape&>(*shape);
            const JPH::Vec3 center = hull.GetCenterOfMass();
            const auto get_point = [&](JPH::uint index) {
                const JPH::Vec3 point = hull.GetPoint(index) + center;
                return Float3{point.GetX(), point.GetY(), point.GetZ()};
            };
            std::set<std::pair<JPH::uint, JPH::uint>> edges;
            std::vector<JPH::uint> face(hull.GetNumPoints());
            for (JPH::uint i = 0; i < hull.GetNumFaces(); ++i)
            {
                const JPH::uint count = hull.GetFaceVertices(i, static_cast<JPH::uint>(face.size()), face.data());
                for (JPH::uint j = 0; j < count; ++j)
                {
                    const JPH::uint a = face[j];
                    const JPH::uint b = face[(j + 1) % count];
                    if (edges.emplace(std::min(a, b), std::max(a, b)).second)
                    {
                        AppendSegment(impl.line_points, get_point(a), get_point(b));
                    }
                }
            }
            impl.shape = shape;
            impl.trigger_shape = trigger_shape;
            return true;
        }

        [[nodiscard]] bool BuildTriangles(MeshShape::Impl& impl, std::span<const Float3> vertices,
                                          std::span<const uint32_t> indices, const Vector3& scale)
        {
            // 同じ位置の頂点を 1 つにしてから渡す。Jolt は、頂点の番号で辺の共有を調べる。面ごとに頂点を分けた
            // メッシュをそのまま渡すと、平らな面の中の辺も角とみなし、辺の近くで斜めの法線の接触を出す。
            std::vector<Float3> positions;
            const std::vector<uint32_t> ids = Weld(vertices, scale, positions);
            JPH::VertexList jolt_vertices;
            jolt_vertices.reserve(positions.size());
            for (const Float3& position : positions)
            {
                jolt_vertices.push_back(JPH::Float3(position.x, position.y, position.z));
            }
            // 鏡写しでは、表と裏が逆になる。添字の順を入れ替えて、表を保つ。
            const bool is_mirrored = scale.x * scale.y * scale.z < 0.0f;
            JPH::IndexedTriangleList triangles;
            triangles.reserve(indices.size() / 3);
            for (size_t i = 0; i + 2 < indices.size(); i += 3)
            {
                triangles.push_back(JPH::IndexedTriangle(ids[indices[i]], ids[indices[i + (is_mirrored ? 2 : 1)]],
                                                         ids[indices[i + (is_mirrored ? 1 : 2)]], 0));
            }
            // つぶれた三角形は、ここで Jolt が除く。
            JPH::MeshShapeSettings settings(std::move(jolt_vertices), std::move(triangles));
            settings.SetEmbedded();
            settings.mUserData = SHARED_SHAPE;
            if (settings.mIndexedTriangles.empty())
            {
                return false;
            }
            const JPH::ShapeSettings::ShapeResult result = settings.Create();
            if (result.HasError())
            {
                return false;
            }
            impl.shape = result.Get();
            impl.bounds = ToBounds(*impl.shape);

            std::set<std::pair<uint32_t, uint32_t>> edges;
            for (size_t i = 0; i + 2 < indices.size(); i += 3)
            {
                const std::array<uint32_t, 3> corners{ids[indices[i]], ids[indices[i + 1]], ids[indices[i + 2]]};
                if (corners[0] == corners[1] || corners[1] == corners[2] || corners[2] == corners[0])
                {
                    continue;
                }
                for (size_t j = 0; j < 3; ++j)
                {
                    const uint32_t a = corners[j];
                    const uint32_t b = corners[(j + 1) % 3];
                    if (edges.emplace(std::min(a, b), std::max(a, b)).second)
                    {
                        AppendSegment(impl.line_points, positions[a], positions[b]);
                    }
                }
            }
            return true;
        }
    }

    MeshShape::MeshShape(std::unique_ptr<const Impl> impl) : impl(std::move(impl))
    {
    }

    MeshShape::~MeshShape() = default;

    Result<std::shared_ptr<const MeshShape>, PhysicsError> MeshShape::Create(std::span<const Float3> vertices,
                                                                             std::span<const uint32_t> indices,
                                                                             const Vector3& scale, bool is_convex)
    {
        ++create_count;
        // 線の表示が、物理の世界より先に形を作ることがある。
        InitializeJolt();
        const bool is_valid_scale = std::isfinite(scale.x) && std::isfinite(scale.y) && std::isfinite(scale.z) &&
                                    scale.x != 0.0f && scale.y != 0.0f && scale.z != 0.0f;
        if (!is_valid_scale || indices.empty() || indices.size() % 3 != 0)
        {
            return std::unexpected(PhysicsError::InvalidShape);
        }
        for (const uint32_t index : indices)
        {
            if (index >= vertices.size())
            {
                return std::unexpected(PhysicsError::InvalidShape);
            }
        }
        for (const Float3& vertex : vertices)
        {
            // Jolt は、数でない値を assert で止める。
            if (!IsFiniteValue(vertex) || !IsFiniteValue(ScaleVertex(vertex, scale)))
            {
                return std::unexpected(PhysicsError::InvalidShape);
            }
        }
        std::unique_ptr<Impl> created = std::make_unique<Impl>();
        created->is_convex = is_convex;
        const bool is_built = is_convex ? BuildConvex(*created, vertices, indices, scale)
                                        : BuildTriangles(*created, vertices, indices, scale);
        if (!is_built)
        {
            return std::unexpected(PhysicsError::InvalidShape);
        }
        return std::make_shared<const MeshShape>(std::move(created));
    }

    uint32_t MeshShape::GetCreateCountOnThisThread() noexcept
    {
        return create_count;
    }

    bool MeshShape::IsConvex() const noexcept
    {
        return this->impl->is_convex;
    }

    const Bounds& MeshShape::GetBounds() const noexcept
    {
        return this->impl->bounds;
    }

    const std::vector<Float3>& MeshShape::GetLinePoints() const noexcept
    {
        return this->impl->line_points;
    }

    const MeshShape::Impl& MeshShape::GetImpl() const noexcept
    {
        return *this->impl;
    }
}
