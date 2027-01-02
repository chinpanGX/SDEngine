#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/BuiltinAssets.h"
#include "Core/Math.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "RenderPipeline/ParticleRenderTestHelpers.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/Particles/ParticleRenderer.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::AddBatch;
    using SDEngine::Tests::Box;
    using SDEngine::Tests::Classify;
    using SDEngine::Tests::DeferredFixture;
    using SDEngine::Tests::DeferredFrame;
    using SDEngine::Tests::FloatImage;
    using SDEngine::Tests::GREEN;
    using SDEngine::Tests::HALF_HEIGHT;
    using SDEngine::Tests::MakeParticle;
    using SDEngine::Tests::MakeScene;
    using SDEngine::Tests::Measure;
    using SDEngine::Tests::QUADRANTS_GUID;
    using SDEngine::Tests::RED;
    using SDEngine::Tests::SOLID_GUID;
    using SDEngine::Tests::WHITE;

    // 原点の面での、1 m の画素の数。
    const float PIXELS = 200.0f / HALF_HEIGHT;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float INFINITE_VALUE = std::numeric_limits<float>::infinity();
    constexpr float RADIANS = 0.017453292f;
    // 組み込みのモデルの中の、メッシュの番号。
    constexpr uint32_t CUBE = 0;
    constexpr uint32_t SPHERE = 1;
    constexpr std::array<ParticleRenderAlignment, 5> ALIGNMENTS = {
        ParticleRenderAlignment::View, ParticleRenderAlignment::World, ParticleRenderAlignment::Local,
        ParticleRenderAlignment::Facing, ParticleRenderAlignment::Velocity};

    // 大きさと拡大から、幅と高さも決めた粒。
    ParticleDrawData MakeSized(const Vector3& position, float size, const Vector3& scale = {1.0f, 1.0f, 1.0f})
    {
        ParticleDrawData particle = MakeParticle(position, size * scale.x, size * scale.y);
        particle.size = size;
        return particle;
    }

    // 粒を 1 つだけ持つ部品を足す。描き方は、返した部品に書く。
    ParticleBatch& AddOne(RenderScene& scene, const ParticleDrawData& particle, ParticleRenderMode mode,
                          const Vector3& scale = {1.0f, 1.0f, 1.0f})
    {
        AddBatch(scene, {&particle, 1}, SOLID_GUID);
        ParticleBatch& batch = scene.particle_batches.back();
        batch.render_mode = mode;
        batch.size_scale = scale;
        batch.mesh = CUBE;
        return batch;
    }

    FloatImage Draw(DeferredFixture& fixture, const RenderScene& scene)
    {
        DeferredFrame frame = fixture.Render(scene);
        CHECK(fixture.GetDebugMessageCount() == 0);
        return std::move(frame.scene_color);
    }

    Float4 TurnAroundX(float degrees)
    {
        return {std::sin(degrees * RADIANS * 0.5f), 0.0f, 0.0f, std::cos(degrees * RADIANS * 0.5f)};
    }

    Matrix4x4 TurnAroundY(float degrees)
    {
        return MakeRotation(Float4{0.0f, std::sin(degrees * RADIANS * 0.5f), 0.0f, std::cos(degrees * RADIANS * 0.5f)});
    }

    RenderScene MakeSceneFrom(const Float3& position, float degrees_around_x)
    {
        RenderScene scene = MakeScene();
        scene.camera->camera.position = position;
        scene.camera->camera.rotation = TurnAroundX(degrees_around_x);
        return scene;
    }

    // 原点から 10 m。30 度見下ろす。
    RenderScene MakeTiltedScene()
    {
        return MakeSceneFrom({0.0f, 5.0f, -8.660254f}, 30.0f);
    }

    struct Axes
    {
        Float3 right{1.0f, 0.0f, 0.0f};
        Float3 up{0.0f, 1.0f, 0.0f};
        Float3 forward{0.0f, 0.0f, 1.0f};
    };

    Axes RowsOf(const Matrix4x4& matrix)
    {
        return {.right = {matrix.m[0][0], matrix.m[0][1], matrix.m[0][2]},
                .up = {matrix.m[1][0], matrix.m[1][1], matrix.m[1][2]},
                .forward = {matrix.m[2][0], matrix.m[2][1], matrix.m[2][2]}};
    }

    Float3 CrossOf(const Float3& a, const Float3& b)
    {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }

    Axes LookAlong(const Float3& forward, const Float3& up)
    {
        Axes axes;
        axes.forward = Normalize(forward, {});
        axes.right = Normalize(CrossOf(up, axes.forward), {});
        axes.up = CrossOf(axes.forward, axes.right);
        return axes;
    }

    struct Point
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    // 画面（400×400）の位置。
    Point Project(const RenderScene& scene, const Float3& point)
    {
        const Camera& camera = scene.camera->camera;
        const Axes axes = RowsOf(MakeRotation(camera.rotation));
        const Float3 from_camera = {point.x - camera.position.x, point.y - camera.position.y,
                                    point.z - camera.position.z};
        const float depth = Dot(from_camera, axes.forward);
        const float pixels = PIXELS * 10.0f / depth;
        return {200.0f + Dot(from_camera, axes.right) * pixels, 200.0f - Dot(from_camera, axes.up) * pixels};
    }

    Float3 PointAt(const Float3& center, const Axes& axes, const Float3& local)
    {
        return {center.x + axes.right.x * local.x + axes.up.x * local.y + axes.forward.x * local.z,
                center.y + axes.right.y * local.x + axes.up.y * local.y + axes.forward.y * local.z,
                center.z + axes.right.z * local.x + axes.up.z * local.y + axes.forward.z * local.z};
    }

    // a から b への線の、c がある側。正なら左回り。
    float Turn(const Point& a, const Point& b, const Point& c)
    {
        return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    }

    std::vector<Point> MakeHull(std::vector<Point> points)
    {
        std::ranges::sort(points, [](const Point& a, const Point& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
        std::vector<Point> hull;
        for (const bool is_lower : {true, false})
        {
            const size_t start = hull.size();
            for (const Point& point : points)
            {
                while (hull.size() >= start + 2 && Turn(hull[hull.size() - 2], hull.back(), point) <= 0.0f)
                {
                    hull.pop_back();
                }
                hull.push_back(point);
            }
            hull.pop_back();
            if (is_lower)
            {
                std::ranges::reverse(points);
            }
        }
        return hull;
    }

    // 形の辺から 1 画素より内側で赤くない画素と、1 画素より外側で赤い画素の数。
    int CountWrongPixels(const FloatImage& image, std::vector<Point> points)
    {
        const std::vector<Point> hull = MakeHull(std::move(points));
        REQUIRE(hull.size() >= 3);
        int count = 0;
        for (uint32_t y = 0; y < image.height; ++y)
        {
            for (uint32_t x = 0; x < image.width; ++x)
            {
                const Point pixel{static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
                float inside = 100000.0f;
                for (size_t index = 0; index < hull.size(); ++index)
                {
                    const Point& a = hull[index];
                    const Point& b = hull[(index + 1) % hull.size()];
                    inside = std::min(inside, Turn(a, b, pixel) / std::hypot(b.x - a.x, b.y - a.y));
                }
                const bool is_red = image.At(x, y, 0) > 0.5f;
                if ((inside > 1.0f && !is_red) || (inside < -1.0f && is_red))
                {
                    ++count;
                }
            }
        }
        return count;
    }

    void CheckSize(const Box& box, float width, float height, float tolerance = 2.0f)
    {
        CHECK(std::abs(static_cast<float>(box.Width()) - width) <= tolerance);
        CHECK(std::abs(static_cast<float>(box.Height()) - height) <= tolerance);
    }

    bool IsEmpty(const Box& box)
    {
        return box.right < 0;
    }

    Axes ExpectedAxes(const RenderScene& scene, ParticleRenderAlignment alignment, const Matrix4x4& world,
                      const ParticleDrawData& particle, const Float3& velocity_up)
    {
        const Camera& camera = scene.camera->camera;
        const Axes view = RowsOf(MakeRotation(camera.rotation));
        switch (alignment)
        {
        case ParticleRenderAlignment::World:
            return {};
        case ParticleRenderAlignment::Local:
            return RowsOf(world);
        case ParticleRenderAlignment::Facing:
            return LookAlong({particle.position.x - camera.position.x, particle.position.y - camera.position.y,
                              particle.position.z - camera.position.z},
                             view.up);
        case ParticleRenderAlignment::Velocity:
            return LookAlong({particle.velocity.x, particle.velocity.y, particle.velocity.z}, velocity_up);
        default:
            return view;
        }
    }

    // 立方体の、手前の面の頂点だけを見ても差が出るように、軸ごとに違う拡大にする。
    constexpr Vector3 MESH_SCALE = {3.0f, 2.0f, 1.0f};

    FloatImage DrawMesh(DeferredFixture& fixture, ParticleRenderAlignment alignment, const Vector3& velocity)
    {
        RenderScene scene = MakeTiltedScene();
        ParticleDrawData particle = MakeSized({3.0f, 0.0f, 0.0f}, 1.0f, MESH_SCALE);
        particle.velocity = velocity;
        ParticleBatch& batch = AddOne(scene, particle, ParticleRenderMode::Mesh, MESH_SCALE);
        batch.render_alignment = alignment;
        batch.world = TurnAroundY(60.0f);
        return Draw(fixture, scene);
    }
}

TEST_CASE("ParticleRenderMode: stretched")
{
    struct Case
    {
        float length_scale;
        float speed_scale;
        // 尾の中心。
        float tail_x;
        float tail_y;
    };
    DeferredFixture fixture(400, 400);
    for (const Case& item : {Case{2.0f, 0.0f, -1.2f, -1.6f}, Case{1.0f, 0.5f, -2.1f, -2.8f},
                             Case{0.0f, 0.5f, -1.5f, -2.0f}, Case{-1.0f, 0.0f, 0.6f, 0.8f}})
    {
        CAPTURE(item.length_scale);
        CAPTURE(item.speed_scale);
        RenderScene scene = MakeScene();
        ParticleDrawData particle = MakeSized({0, 0, 0}, 1.0f);
        particle.velocity = {3.0f, 4.0f, 0.0f};
        ParticleBatch& batch = AddOne(scene, particle, ParticleRenderMode::Stretch);
        batch.length_scale = item.length_scale;
        batch.speed_scale = item.speed_scale;
        const Box box = Measure(Draw(fixture, scene));
        // 横の向きは (0.8, -0.6)。その半分だけ、頭と尾の両側に広がる。
        const float left = 200.0f + (std::min(item.tail_x, 0.0f) - 0.4f) * PIXELS;
        const float right = 200.0f + (std::max(item.tail_x, 0.0f) + 0.4f) * PIXELS;
        const float top = 200.0f - (std::max(item.tail_y, 0.0f) + 0.3f) * PIXELS;
        const float bottom = 200.0f - (std::min(item.tail_y, 0.0f) - 0.3f) * PIXELS;
        CHECK(std::abs(static_cast<float>(box.left) - left) <= 1.0f);
        CHECK(std::abs(static_cast<float>(box.right + 1) - right) <= 1.0f);
        CHECK(std::abs(static_cast<float>(box.top) - top) <= 1.0f);
        CHECK(std::abs(static_cast<float>(box.bottom + 1) - bottom) <= 1.0f);
    }
}

TEST_CASE("ParticleRenderMode: stretched without speed")
{
    DeferredFixture fixture(400, 400);
    const FloatImage background = Draw(fixture, MakeScene());
    const auto to_camera = [](const Vector3& position) {
        const float length = std::hypot(position.x, position.y, position.z + 10.0f);
        return Vector3{-position.x * 5.0f / length, -position.y * 5.0f / length, (-10.0f - position.z) * 5.0f / length};
    };
    const auto make = [](const Vector3& position, float size, const Vector3& velocity) {
        ParticleDrawData particle = MakeSized(position, size);
        particle.velocity = velocity;
        return particle;
    };
    const std::array<ParticleDrawData, 6> particles = {
        make({0, 0, 0}, 1.0f, {0, 0, 0}),
        make({0, 0, 0}, 1.0f, {NOT_A_NUMBER, 0, 0}),
        make({0, 0, 0}, 1.0f, {INFINITE_VALUE, 0, 0}),
        make({0, 0, 0}, 0.0f, {1, 0, 0}),
        make({0, 0, 0}, 1.0f, to_camera({0, 0, 0})),
        make({3, 2, 0}, 1.0f, to_camera({3, 2, 0})),
    };
    for (size_t index = 0; index < particles.size(); ++index)
    {
        CAPTURE(index);
        RenderScene scene = MakeScene();
        AddOne(scene, particles[index], ParticleRenderMode::Stretch);
        CHECK(Draw(fixture, scene).values == background.values);
    }
}

TEST_CASE("ParticleRenderMode: stretched keeps its length")
{
    DeferredFixture fixture(400, 400);
    RenderScene scene = MakeScene();
    ParticleDrawData particle = MakeSized({0, 0, 0}, 10.0f);
    particle.velocity = {1.0f, 0.0f, 0.0f};
    ParticleBatch& batch = AddOne(scene, particle, ParticleRenderMode::Stretch);
    batch.length_scale = 1.0f;
    batch.max_screen_size = 0.1f;
    const Box box = Measure(Draw(fixture, scene));
    CHECK(std::abs(box.Height() - 40) <= 2);
    CHECK(box.left == 0);
    CHECK(std::abs(box.right + 1 - 200) <= 1);
}

TEST_CASE("ParticleRenderMode: the picture of stretched")
{
    DeferredFixture fixture(400, 400);
    RenderScene scene = MakeScene();
    ParticleDrawData particle = MakeSized({1, 0, 0}, 2.0f);
    particle.color = WHITE;
    particle.velocity = {1.0f, 0.0f, 0.0f};
    AddBatch(scene, {&particle, 1}, QUADRANTS_GUID);
    scene.particle_batches.back().render_mode = ParticleRenderMode::Stretch;
    scene.particle_batches.back().length_scale = 1.0f;
    const FloatImage image = Draw(fixture, scene);
    // 頭（+X）が絵の左、-Y の側が絵の上。
    CHECK(Classify(image, 217, 217) == 0);
    CHECK(Classify(image, 183, 217) == 1);
    CHECK(Classify(image, 217, 183) == 2);
    CHECK(Classify(image, 183, 183) == 3);
}

TEST_CASE("ParticleRenderMode: horizontal and vertical")
{
    DeferredFixture fixture(400, 400);
    for (const float degrees : {90.0f, 0.0f, -90.0f})
    {
        const Float3 position = {0.0f, degrees / 9.0f, degrees == 0.0f ? -10.0f : 0.0f};
        for (const ParticleRenderMode mode :
             {ParticleRenderMode::HorizontalBillboard, ParticleRenderMode::VerticalBillboard})
        {
            CAPTURE(degrees);
            CAPTURE(static_cast<int>(mode));
            RenderScene scene = MakeSceneFrom(position, degrees);
            AddOne(scene, MakeSized({0, 0, 0}, 2.0f), mode);
            const Box box = Measure(Draw(fixture, scene));
            const bool is_visible =
                mode == ParticleRenderMode::HorizontalBillboard ? degrees == 90.0f : degrees == 0.0f;
            REQUIRE(IsEmpty(box) != is_visible);
            if (is_visible)
            {
                CheckSize(box, 1.4142f * PIXELS, 1.4142f * PIXELS);
            }
        }
    }
}

TEST_CASE("ParticleRenderMode: the limit of the other quads")
{
    DeferredFixture fixture(400, 400);
    constexpr Vector3 SCALE = {2.0f, 1.0f, 1.0f};
    for (const ParticleRenderMode mode : {ParticleRenderMode::Billboard, ParticleRenderMode::VerticalBillboard,
                                          ParticleRenderMode::HorizontalBillboard})
    {
        CAPTURE(static_cast<int>(mode));
        RenderScene scene =
            mode == ParticleRenderMode::HorizontalBillboard ? MakeSceneFrom({0.0f, 10.0f, 0.0f}, 90.0f) : MakeScene();
        ParticleBatch& batch = AddOne(scene, MakeSized({0, 0, 0}, 10.0f, SCALE), mode, SCALE);
        batch.render_alignment = ParticleRenderAlignment::World;
        batch.max_screen_size = 0.1f;
        const Box box = Measure(Draw(fixture, scene));
        const bool is_world = mode == ParticleRenderMode::Billboard;
        CheckSize(box, is_world ? 40.0f : 28.3f, is_world ? 20.0f : 14.1f);
    }
}

TEST_CASE("ParticleRenderMode: alignments")
{
    // 右上の角の、画面の位置。
    constexpr std::array<Point, 5> TOP_RIGHT = {
        {{338.6f, 165.4f}, {345.9f, 168.4f}, {338.6f, 182.9f}, {341.2f, 164.3f}, {327.5f, 184.1f}}};
    DeferredFixture fixture(400, 400);
    for (const ParticleRenderAlignment alignment : ALIGNMENTS)
    {
        CAPTURE(static_cast<int>(alignment));
        RenderScene scene = MakeTiltedScene();
        ParticleDrawData particle = MakeSized({3.0f, 0.0f, 0.0f}, 2.0f);
        particle.velocity = {0.0f, -1.0f, 0.0f};
        const Matrix4x4 world = TurnAroundY(60.0f);
        ParticleBatch& batch = AddOne(scene, particle, ParticleRenderMode::Billboard);
        batch.render_alignment = alignment;
        batch.world = world;
        const Axes axes = ExpectedAxes(scene, alignment, world, particle, {0.0f, 0.0f, 1.0f});
        std::vector<Point> corners;
        for (const Float3& corner : {Float3{1, 1, 0}, Float3{-1, 1, 0}, Float3{1, -1, 0}, Float3{-1, -1, 0}})
        {
            corners.push_back(Project(scene, PointAt({3.0f, 0.0f, 0.0f}, axes, corner)));
        }
        const Point& expected = TOP_RIGHT[static_cast<size_t>(alignment)];
        CHECK(std::abs(corners[0].x - expected.x) <= 0.1f);
        CHECK(std::abs(corners[0].y - expected.y) <= 0.1f);
        CHECK(CountWrongPixels(Draw(fixture, scene), corners) == 0);
    }
}

TEST_CASE("ParticleRenderMode: mesh alignments")
{
    DeferredFixture fixture(400, 400);
    for (const ParticleRenderAlignment alignment : ALIGNMENTS)
    {
        CAPTURE(static_cast<int>(alignment));
        const RenderScene scene = MakeTiltedScene();
        ParticleDrawData particle = MakeSized({3.0f, 0.0f, 0.0f}, 1.0f, MESH_SCALE);
        particle.velocity = {1.0f, -1.0f, 0.0f};
        const Axes axes = ExpectedAxes(scene, alignment, TurnAroundY(60.0f), particle, {0.0f, 1.0f, 0.0f});
        std::vector<Point> corners;
        for (int index = 0; index < 8; ++index)
        {
            const Float3 corner = {(index & 1) != 0 ? 1.5f : -1.5f, (index & 2) != 0 ? 1.0f : -1.0f,
                                   (index & 4) != 0 ? 0.5f : -0.5f};
            corners.push_back(Project(scene, PointAt({3.0f, 0.0f, 0.0f}, axes, corner)));
        }
        CHECK(CountWrongPixels(DrawMesh(fixture, alignment, particle.velocity), corners) == 0);
    }
}

TEST_CASE("ParticleRenderMode: a mesh falls straight")
{
    DeferredFixture fixture(400, 400);
    const FloatImage world = DrawMesh(fixture, ParticleRenderAlignment::World, {});
    REQUIRE_FALSE(IsEmpty(Measure(world)));
    for (const Vector3& velocity : {Vector3{0, -1, 0}, Vector3{0, 1, 0}, Vector3{0, 0, 0},
                                    Vector3{INFINITE_VALUE, 0, 0}, Vector3{NOT_A_NUMBER, 0, 0}})
    {
        CAPTURE(velocity.x);
        CAPTURE(velocity.y);
        CHECK(DrawMesh(fixture, ParticleRenderAlignment::Velocity, velocity).values == world.values);
    }
}

TEST_CASE("ParticleRenderMode: a quad without a velocity direction")
{
    DeferredFixture fixture(400, 400);
    std::vector<FloatImage> images;
    for (const Vector3& velocity : {Vector3{1, 0, 0}, Vector3{0, 0, 0}, Vector3{0, 0, 1}, Vector3{0, 0, -1}})
    {
        RenderScene scene = MakeScene();
        ParticleDrawData particle = MakeSized({0, 0, 0}, 2.0f);
        particle.velocity = velocity;
        ParticleBatch& batch = AddOne(scene, particle, ParticleRenderMode::Billboard);
        // 初めの 1 枚は、比べる元の World。
        batch.render_alignment = images.empty() ? ParticleRenderAlignment::World : ParticleRenderAlignment::Velocity;
        images.push_back(Draw(fixture, scene));
        CHECK(images.back().values == images.front().values);
    }
    CheckSize(Measure(images.front()), 2.0f * PIXELS, 2.0f * PIXELS);
}

TEST_CASE("ParticleRenderMode: facing off the center")
{
    DeferredFixture fixture(400, 400);
    for (const bool is_facing : {false, true})
    {
        CAPTURE(is_facing);
        RenderScene scene = MakeScene();
        AddOne(scene, MakeSized({4, 0, 0}, 3.0f), ParticleRenderMode::Billboard).render_alignment =
            is_facing ? ParticleRenderAlignment::Facing : ParticleRenderAlignment::View;
        const FloatImage image = Draw(fixture, scene);
        const Box box = Measure(image);
        REQUIRE_FALSE(IsEmpty(box));
        const auto count_column = [&](int x) {
            int count = 0;
            for (uint32_t y = 0; y < image.height; ++y)
            {
                count += image.At(static_cast<uint32_t>(x), y, 0) > 0.5f ? 1 : 0;
            }
            return count;
        };
        CHECK(std::abs(count_column(box.left + 3) - (is_facing ? 99 : 104)) <= 2);
        CHECK(std::abs(count_column(box.right - 3) - (is_facing ? 110 : 104)) <= 2);
    }
}

TEST_CASE("ParticleRenderMode: one draw per primitive")
{
    DeferredFixture fixture(400, 400);
    std::optional<GpuModel> model;
    fixture.on_frame_begin = [&] {
        if (!model)
        {
            // Cube のメッシュに、Sphere の部分を足して、部分が 2 つのメッシュにする。
            Asset::ModelData source = Asset::BuiltinAssets::CreateModelData();
            source.meshes[CUBE].primitives.push_back(source.meshes[SPHERE].primitives[0]);
            auto uploaded = fixture.GetModelUploader().Upload(source);
            REQUIRE(uploaded.has_value());
            model = std::move(*uploaded);
        }
    };
    fixture.model_source = [&] { return std::span<const GpuModel>(&*model, 1); };
    (void)Draw(fixture, MakeScene());
    const uint32_t empty = fixture.GetDrawCount();
    std::vector<ParticleDrawData> particles;
    for (int index = 0; index < 100; ++index)
    {
        particles.push_back(MakeSized({static_cast<float>(index % 10) - 4.5f, 0.0f, 0.0f}, 0.5f));
    }
    for (const uint32_t mesh : {SPHERE, CUBE})
    {
        CAPTURE(mesh);
        RenderScene scene = MakeScene();
        AddBatch(scene, particles, SOLID_GUID);
        scene.particle_batches.back().render_mode = ParticleRenderMode::Mesh;
        scene.particle_batches.back().mesh = mesh;
        CHECK_FALSE(IsEmpty(Measure(Draw(fixture, scene))));
        CHECK(fixture.GetDrawCount() == empty + (mesh == CUBE ? 2 : 1));
    }
    fixture.GetModelUploader().Release(std::move(*model));
}

TEST_CASE("ParticleRenderMode: a mesh turns around its axis")
{
    DeferredFixture fixture(400, 400);
    constexpr Vector3 SCALE = {2.0f, 1.0f, 1.0f};
    for (const bool is_z : {false, true})
    {
        CAPTURE(is_z);
        RenderScene scene = MakeScene();
        ParticleDrawData particle = MakeSized({0, 0, 0}, 1.0f, SCALE);
        particle.rotation = 90.0f * RADIANS;
        particle.rotation_axis = is_z ? Vector3{0, 0, 1} : Vector3{0, 1, 0};
        AddOne(scene, particle, ParticleRenderMode::Mesh, SCALE);
        // 手前の面までの距離は、Y のまわりなら 9、Z のまわりなら 9.5。
        const float pixels = PIXELS * 10.0f / (is_z ? 9.5f : 9.0f);
        CheckSize(Measure(Draw(fixture, scene)), pixels, (is_z ? 2.0f : 1.0f) * pixels);
    }
}

TEST_CASE("ParticleRenderMode: a mesh turns before the alignment")
{
    DeferredFixture fixture(400, 400);
    constexpr Vector3 SCALE = {2.0f, 1.0f, 1.0f};
    for (const bool is_local : {false, true})
    {
        CAPTURE(is_local);
        RenderScene scene = MakeScene();
        ParticleDrawData particle = MakeSized({0, 0, 0}, 1.0f, SCALE);
        particle.rotation = 30.0f * RADIANS;
        particle.rotation_axis = {0, 0, 1};
        ParticleBatch& batch = AddOne(scene, particle, ParticleRenderMode::Mesh, SCALE);
        batch.render_alignment = is_local ? ParticleRenderAlignment::Local : ParticleRenderAlignment::World;
        batch.world = TurnAroundY(180.0f);
        const FloatImage image = Draw(fixture, scene);
        const Box box = Measure(image);
        REQUIRE_FALSE(IsEmpty(box));
        int left = 400;
        int right = -1;
        for (int x = 0; x < 400; ++x)
        {
            if (image.At(static_cast<uint32_t>(x), static_cast<uint32_t>(box.top), 0) > 0.5f)
            {
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
        const float center = static_cast<float>(left + right + 1) * 0.5f;
        CHECK(std::abs(center - (is_local ? 177.5f : 222.5f)) <= 3.0f);
    }
}

TEST_CASE("ParticleRenderMode: a mesh ignores the screen limits")
{
    DeferredFixture fixture(400, 400);
    RenderScene scene = MakeScene();
    AddOne(scene, MakeSized({0, 0, 0}, 4.0f), ParticleRenderMode::Mesh).max_screen_size = 0.1f;
    // 手前の面までの距離は 8。
    const float pixels = 4.0f * PIXELS * 10.0f / 8.0f;
    CheckSize(Measure(Draw(fixture, scene)), pixels, pixels);
}

TEST_CASE("ParticleRenderMode: a mesh that is not on the GPU")
{
    DeferredFixture fixture(400, 400);
    std::array<GpuModel, 2> models;
    bool is_uploaded = false;
    fixture.on_frame_begin = [&] {
        if (!is_uploaded)
        {
            auto uploaded = fixture.GetModelUploader().Upload(Asset::BuiltinAssets::CreateModelData());
            REQUIRE(uploaded.has_value());
            models[0] = std::move(*uploaded);
            is_uploaded = true;
        }
    };
    fixture.model_source = [&] { return std::span<const GpuModel>(models); };
    const auto add_green = [](RenderScene& scene) {
        ParticleDrawData green = MakeSized({0, 0, 0}, 1.0f);
        green.color = GREEN;
        // Mesh でない部品では、モデルの番号を見ない。
        AddOne(scene, green, ParticleRenderMode::Billboard).model = 1000;
    };
    RenderScene only_green = MakeScene();
    add_green(only_green);
    (void)Draw(fixture, only_green);
    const uint32_t expected_draws = fixture.GetDrawCount();

    const Tests::ParticleWarningCounter warnings;
    const ParticleDrawData red = MakeSized({-3, 0, 0}, 1.0f);
    for (const bool is_on_gpu : {false, true})
    {
        CAPTURE(is_on_gpu);
        RenderScene scene = MakeScene();
        const std::vector<ParticleDrawData> many(is_on_gpu ? 1 : ParticleRenderer::MAX_PARTICLE_COUNT, red);
        AddBatch(scene, many, SOLID_GUID);
        scene.particle_batches.back().render_mode = ParticleRenderMode::Mesh;
        scene.particle_batches.back().model = is_on_gpu ? 0 : 1;
        AddOne(scene, red, ParticleRenderMode::Mesh).model = 2;
        AddOne(scene, red, ParticleRenderMode::Mesh).mesh = 1000;
        add_green(scene);
        const FloatImage image = Draw(fixture, scene);
        CHECK(IsEmpty(Measure(image)) != is_on_gpu);
        CHECK(Classify(image, 200, 200) == 1);
        CHECK(fixture.GetDrawCount() == expected_draws + (is_on_gpu ? 1 : 0));
    }
    CHECK(warnings.count == 0);
    fixture.GetModelUploader().Release(std::move(models[0]));
}

TEST_CASE("ParticleRenderMode: a negative size")
{
    DeferredFixture fixture(400, 400);
    for (const ParticleRenderMode mode : {ParticleRenderMode::Billboard, ParticleRenderMode::Mesh})
    {
        CAPTURE(static_cast<int>(mode));
        RenderScene scene = MakeScene();
        AddOne(scene, MakeSized({0, 0, 0}, -1.0f), mode).render_alignment = ParticleRenderAlignment::World;
        // 四角は、縦と横の両方が裏返るので、表のまま。立方体は、奥と横の面の内側が見えるので、
        // 外形は手前の面の大きさ（距離は 9.5）。
        const float pixels = mode == ParticleRenderMode::Mesh ? PIXELS * 10.0f / 9.5f : PIXELS;
        CheckSize(Measure(Draw(fixture, scene)), pixels, pixels);
    }
}
