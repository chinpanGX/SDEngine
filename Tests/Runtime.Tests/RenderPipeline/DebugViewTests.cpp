#include <algorithm>
#include <bit>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <vector>

#include <doctest/doctest.h>

#include "Common/Tolerances.h"
#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/RenderScene.h"

#include "DeferredTestFixture.h"

// 描画モードとデバッグ表示の GPU のテスト。Albedo、Normal は、sRGB
// に変える前の値（R16G16B16A16_FLOAT のデバッグの描画先）で、Wireframe は出力（Rgba8Unorm。線は黒、背景は
// WIREFRAME_BACKGROUND）で判定する。

namespace
{
    using namespace SDEngine;
    using RenderPipeline::DebugViewMode;
    using RenderPipeline::DrawMode;
    using SDEngine::Tests::DeferredFixture;
    using SDEngine::Tests::FloatImage;

    constexpr uint32_t VIEW_SIZE = 256;

    // Samples/Demo/Assets/VisualTests/Data/Material/DebugView/known_albedo.mat。基底色は、sRGB の 8bit で (64, 128, 192)
    // になる線形の値。
    constexpr std::array<uint8_t, 3> BASE_SRGB_BYTES = {64, 128, 192};

    float SrgbByteToLinear(uint8_t value)
    {
        const float s = static_cast<float>(value) / 255.0f;
        return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    }

    float LinearToSrgbByte(float value)
    {
        const float s = value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
        return std::round(std::clamp(s, 0.0f, 1.0f) * 255.0f);
    }

    // R8G8B8A8_SRGB に書いて読んだ線形の値（GBuffer0 の往復）。
    float GBufferRoundTrip(float linear)
    {
        return SrgbByteToLinear(static_cast<uint8_t>(LinearToSrgbByte(linear)));
    }

    RenderPipeline::RenderMeshItem MakeCube(const Float3& scale)
    {
        RenderPipeline::RenderMeshItem item;
        item.world = MakeScaling(scale);
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::CUBE_MESH;
        return item;
    }

    RenderPipeline::RenderScene MakeCubeScene(const Float3& eye, const Float3& scale)
    {
        RenderPipeline::RenderScene scene;
        scene.camera =
            RenderPipeline::RenderCamera{.camera = RenderPipeline::Camera::LookAt(eye, {0, 0, 0}, {0, 1, 0})};
        RenderPipeline::RenderMeshItem item = MakeCube(scale);
        item.material_first = 0;
        item.material_count = 0;
        scene.meshes.push_back(item);
        return scene;
    }

    struct PixelPoint
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    PixelPoint Project(const RenderPipeline::Camera& camera, const Float3& point)
    {
        const Matrix4x4 matrix = camera.GetViewProjectionMatrix(1.0f);
        float clip[4] = {};
        for (int column = 0; column < 4; ++column)
        {
            clip[column] = point.x * matrix.m[0][column] + point.y * matrix.m[1][column] +
                           point.z * matrix.m[2][column] + matrix.m[3][column];
        }
        const float ndc_x = clip[0] / clip[3];
        const float ndc_y = clip[1] / clip[3];
        return {(ndc_x * 0.5f + 0.5f) * static_cast<float>(VIEW_SIZE),
                (0.5f - ndc_y * 0.5f) * static_cast<float>(VIEW_SIZE)};
    }

    float DistanceToSegment(PixelPoint p, PixelPoint a, PixelPoint b)
    {
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float length_squared = dx * dx + dy * dy;
        float t = length_squared > 0.0f ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / length_squared : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        const float cx = a.x + dx * t - p.x;
        const float cy = a.y + dy * t - p.y;
        return std::sqrt(cx * cx + cy * cy);
    }

    struct Segment
    {
        PixelPoint a;
        PixelPoint b;
        // 立方体の辺なら true。面の対角線は、どちらの向きかを決めずに両方を入れるので false。
        bool is_edge = false;
    };

    // 単位立方体の 12 辺と、各面の 2 本の対角線を、画素に投影する。
    std::vector<Segment> MakeCubeSegments(const RenderPipeline::Camera& camera)
    {
        std::array<PixelPoint, 8> corners;
        for (uint32_t index = 0; index < 8; ++index)
        {
            corners[index] = Project(camera, {(index & 1) != 0 ? 0.5f : -0.5f, (index & 2) != 0 ? 0.5f : -0.5f,
                                              (index & 4) != 0 ? 0.5f : -0.5f});
        }
        std::vector<Segment> segments;
        for (uint32_t a = 0; a < 8; ++a)
        {
            for (uint32_t b = a + 1; b < 8; ++b)
            {
                const uint32_t difference = a ^ b;
                const bool one_bit = (difference & (difference - 1)) == 0;
                const bool two_bits = std::popcount(difference) == 2;
                if (one_bit || two_bits)
                {
                    // 2 ビットの違いは、面の対角線。
                    segments.push_back({corners[a], corners[b], one_bit});
                }
            }
        }
        return segments;
    }

    float DistanceToNearest(const std::vector<Segment>& segments, PixelPoint p, bool edges_only)
    {
        float nearest = 1e9f;
        for (const Segment& segment : segments)
        {
            if (edges_only && !segment.is_edge)
            {
                continue;
            }
            nearest = std::min(nearest, DistanceToSegment(p, segment.a, segment.b));
        }
        return nearest;
    }

    // 辺の上と判定する、副軸方向の距離（画素）。幅 1 画素の線は、主軸（x と y の変化の大きい方）に直交する方向に
    // ±0.5 画素の平行四辺形で塗られる。理屈の端の 0.5 は塗る・塗らないが規則次第なので、0.45 以内を辺の上とする。
    constexpr float ON_EDGE_RADIUS = 0.45f;

    // 辺の上の画素か。中心の主軸方向の位置が辺の内側（両端を含まない）にあり、副軸方向に辺の中心線から
    // ON_EDGE_RADIUS 以内。端点の外側は、D3D12 の線が端点から先へ伸びないので含めない。
    bool IsOnEdgeBody(const std::vector<Segment>& segments, PixelPoint p)
    {
        for (const Segment& segment : segments)
        {
            if (!segment.is_edge)
            {
                continue;
            }
            const float dx = segment.b.x - segment.a.x;
            const float dy = segment.b.y - segment.a.y;
            const bool x_major = std::abs(dx) >= std::abs(dy);
            const float major = x_major ? (p.x - segment.a.x) / dx : (p.y - segment.a.y) / dy;
            if (major <= 0.0f || major >= 1.0f)
            {
                continue;
            }
            const float line_minor = x_major ? segment.a.y + dy * major : segment.a.x + dx * major;
            if (std::abs((x_major ? p.y : p.x) - line_minor) <= ON_EDGE_RADIUS)
            {
                return true;
            }
        }
        return false;
    }
}

TEST_CASE("albedo debug view writes the linear base color within 1/255")
{
    DeferredFixture fixture(VIEW_SIZE, VIEW_SIZE);
    RenderPipeline::RenderScene scene = MakeCubeScene({0, 0, -3}, {20, 20, 1});
    scene.materials.push_back(
        {.asset = {.guid = *Guid::Parse("6a0000000000000000000000000000d1"), .file_id = 2100000}});
    scene.meshes[0].material_count = 1;
    const auto frame = fixture.Render(scene, DrawMode::Shaded, DebugViewMode::Albedo);
    REQUIRE(frame.debug_view.values.size() == static_cast<size_t>(VIEW_SIZE) * VIEW_SIZE * 4);

    const double tolerance = Tests::GetTolerance("debug_view_albedo");
    double worst = 0.0;
    uint32_t outside = 0;
    for (uint32_t y = VIEW_SIZE / 4; y < VIEW_SIZE * 3 / 4; ++y)
    {
        for (uint32_t x = VIEW_SIZE / 4; x < VIEW_SIZE * 3 / 4; ++x)
        {
            for (uint32_t channel = 0; channel < 3; ++channel)
            {
                const float expected = GBufferRoundTrip(SrgbByteToLinear(BASE_SRGB_BYTES[channel]));
                const double error =
                    std::abs(static_cast<double>(frame.debug_view.At(x, y, channel)) - expected) * 255.0;
                worst = std::max(worst, error);
                if (error > tolerance)
                {
                    ++outside;
                }
            }
        }
    }
    LogInfo(std::format("albedo debug view: 最大誤差 {:.3f} / 255（許容 {}）", worst, tolerance));
    CHECK(outside == 0);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

// Samples/Demo/Assets/VisualTests/Data/Material/DebugView/known_values.mat（Metallic 0.3、Smoothness 0.6、Occlusion は G が 0.8 の
// 1x1 の テクスチャと強さ 1。GBuffer のシェーダは、G と強さで 1 と混ぜる）。GBuffer は 8bit なので丸めた値で比べる。
TEST_CASE("smoothness, metallic and occlusion debug views write the material values")
{
    struct Case
    {
        DebugViewMode mode;
        float expected;
        const char* name;
    };
    const std::array<Case, 3> cases = {{{DebugViewMode::Smoothness, 0.6f, "smoothness"},
                                        {DebugViewMode::Metallic, 0.3f, "metallic"},
                                        {DebugViewMode::AmbientOcclusion, 0.8f, "ambient occlusion"}}};
    const double tolerance = Tests::GetTolerance("debug_view_material");
    for (const Case& test : cases)
    {
        DeferredFixture fixture(VIEW_SIZE, VIEW_SIZE);
        RenderPipeline::RenderScene scene = MakeCubeScene({0, 0, -3}, {20, 20, 1});
        scene.materials.push_back(
            {.asset = {.guid = *Guid::Parse("6a0000000000000000000000000000d2"), .file_id = 2100000}});
        scene.meshes[0].material_count = 1;
        const auto frame = fixture.Render(scene, DrawMode::Shaded, test.mode);
        REQUIRE(frame.debug_view.values.size() == static_cast<size_t>(VIEW_SIZE) * VIEW_SIZE * 4);
        double worst = 0.0;
        for (uint32_t y = VIEW_SIZE / 4; y < VIEW_SIZE * 3 / 4; ++y)
        {
            for (uint32_t x = VIEW_SIZE / 4; x < VIEW_SIZE * 3 / 4; ++x)
            {
                for (uint32_t channel = 0; channel < 3; ++channel)
                {
                    const double error =
                        std::abs(static_cast<double>(frame.debug_view.At(x, y, channel)) - test.expected) * 255.0;
                    worst = std::max(worst, error);
                }
            }
        }
        LogInfo(std::format("{} debug view: 最大誤差 {:.3f} / 255（許容 {}）", test.name, worst, tolerance));
        CHECK_MESSAGE(worst <= tolerance, test.name);
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

TEST_CASE("normal debug view writes n * 0.5 + 0.5 within 2/255 for the three visible faces")
{
    DeferredFixture fixture(VIEW_SIZE, VIEW_SIZE);
    const RenderPipeline::RenderScene scene = MakeCubeScene({3, 3, -3}, {1, 1, 1});
    const auto frame = fixture.Render(scene, DrawMode::Shaded, DebugViewMode::Normal);
    REQUIRE(frame.debug_view.values.size() == static_cast<size_t>(VIEW_SIZE) * VIEW_SIZE * 4);

    struct Face
    {
        Float3 center;
        std::array<float, 3> expected;
    };
    // +X、+Y、-Z の面の中央。期待は n * 0.5 + 0.5。
    const std::array<Face, 3> faces = {{{{0.5f, 0.0f, 0.0f}, {1.0f, 0.5f, 0.5f}},
                                        {{0.0f, 0.5f, 0.0f}, {0.5f, 1.0f, 0.5f}},
                                        {{0.0f, 0.0f, -0.5f}, {0.5f, 0.5f, 0.0f}}}};
    const RenderPipeline::Camera camera = scene.camera->camera;
    const double tolerance = Tests::GetTolerance("debug_view_normal");
    for (const Face& face : faces)
    {
        const PixelPoint point = Project(camera, face.center);
        const auto x = static_cast<uint32_t>(point.x);
        const auto y = static_cast<uint32_t>(point.y);
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            const double error =
                std::abs(static_cast<double>(frame.debug_view.At(x, y, channel)) - face.expected[channel]) * 255.0;
            INFO("面の中央 (", x, ", ", y, ") チャンネル ", channel, " の誤差 ", error);
            CHECK(error <= tolerance);
        }
    }
    // GBuffer の無い画素（隅）は黒。
    CHECK(frame.debug_view.At(2, 2, 0) == 0.0f);
    CHECK(frame.debug_view.At(2, 2, 1) == 0.0f);
    CHECK(frame.debug_view.At(2, 2, 2) == 0.0f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("wireframe draws the edges in black and leaves the interior at the clear color")
{
    DeferredFixture fixture(VIEW_SIZE, VIEW_SIZE);
    const RenderPipeline::RenderScene scene = MakeCubeScene({2, 1.5f, -3}, {1, 1, 1});
    const auto frame = fixture.Render(scene, DrawMode::Wireframe, DebugViewMode::None);
    REQUIRE(frame.output.values.size() == static_cast<size_t>(VIEW_SIZE) * VIEW_SIZE * 4);
    const RenderPipeline::Camera camera = scene.camera->camera;
    const std::vector<Segment> segments = MakeCubeSegments(camera);

    const auto is_black = [&](uint32_t x, uint32_t y) {
        return frame.output.At(x, y, 0) < 0.02f && frame.output.At(x, y, 1) < 0.02f && frame.output.At(x, y, 2) < 0.02f;
    };
    const auto is_background = [&](uint32_t x, uint32_t y) {
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            if (std::abs(frame.output.At(x, y, channel) - 0.5f) > 1.5f / 255.0f)
            {
                return false;
            }
        }
        return true;
    };

    // 線（辺と対角線のどれか）から 2 画素以上離れた画素は、すべて背景。線の上の画素（線から 1
    // 画素以内）以外に、黒は無い。
    uint32_t stray_black = 0;
    uint32_t interior_not_background = 0;
    uint32_t black_total = 0;
    for (uint32_t y = 0; y < VIEW_SIZE; ++y)
    {
        for (uint32_t x = 0; x < VIEW_SIZE; ++x)
        {
            const PixelPoint center = {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
            const float distance = DistanceToNearest(segments, center, false);
            if (is_black(x, y))
            {
                ++black_total;
                if (distance > 1.5f)
                {
                    ++stray_black;
                }
            }
            if (distance >= 2.0f && !is_background(x, y))
            {
                ++interior_not_background;
            }
        }
    }
    CHECK(black_total > 0);
    CHECK(stray_black == 0);
    CHECK(interior_not_background == 0);

    // 辺の上の画素（IsOnEdgeBody。辺の本体の副軸方向 ON_EDGE_RADIUS 以内）を CPU で数え上げ、すべて黒を確かめる。
    // 判定から外すのは、辺の端点の外側と、副軸方向の距離が ON_EDGE_RADIUS を超え 0.5 以下の画素（D3D12 の線の
    // 規則。主軸に直交する方向 ±0.5 の平行四辺形を塗るので、斜めの線の垂線の距離は 0.5 より短い）。
    uint32_t on_edge = 0;
    uint32_t on_edge_not_black = 0;
    for (uint32_t y = 0; y < VIEW_SIZE; ++y)
    {
        for (uint32_t x = 0; x < VIEW_SIZE; ++x)
        {
            const PixelPoint center = {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
            if (IsOnEdgeBody(segments, center))
            {
                ++on_edge;
                if (!is_black(x, y))
                {
                    ++on_edge_not_black;
                }
            }
        }
    }
    CHECK(on_edge > 0);
    CHECK(on_edge_not_black == 0);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("shaded wireframe draws black edges over the shaded picture")
{
    DeferredFixture fixture(VIEW_SIZE, VIEW_SIZE);
    const RenderPipeline::RenderScene scene = MakeCubeScene({2, 1.5f, -3}, {1, 1, 1});
    const auto frame = fixture.Render(scene, DrawMode::ShadedWireframe, DebugViewMode::None);
    REQUIRE(frame.output.values.size() == static_cast<size_t>(VIEW_SIZE) * VIEW_SIZE * 4);
    const std::vector<Segment> segments = MakeCubeSegments(scene.camera->camera);
    // 手前の辺の中点（立方体のカメラ側の頂点 (-0.5, -0.5, -0.5) から出る辺のどれか）が黒になる。最も手前の頂点は、
    // カメラ (2, 1.5, -3) に近い (0.5, 0.5, -0.5)。そこから出る辺の中点は、必ず手前の面の辺の上。
    const PixelPoint corner = Project(scene.camera->camera, {0.5f, 0.5f, -0.5f});
    const PixelPoint other = Project(scene.camera->camera, {-0.5f, 0.5f, -0.5f});
    const PixelPoint middle = {(corner.x + other.x) * 0.5f, (corner.y + other.y) * 0.5f};
    bool found = false;
    for (int dy = -1; dy <= 1; ++dy)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            const auto x = static_cast<uint32_t>(std::floor(middle.x)) + static_cast<uint32_t>(dx);
            const auto y = static_cast<uint32_t>(std::floor(middle.y)) + static_cast<uint32_t>(dy);
            found = found || (frame.output.At(x, y, 0) < 0.02f && frame.output.At(x, y, 1) < 0.02f &&
                              frame.output.At(x, y, 2) < 0.02f);
        }
    }
    CHECK(found);
    CHECK(fixture.GetDebugMessageCount() == 0);
}
