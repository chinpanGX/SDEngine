#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "Asset/ModelData.h"
#include "Core/Math.h"

namespace SDEngine::Tests
{
    // CPU の総当たりのレイキャスト（Möller-Trumbore。double で解く）。RT の影（FR-GI-01）の参照として使う。
    // 三角形は、ワールド座標へ変換して持つ。向きは見ない（両面）。
    class ReferenceRaycaster
    {
      public:
        struct Hit
        {
            double t = 0.0;
            // ワールドの面の法線（単位。レイの向きと逆側へ向ける）。
            Float3 normal;
            uint32_t instance = 0;
        };

        // 行ベクトルの world で変換した三角形を足す。instance は当たりに返す番号。
        void AddMesh(std::span<const Asset::Vertex> vertices, std::span<const uint32_t> indices, const Matrix4x4& world,
                     uint32_t instance);

        // [t_min, t_max] で最も近い当たり。direction は単位でなくてよい（t はその長さ単位）。
        [[nodiscard]] std::optional<Hit> Raycast(const Float3& origin, const Float3& direction, double t_min,
                                                 double t_max) const;

        // [t_min, t_max] に当たりが 1 つでもあるか。
        [[nodiscard]] bool Occluded(const Float3& origin, const Float3& direction, double t_min, double t_max) const;

        [[nodiscard]] size_t GetTriangleCount() const noexcept
        {
            return this->triangles.size();
        }

      private:
        struct Triangle
        {
            double a[3];
            double edge1[3];
            double edge2[3];
            uint32_t instance = 0;
        };

        // 当たれば t を返す（Triangle の面の向きは問わない）。
        [[nodiscard]] static bool Intersect(const Triangle& triangle, const double origin[3], const double direction[3],
                                            double t_min, double t_max, double& t_out);

        std::vector<Triangle> triangles;
    };
}
