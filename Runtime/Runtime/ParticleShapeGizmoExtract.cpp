#include "Runtime/ParticleShapeGizmoExtract.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "Scene/Hierarchy.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticlePlayback.h"
#include "Scene/Particles/ParticleShape.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/Scene.h"

namespace SDEngine
{
    namespace
    {
        constexpr float RADIANS_PER_DEGREE = 0.017453292519943295f;
        constexpr float FULL_CIRCLE = 360.0f;
        // 1 周を 64 に分ける。軸の上の点を必ず通るので、線の箱が円より小さくならない。
        constexpr float DEGREES_PER_SEGMENT = FULL_CIRCLE / 64.0f;
        constexpr float CONE_LENGTH = 5.0f;
        // 90 度では、tan の値が決まらない。
        constexpr float MAX_CONE_LINE_ANGLE = 89.0f;

        constexpr Vector3 AXIS_X = {1.0f, 0.0f, 0.0f};
        constexpr Vector3 AXIS_Y = {0.0f, 1.0f, 0.0f};
        constexpr Vector3 AXIS_Z = {0.0f, 0.0f, 1.0f};

        // axis_u から axis_v へ回る円の上の点。z は、円の中心の位置。
        [[nodiscard]] Vector3 GetCirclePoint(const Vector3& axis_u, const Vector3& axis_v, float radius, float degrees,
                                             float z = 0.0f)
        {
            const float u = radius * std::cos(degrees * RADIANS_PER_DEGREE);
            const float v = radius * std::sin(degrees * RADIANS_PER_DEGREE);
            return {axis_u.x * u + axis_v.x * v, axis_u.y * u + axis_v.y * v, axis_u.z * u + axis_v.z * v + z};
        }

        struct ShapeLineWriter
        {
            const Scene::ParticleSystem& system;
            std::vector<Float3>& points;

            void AddLine(const Vector3& a, const Vector3& b)
            {
                for (const Vector3& point : {a, b})
                {
                    const Vector3 placed = Scene::TransformParticleShapePoint(this->system, point);
                    this->points.push_back({placed.x, placed.y, placed.z});
                }
            }

            // 終わりには、ちょうどの角度の点を置く。
            void AddArc(const Vector3& axis_u, const Vector3& axis_v, float radius, float degrees, float z = 0.0f)
            {
                const int32_t count = static_cast<int32_t>(std::ceil(degrees / DEGREES_PER_SEGMENT));
                for (int32_t index = 0; index < count; ++index)
                {
                    const float start = static_cast<float>(index) * DEGREES_PER_SEGMENT;
                    const float end = std::min(start + DEGREES_PER_SEGMENT, degrees);
                    this->AddLine(GetCirclePoint(axis_u, axis_v, radius, start, z),
                                  GetCirclePoint(axis_u, axis_v, radius, end, z));
                }
            }
        };

        // Cone と Circle の、粒の出る面（z = 0）の輪郭。
        void AppendFlatLines(ShapeLineWriter& writer, float radius, float arc)
        {
            const float thickness =
                Scene::LimitParticleValue(writer.system.shape_radius_thickness, Scene::PARTICLE_SHAPE_RADIUS_THICKNESS);
            // 粒は面積でむらなく出るので、内側の半径は割合の平方根になる。
            const float inner_radius = radius * std::sqrt(1.0f - thickness);
            writer.AddArc(AXIS_X, AXIS_Y, radius, arc);
            if (thickness < 1.0f)
            {
                writer.AddArc(AXIS_X, AXIS_Y, inner_radius, arc);
            }
            if (arc < FULL_CIRCLE)
            {
                for (const float end : {0.0f, arc})
                {
                    writer.AddLine(GetCirclePoint(AXIS_X, AXIS_Y, radius, end),
                                   GetCirclePoint(AXIS_X, AXIS_Y, inner_radius, end));
                }
            }
        }

        void AppendConeSides(ShapeLineWriter& writer, float radius, float arc)
        {
            const float angle = std::min(
                Scene::LimitParticleValue(writer.system.shape_angle, Scene::PARTICLE_SHAPE_ANGLE), MAX_CONE_LINE_ANGLE);
            const float end_radius = radius + CONE_LENGTH * std::tan(angle * RADIANS_PER_DEGREE);
            writer.AddArc(AXIS_X, AXIS_Y, end_radius, arc, CONE_LENGTH);
            for (const float side : {0.0f, 90.0f, 180.0f, 270.0f})
            {
                if (side <= arc)
                {
                    writer.AddLine(GetCirclePoint(AXIS_X, AXIS_Y, radius, side),
                                   GetCirclePoint(AXIS_X, AXIS_Y, end_radius, side, CONE_LENGTH));
                }
            }
        }

        // 1 辺 1 の立方体の、X、Y、Z に平行な辺を 4 本ずつ。
        void AppendBoxLines(ShapeLineWriter& writer)
        {
            for (const float a : {-0.5f, 0.5f})
            {
                for (const float b : {-0.5f, 0.5f})
                {
                    writer.AddLine({-0.5f, a, b}, {0.5f, a, b});
                    writer.AddLine({a, -0.5f, b}, {a, 0.5f, b});
                    writer.AddLine({a, b, -0.5f}, {a, b, 0.5f});
                }
            }
        }

        // 点を世界の位置に直す。描けない点が 1 つでもあれば false。
        [[nodiscard]] bool PlaceInWorld(Scene::Scene& scene, Scene::Entity entity, std::vector<Float3>& points)
        {
            const Scene::ParticleScales scales = Scene::ComputeParticleScales(scene, entity);
            const Matrix4x4 world = Scene::ComputeParticleWorld(scene, entity);
            // 粒は、出すときか描くときの一方だけで拡大する。もう一方は 1 なので、両方を掛けると粒と同じ位置になる。
            const Vector3& emit = scales.emit_position;
            const Vector3& draw = scales.draw_position;
            // NaN も偽になる。
            const auto is_drawable = [](float value) {
                return std::abs(value) <= RenderPipeline::ColliderGizmoRenderer::MAX_POINT_EXTENT;
            };
            for (Float3& point : points)
            {
                point = TransformPoint(
                    {point.x * emit.x * draw.x, point.y * emit.y * draw.y, point.z * emit.z * draw.z}, world);
                if (!is_drawable(point.x) || !is_drawable(point.y) || !is_drawable(point.z))
                {
                    return false;
                }
            }
            return true;
        }
    }

    void AppendParticleShapeLines(const Scene::ParticleSystem& system, std::vector<Float3>& points)
    {
        if (!system.shape_enabled)
        {
            return;
        }
        const float radius = Scene::LimitParticleValue(system.shape_radius, Scene::PARTICLE_SHAPE_RADIUS);
        const float arc = Scene::LimitParticleValue(system.shape_arc, Scene::PARTICLE_SHAPE_ARC);
        ShapeLineWriter writer{system, points};
        switch (system.shape_type)
        {
        case Scene::ParticleShapeType::Cone:
            AppendFlatLines(writer, radius, arc);
            AppendConeSides(writer, radius, arc);
            break;
        case Scene::ParticleShapeType::Circle:
            AppendFlatLines(writer, radius, arc);
            break;
        case Scene::ParticleShapeType::Sphere:
            writer.AddArc(AXIS_X, AXIS_Y, radius, FULL_CIRCLE);
            writer.AddArc(AXIS_Y, AXIS_Z, radius, FULL_CIRCLE);
            writer.AddArc(AXIS_Z, AXIS_X, radius, FULL_CIRCLE);
            break;
        case Scene::ParticleShapeType::Hemisphere:
            writer.AddArc(AXIS_X, AXIS_Y, radius, FULL_CIRCLE);
            writer.AddArc(AXIS_X, AXIS_Z, radius, FULL_CIRCLE / 2.0f);
            writer.AddArc(AXIS_Y, AXIS_Z, radius, FULL_CIRCLE / 2.0f);
            break;
        case Scene::ParticleShapeType::Box:
            AppendBoxLines(writer);
            break;
        case Scene::ParticleShapeType::Edge:
            writer.AddLine({-radius, 0.0f, 0.0f}, {radius, 0.0f, 0.0f});
            break;
        }
    }

    void ParticleShapeGizmoExtract::Extract(Scene::Scene& scene, std::span<const Guid> selection,
                                            std::vector<RenderPipeline::ColliderGizmoInput>& out)
    {
        out.clear();
        for (const Guid& guid : selection)
        {
            const std::optional<Scene::Entity> entity = scene.FindEntity(guid);
            if (!entity || !entity->Has<Scene::ParticleSystem>() || !Scene::IsActiveInHierarchy(scene, *entity))
            {
                continue;
            }
            const Scene::ParticleSystem& system = entity->Read<Scene::ParticleSystem>();
            if (!system.enabled || !system.shape_enabled)
            {
                continue;
            }
            if (out.size() == this->buffers.size())
            {
                this->buffers.push_back(std::make_shared<std::vector<Float3>>());
            }
            const std::shared_ptr<std::vector<Float3>>& points = this->buffers[out.size()];
            points->clear();
            AppendParticleShapeLines(system, *points);
            if (!PlaceInWorld(scene, *entity, *points))
            {
                continue;
            }
            RenderPipeline::ColliderGizmoInput input;
            input.shape = RenderPipeline::ColliderGizmoShape::Mesh;
            input.line_points = points;
            out.push_back(std::move(input));
        }
    }
}
