#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <span>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"

// スクリプトが使う、物理の検索。メインスレッドで、システムの Update から呼ぶ。
//
// - 位置、向き、点、法線はワールドの値。法線は、当たった相手の外を向く。距離はメートル。
// - 向きは、長さで割って使う。長さが 0 なら当たらない。距離が 0 以下でも当たらない。
// - 数でない値、無限大の位置や大きさ、負の大きさを渡すと、当たらない。大きさが 0 の形は、点として調べる。
// - 始点を含む形と、始めから重なる形には当たらない。奥の形には当たる。
// - 結果は Collider ごとに 1 件。Collider だけのエンティティでは、entity と collider が同じになる。
// - 一覧は、距離の近い順。同じなら、体の GUID、Collider の GUID、Collider の種類（Box、Sphere、Capsule）の順。
//   配列より多く当たると、近いものから配列の数だけ入る。
// - 位置は、前の刻みの物理の値で判定する。同じフレームで書いた Transform は、次の刻みから効く。
//   同じフレームで作った Collider と、大きさ、レイヤー、Is Trigger、有効を変えた Collider は、すぐ効く。
// - 再生していないあいだは、当たらない。Rigidbody も Collider も無いシーンでも、当たらない。
// - 当たる数が 256 を超えない限り、呼ぶことではヒープを確保しない。
namespace SDEngine::Scene
{
    class Scene;

    // Ignore Raycast（2 番）を除く全部のレイヤー。
    inline constexpr uint32_t DEFAULT_RAYCAST_LAYERS = ~(1u << 2);

    struct QueryOptions
    {
        // ビット n が 1 なら、レイヤー n の Collider に当てる。Collider のエンティティのレイヤーで見る。
        uint32_t layer_mask = DEFAULT_RAYCAST_LAYERS;
        // 偽なら、Is Trigger の Collider を通す。
        bool hits_triggers = true;
    };

    struct RaycastHit
    {
        // 体のエンティティ（Rigidbody のエンティティか、Rigidbody の無い Collider のエンティティ）。
        Guid entity;
        // 当たった Collider のエンティティ。
        Guid collider;
        Vector3 point;
        Vector3 normal;
        float distance = 0.0f;
    };

    struct ColliderHit
    {
        Guid entity;
        Guid collider;
    };

    inline constexpr float INFINITE_QUERY_DISTANCE = std::numeric_limits<float>::infinity();

    [[nodiscard]] std::optional<RaycastHit> Raycast(Scene& scene, const Vector3& origin, const Vector3& direction,
                                                    float max_distance = INFINITE_QUERY_DISTANCE,
                                                    const QueryOptions& options = {});
    // 当たった全部を hits に書き、書いた数を返す。
    [[nodiscard]] uint32_t RaycastAll(Scene& scene, const Vector3& origin, const Vector3& direction,
                                      std::span<RaycastHit> hits, float max_distance = INFINITE_QUERY_DISTANCE,
                                      const QueryOptions& options = {});
    // 球を direction へ動かして、最初に当たる Collider を返す。point は、相手の表面の点。
    [[nodiscard]] std::optional<RaycastHit> SphereCast(Scene& scene, const Vector3& origin, float radius,
                                                       const Vector3& direction,
                                                       float max_distance = INFINITE_QUERY_DISTANCE,
                                                       const QueryOptions& options = {});
    // rotation は、長さが 1 でなくてもよい。長さで割って使う。全部が 0 なら、回転なし。
    [[nodiscard]] std::optional<RaycastHit> BoxCast(Scene& scene, const Vector3& center, const Vector3& half_extents,
                                                    const Vector3& direction, const Quaternion& rotation = {},
                                                    float max_distance = INFINITE_QUERY_DISTANCE,
                                                    const QueryOptions& options = {});
    // point_a と point_b は、両端の球の中心。同じ点なら、球として調べる。
    [[nodiscard]] std::optional<RaycastHit> CapsuleCast(Scene& scene, const Vector3& point_a, const Vector3& point_b,
                                                        float radius, const Vector3& direction,
                                                        float max_distance = INFINITE_QUERY_DISTANCE,
                                                        const QueryOptions& options = {});

    // 形に重なる Collider を hits に書き、書いた数を返す。
    [[nodiscard]] uint32_t OverlapSphere(Scene& scene, const Vector3& center, float radius, std::span<ColliderHit> hits,
                                         const QueryOptions& options = {});
    [[nodiscard]] uint32_t OverlapBox(Scene& scene, const Vector3& center, const Vector3& half_extents,
                                      const Quaternion& rotation, std::span<ColliderHit> hits,
                                      const QueryOptions& options = {});
    [[nodiscard]] uint32_t OverlapCapsule(Scene& scene, const Vector3& point_a, const Vector3& point_b, float radius,
                                          std::span<ColliderHit> hits, const QueryOptions& options = {});
}
