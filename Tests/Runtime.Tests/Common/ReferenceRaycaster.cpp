#include "Common/ReferenceRaycaster.h"

#include <cmath>

namespace SDEngine::Tests
{
    void ReferenceRaycaster::AddMesh(std::span<const Asset::Vertex> vertices, std::span<const uint32_t> indices,
                                     const Matrix4x4& world, uint32_t instance)
    {
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            const Float3 p0 = TransformPoint(vertices[indices[i]].position, world);
            const Float3 p1 = TransformPoint(vertices[indices[i + 1]].position, world);
            const Float3 p2 = TransformPoint(vertices[indices[i + 2]].position, world);
            Triangle triangle;
            triangle.a[0] = p0.x;
            triangle.a[1] = p0.y;
            triangle.a[2] = p0.z;
            triangle.edge1[0] = static_cast<double>(p1.x) - p0.x;
            triangle.edge1[1] = static_cast<double>(p1.y) - p0.y;
            triangle.edge1[2] = static_cast<double>(p1.z) - p0.z;
            triangle.edge2[0] = static_cast<double>(p2.x) - p0.x;
            triangle.edge2[1] = static_cast<double>(p2.y) - p0.y;
            triangle.edge2[2] = static_cast<double>(p2.z) - p0.z;
            triangle.instance = instance;
            this->triangles.push_back(triangle);
        }
    }

    bool ReferenceRaycaster::Intersect(const Triangle& triangle, const double origin[3], const double direction[3],
                                       double t_min, double t_max, double& t_out)
    {
        const double* e1 = triangle.edge1;
        const double* e2 = triangle.edge2;
        const double p[3] = {direction[1] * e2[2] - direction[2] * e2[1], direction[2] * e2[0] - direction[0] * e2[2],
                             direction[0] * e2[1] - direction[1] * e2[0]};
        const double det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
        if (std::abs(det) < 1e-14)
        {
            return false;
        }
        const double inverse = 1.0 / det;
        const double s[3] = {origin[0] - triangle.a[0], origin[1] - triangle.a[1], origin[2] - triangle.a[2]};
        const double u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * inverse;
        if (u < 0.0 || u > 1.0)
        {
            return false;
        }
        const double q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]};
        const double v = (direction[0] * q[0] + direction[1] * q[1] + direction[2] * q[2]) * inverse;
        if (v < 0.0 || u + v > 1.0)
        {
            return false;
        }
        const double t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inverse;
        if (t < t_min || t > t_max)
        {
            return false;
        }
        t_out = t;
        return true;
    }

    std::optional<ReferenceRaycaster::Hit> ReferenceRaycaster::Raycast(const Float3& origin, const Float3& direction,
                                                                       double t_min, double t_max) const
    {
        const double o[3] = {origin.x, origin.y, origin.z};
        const double d[3] = {direction.x, direction.y, direction.z};
        const Triangle* nearest = nullptr;
        double best = t_max;
        for (const Triangle& triangle : this->triangles)
        {
            double t = 0.0;
            if (Intersect(triangle, o, d, t_min, best, t))
            {
                best = t;
                nearest = &triangle;
            }
        }
        if (nearest == nullptr)
        {
            return std::nullopt;
        }
        double n[3] = {nearest->edge1[1] * nearest->edge2[2] - nearest->edge1[2] * nearest->edge2[1],
                       nearest->edge1[2] * nearest->edge2[0] - nearest->edge1[0] * nearest->edge2[2],
                       nearest->edge1[0] * nearest->edge2[1] - nearest->edge1[1] * nearest->edge2[0]};
        const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        const double facing = (n[0] * d[0] + n[1] * d[1] + n[2] * d[2]) > 0.0 ? -1.0 : 1.0;
        Hit hit;
        hit.t = best;
        hit.normal = {static_cast<float>(facing * n[0] / length), static_cast<float>(facing * n[1] / length),
                      static_cast<float>(facing * n[2] / length)};
        hit.instance = nearest->instance;
        return hit;
    }

    bool ReferenceRaycaster::Occluded(const Float3& origin, const Float3& direction, double t_min, double t_max) const
    {
        const double o[3] = {origin.x, origin.y, origin.z};
        const double d[3] = {direction.x, direction.y, direction.z};
        for (const Triangle& triangle : this->triangles)
        {
            double t = 0.0;
            if (Intersect(triangle, o, d, t_min, t_max, t))
            {
                return true;
            }
        }
        return false;
    }
}
