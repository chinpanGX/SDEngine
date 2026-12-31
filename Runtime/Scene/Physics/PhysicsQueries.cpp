#include "pch.h"
#include "Scene/Physics/PhysicsQueries.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 大きさが 0 の形は、この大きさにして調べる。物理の世界は、0 の形を受けないため。メートル。
        constexpr float MIN_QUERY_SIZE = 0.0001f;

        [[nodiscard]] bool IsFinite(const Vector3& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        [[nodiscard]] bool IsFinite(const Quaternion& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) && std::isfinite(value.w);
        }

        // 負の値と、数でない値と、無限大は使えない。
        [[nodiscard]] bool IsValidSize(float value)
        {
            return std::isfinite(value) && value >= 0.0f;
        }

        [[nodiscard]] std::optional<Vector3> Normalize(const Vector3& direction)
        {
            if (!IsFinite(direction))
            {
                return std::nullopt;
            }
            // float の 2 乗は、大きい値であふれる。
            const double x = direction.x;
            const double y = direction.y;
            const double z = direction.z;
            const double length = std::sqrt(x * x + y * y + z * z);
            if (!(length > 0.0))
            {
                return std::nullopt;
            }
            return Vector3{static_cast<float>(x / length), static_cast<float>(y / length),
                           static_cast<float>(z / length)};
        }

        [[nodiscard]] std::optional<Physics::ShapeDesc> MakeSphere(const Vector3& center, float radius)
        {
            if (!IsFinite(center) || !IsValidSize(radius))
            {
                return std::nullopt;
            }
            Physics::ShapeDesc shape;
            shape.type = Physics::ShapeType::Sphere;
            shape.radius = std::max(radius, MIN_QUERY_SIZE);
            shape.position = center;
            return shape;
        }

        [[nodiscard]] std::optional<Physics::ShapeDesc> MakeBox(const Vector3& center, const Vector3& half_extents,
                                                                const Quaternion& rotation)
        {
            if (!IsFinite(center) || !IsFinite(rotation) || !IsValidSize(half_extents.x) ||
                !IsValidSize(half_extents.y) || !IsValidSize(half_extents.z))
            {
                return std::nullopt;
            }
            Physics::ShapeDesc shape;
            shape.type = Physics::ShapeType::Box;
            shape.half_extents = {std::max(half_extents.x, MIN_QUERY_SIZE), std::max(half_extents.y, MIN_QUERY_SIZE),
                                  std::max(half_extents.z, MIN_QUERY_SIZE)};
            shape.position = center;
            shape.rotation = rotation;
            return shape;
        }

        [[nodiscard]] std::optional<Physics::ShapeDesc> MakeCapsule(const Vector3& point_a, const Vector3& point_b,
                                                                    float radius)
        {
            if (!IsFinite(point_a) || !IsFinite(point_b) || !IsValidSize(radius))
            {
                return std::nullopt;
            }
            const double x = static_cast<double>(point_b.x) - point_a.x;
            const double y = static_cast<double>(point_b.y) - point_a.y;
            const double z = static_cast<double>(point_b.z) - point_a.z;
            const double length = std::sqrt(x * x + y * y + z * z);
            Physics::ShapeDesc shape;
            shape.type = Physics::ShapeType::Capsule;
            shape.radius = std::max(radius, MIN_QUERY_SIZE);
            shape.position = {static_cast<float>((static_cast<double>(point_a.x) + point_b.x) * 0.5),
                              static_cast<float>((static_cast<double>(point_a.y) + point_b.y) * 0.5),
                              static_cast<float>((static_cast<double>(point_a.z) + point_b.z) * 0.5)};
            if (!IsFinite(shape.position) || !std::isfinite(length))
            {
                return std::nullopt;
            }
            shape.half_height = static_cast<float>(length * 0.5);
            if (length > 0.0)
            {
                // カプセルの軸（ローカルの Y）を、2 点を結ぶ向きへ回す。(0,1,0) から向きへの、いちばん短い回転。
                const double w = 1.0 + y / length;
                // 真下を向くときは、回す軸が決まらない。X 軸のまわりに半回転する。
                shape.rotation = w > 1e-6 ? Quaternion{static_cast<float>(z / length), 0.0f,
                                                       static_cast<float>(-x / length), static_cast<float>(w)}
                                          : Quaternion{1.0f, 0.0f, 0.0f, 0.0f};
            }
            return shape;
        }

        // 調べる世界。無ければ nullptr。世界が無いか、設定をまだ入れていないときは、再生中だけ作る。
        [[nodiscard]] PhysicsScene* FindQueryScene(Scene& scene)
        {
            PhysicsScene* physics = scene.GetPhysicsScene();
            if (physics == nullptr || !physics->HasAppliedSettings())
            {
                const Asset::PhysicsManagerSettings* const settings = scene.GetPlayPhysicsSettings();
                if (settings == nullptr)
                {
                    return nullptr;
                }
                physics = PreparePhysicsScene(scene, *settings);
                if (physics == nullptr)
                {
                    return nullptr;
                }
            }
            physics->SyncForQuery(scene);
            return physics;
        }

        [[nodiscard]] auto GetOrder(const QueryBuffers::Entry& entry)
        {
            return std::tie(entry.distance, entry.target.entity, entry.target.collider, entry.target.type);
        }

        // 並べてから、配列の数だけ書く。途中で打ち切らない。世界が返す順は決まっていないので、同じ距離の相手が、
        // 体を足した順で変わるため。
        void SortEntries(QueryBuffers& buffers)
        {
            std::ranges::sort(buffers.entries, [](const QueryBuffers::Entry& a, const QueryBuffers::Entry& b) {
                return GetOrder(a) < GetOrder(b);
            });
        }

        [[nodiscard]] bool IsSameTarget(const QueryBuffers::Entry& a, const QueryBuffers::Entry& b)
        {
            return std::tie(a.target.entity, a.target.collider, a.target.type) ==
                   std::tie(b.target.entity, b.target.collider, b.target.type);
        }

        // 三角形の形は、三角形ごとに当たりを返す。同じ Collider の 2 つ目からを消して、いちばん近い当たりだけを残す。
        // SortEntries のあとに呼ぶ。is_adjacent が真なら、同じ Collider が隣り合う並び（距離が全部同じ）。
        // 並びの中で詰めるので、ヒープを確保しない。
        void RemoveRepeatedColliders(QueryBuffers& buffers, bool is_adjacent)
        {
            size_t kept = 0;
            for (size_t index = 0; index < buffers.entries.size(); ++index)
            {
                bool is_repeated = false;
                for (size_t previous = is_adjacent && kept > 0 ? kept - 1 : 0; previous < kept && !is_repeated;
                     ++previous)
                {
                    is_repeated = IsSameTarget(buffers.entries[previous], buffers.entries[index]);
                }
                if (!is_repeated)
                {
                    buffers.entries[kept] = buffers.entries[index];
                    ++kept;
                }
            }
            buffers.entries.resize(kept);
        }

        // shape が空なら線、あれば形を動かして調べる。
        [[nodiscard]] uint32_t Cast(Scene& scene, const std::optional<Physics::ShapeDesc>& shape, const Vector3& origin,
                                    const Vector3& direction, float max_distance, const QueryOptions& options,
                                    std::span<RaycastHit> hits)
        {
            const std::optional<Vector3> unit = Normalize(direction);
            if (!unit.has_value() || !IsFinite(origin) || !(max_distance > 0.0f))
            {
                return 0;
            }
            PhysicsScene* const physics = FindQueryScene(scene);
            if (physics == nullptr)
            {
                return 0;
            }
            QueryBuffers& buffers = physics->GetQueryBuffers();
            buffers.hits.clear();
            buffers.entries.clear();
            const Physics::QueryFilter filter{options.layer_mask, options.hits_triggers};
            if (shape.has_value())
            {
                physics->GetWorld().CastShape(*shape, *unit, max_distance, filter, buffers.hits);
            }
            else
            {
                physics->GetWorld().CastRay(origin, *unit, max_distance, filter, buffers.hits);
            }
            for (const Physics::QueryHit& hit : buffers.hits)
            {
                const std::optional<QueryTarget> target = physics->FindQueryTarget(scene, hit.body, hit.shape_index);
                if (target.has_value())
                {
                    buffers.entries.push_back({*target, hit.point, hit.normal, hit.distance});
                }
            }
            SortEntries(buffers);
            RemoveRepeatedColliders(buffers, false);
            const size_t count = std::min(hits.size(), buffers.entries.size());
            for (size_t index = 0; index < count; ++index)
            {
                const QueryBuffers::Entry& entry = buffers.entries[index];
                hits[index] =
                    RaycastHit{entry.target.entity, entry.target.collider, entry.point, entry.normal, entry.distance};
            }
            return static_cast<uint32_t>(count);
        }

        [[nodiscard]] std::optional<RaycastHit> CastNearest(Scene& scene,
                                                            const std::optional<Physics::ShapeDesc>& shape,
                                                            const Vector3& origin, const Vector3& direction,
                                                            float max_distance, const QueryOptions& options)
        {
            RaycastHit hit;
            if (Cast(scene, shape, origin, direction, max_distance, options, std::span<RaycastHit>(&hit, 1)) == 0)
            {
                return std::nullopt;
            }
            return hit;
        }

        [[nodiscard]] uint32_t Overlap(Scene& scene, const std::optional<Physics::ShapeDesc>& shape,
                                       const QueryOptions& options, std::span<ColliderHit> hits)
        {
            if (!shape.has_value())
            {
                return 0;
            }
            PhysicsScene* const physics = FindQueryScene(scene);
            if (physics == nullptr)
            {
                return 0;
            }
            QueryBuffers& buffers = physics->GetQueryBuffers();
            buffers.overlaps.clear();
            buffers.entries.clear();
            physics->GetWorld().OverlapShape(*shape, Physics::QueryFilter{options.layer_mask, options.hits_triggers},
                                             buffers.overlaps);
            for (const Physics::OverlapHit& hit : buffers.overlaps)
            {
                const std::optional<QueryTarget> target = physics->FindQueryTarget(scene, hit.body, hit.shape_index);
                if (target.has_value())
                {
                    buffers.entries.push_back({*target, {}, {}, 0.0f});
                }
            }
            SortEntries(buffers);
            RemoveRepeatedColliders(buffers, true);
            const size_t count = std::min(hits.size(), buffers.entries.size());
            for (size_t index = 0; index < count; ++index)
            {
                hits[index] = ColliderHit{buffers.entries[index].target.entity, buffers.entries[index].target.collider};
            }
            return static_cast<uint32_t>(count);
        }
    }

    std::optional<RaycastHit> Raycast(Scene& scene, const Vector3& origin, const Vector3& direction, float max_distance,
                                      const QueryOptions& options)
    {
        return CastNearest(scene, std::nullopt, origin, direction, max_distance, options);
    }

    uint32_t RaycastAll(Scene& scene, const Vector3& origin, const Vector3& direction, std::span<RaycastHit> hits,
                        float max_distance, const QueryOptions& options)
    {
        return Cast(scene, std::nullopt, origin, direction, max_distance, options, hits);
    }

    std::optional<RaycastHit> SphereCast(Scene& scene, const Vector3& origin, float radius, const Vector3& direction,
                                         float max_distance, const QueryOptions& options)
    {
        const std::optional<Physics::ShapeDesc> shape = MakeSphere(origin, radius);
        if (!shape.has_value())
        {
            return std::nullopt;
        }
        return CastNearest(scene, shape, origin, direction, max_distance, options);
    }

    std::optional<RaycastHit> BoxCast(Scene& scene, const Vector3& center, const Vector3& half_extents,
                                      const Vector3& direction, const Quaternion& rotation, float max_distance,
                                      const QueryOptions& options)
    {
        const std::optional<Physics::ShapeDesc> shape = MakeBox(center, half_extents, rotation);
        if (!shape.has_value())
        {
            return std::nullopt;
        }
        return CastNearest(scene, shape, center, direction, max_distance, options);
    }

    std::optional<RaycastHit> CapsuleCast(Scene& scene, const Vector3& point_a, const Vector3& point_b, float radius,
                                          const Vector3& direction, float max_distance, const QueryOptions& options)
    {
        const std::optional<Physics::ShapeDesc> shape = MakeCapsule(point_a, point_b, radius);
        if (!shape.has_value())
        {
            return std::nullopt;
        }
        return CastNearest(scene, shape, shape->position, direction, max_distance, options);
    }

    uint32_t OverlapSphere(Scene& scene, const Vector3& center, float radius, std::span<ColliderHit> hits,
                           const QueryOptions& options)
    {
        return Overlap(scene, MakeSphere(center, radius), options, hits);
    }

    uint32_t OverlapBox(Scene& scene, const Vector3& center, const Vector3& half_extents, const Quaternion& rotation,
                        std::span<ColliderHit> hits, const QueryOptions& options)
    {
        return Overlap(scene, MakeBox(center, half_extents, rotation), options, hits);
    }

    uint32_t OverlapCapsule(Scene& scene, const Vector3& point_a, const Vector3& point_b, float radius,
                            std::span<ColliderHit> hits, const QueryOptions& options)
    {
        return Overlap(scene, MakeCapsule(point_a, point_b, radius), options, hits);
    }
}
