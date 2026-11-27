#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Common/TestFiles.h"
#include "Common/Tolerances.h"
#include "Core/Guid.h"
#include "Core/Math.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/AerialPerspectiveLut.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/AtmosphereParameters.h"
#include "RenderPipeline/AtmosphereReference.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/FrameConstants.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"
#include "RenderPipeline/Volume/Overrides/AerialPerspective.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "RenderPipeline/Volume/VolumeStack.h"

#include "DeferredTestFixture.h"

// 空気遠近（FR-TOD-04）。3D LUT から引いた値と、LUT を使わない CPU 参照を比べる。パスを足す判定も確かめる。
namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::AtmosphereReference;
    using SDEngine::Tests::ReferenceVec3;

    constexpr double PI = 3.14159265358979323846;
    constexpr Vector3 ORIGIN{0.0f, 0.0f, 0.0f};

    struct Sample
    {
        float u, v;        // 画面の UV（左上が 0, 0）
        float distance_km; // カメラからの距離
    };

    // UV は、LUT の画素の中心、画素の境目、下向き（地面の側）、上向き、太陽の近くを含む。
    constexpr std::array<std::array<float, 2>, 5> UVS = {
        {{0.515625f, 0.484375f}, {0.5f, 0.5f}, {0.2f, 0.3f}, {0.8f, 0.7f}, {0.9f, 0.1f}}};
    // 計画の箱の距離（10 m、100 m、1 km、5 km、10 km）と、枚の間、範囲の端、範囲の外。
    constexpr std::array<float, 8> DISTANCES_KM = {0.01f, 0.1f, 1.0f, 5.0f, 10.0f, 25.5f, 32.0f, 40.0f};

    // 太陽の仰角 30 度、100000 lux（計画 決めたこと 1）。
    AtmosphereParameters MakeParameters()
    {
        AtmosphereParameters p;
        const double e = 30.0 * PI / 180.0;
        p.sun_direction = {static_cast<float>(std::cos(e)), static_cast<float>(std::sin(e)), 0.0f};
        p.sun_color = {100000.0f, 100000.0f, 100000.0f};
        return p;
    }

    // 水平に、太陽から 46 度ほど離れた向きを見るカメラ（画面の右上に太陽が入る）。
    Matrix4x4 MakeInverseViewProjection()
    {
        const Matrix4x4 view = MakeLookAtLH({0.0f, 0.0f, 0.0f}, {0.8f, 0.0f, 0.6f}, {0.0f, 1.0f, 0.0f});
        const Matrix4x4 projection = MakePerspectiveReverseZ(static_cast<float>(PI / 2.0), 1.0f, 0.1f, 1000.0f);
        return Invert(Multiply(view, projection));
    }

    // シェーダと同じ式で、UV から視線の向きを求める（行ベクトル。遠い面が深度 0、近い面が深度 1）。
    ReferenceVec3 DirectionFromUv(const Matrix4x4& inverse_view_projection, float u, float v)
    {
        const auto unproject = [&](double depth) {
            const std::array<double, 4> ndc = {u * 2.0 - 1.0, 1.0 - v * 2.0, depth, 1.0};
            std::array<double, 4> h{};
            for (int j = 0; j < 4; ++j)
            {
                for (int i = 0; i < 4; ++i)
                {
                    h[j] += ndc[i] * static_cast<double>(inverse_view_projection.m[i][j]);
                }
            }
            return std::array<double, 3>{h[0] / h[3], h[1] / h[3], h[2] / h[3]};
        };
        const auto far_point = unproject(0.0);
        const auto near_point = unproject(1.0);
        const std::array<double, 3> d = {far_point[0] - near_point[0], far_point[1] - near_point[1],
                                         far_point[2] - near_point[2]};
        const double length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        return {d[0] / length, d[1] / length, d[2] / length};
    }

    // 固定露出の係数（test_sky と同じ。絞り 16、0.005 s、ISO 200）。
    double FixedExposure()
    {
        return ComputeExposureFromEv100(ComputeEv100(16.0f, 0.005f, 200.0f));
    }

    // 「≤ 2/255」で比べる値（計画 決めたこと 2）。表示で 0.5 になる灰色（HDR の色は 0.5 / 露出の係数）に
    // 空気遠近を掛け、露出の係数を掛けて 0〜1 に切り詰める（トーンマップの前）。GPU と CPU の両方に使う。
    std::array<double, 3> ApplyAerialPerspectiveReference(const std::array<double, 4>& aerial, double exposure)
    {
        std::array<double, 3> color{};
        for (int c = 0; c < 3; ++c)
        {
            color[c] = std::clamp(0.5 * aerial[3] + aerial[c] * exposure, 0.0, 1.0);
        }
        return color;
    }

    // GPU で大気の LUT と空気遠近の LUT を作り、samples の位置の値（RGB が散乱光、A が透過率）を読み戻す。
    std::vector<std::array<float, 4>> RunGpu(Tests::GpuTestContext& gpu, const AtmosphereParameters& parameters,
                                             const Matrix4x4& inverse_view_projection,
                                             const std::vector<Sample>& samples)
    {
        Rhi::Device& device = gpu.GetDevice();
        const auto shader_directory = gpu.GetShaderPath("Atmosphere.hlsl").parent_path();
        auto luts =
            AtmosphereLuts::Create(device, gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(), shader_directory);
        REQUIRE(luts.has_value());
        auto aerial = AerialPerspectiveLut::Create(device, gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                                   shader_directory);
        REQUIRE(aerial.has_value());

        const auto shader = gpu.GetCompiler().Compile(gpu.GetShaderPath("AerialPerspectiveReadback.hlsl"), "CSMain",
                                                      Rhi::ShaderStage::Compute);
        if (!shader)
        {
            FAIL(shader.error().message);
        }
        const auto pipeline = Rhi::ComputePipelineState::Create(device, gpu.GetRootSignature(), *shader);
        REQUIRE(pipeline.has_value());

        const auto packed = PackAtmosphereParameters(parameters);
        const auto params_buffer =
            Rhi::Buffer::Create(device, {.size_bytes = sizeof(packed), .heap = Rhi::BufferHeap::Upload, .stride = 16});
        REQUIRE(params_buffer.has_value());
        std::memcpy((*params_buffer)->Map().data(), packed.data(), sizeof(packed));
        REQUIRE((*params_buffer)->CreateSrv(gpu.GetHeap()).has_value());

        // フレームの定数のリングの代わり（1 フレーム分。逆ビュー射影だけを入れる）。
        FrameConstants frame{};
        frame.inverse_view_projection = inverse_view_projection;
        const auto frame_buffer =
            Rhi::Buffer::Create(device, {.size_bytes = sizeof(frame), .heap = Rhi::BufferHeap::Upload, .stride = 0});
        REQUIRE(frame_buffer.has_value());
        std::memcpy((*frame_buffer)->Map().data(), &frame, sizeof(frame));
        REQUIRE((*frame_buffer)->CreateSrv(gpu.GetHeap()).has_value());

        std::vector<std::array<float, 4>> inputs;
        for (const Sample& s : samples)
        {
            inputs.push_back({s.u, s.v, s.distance_km, 0.0f});
        }
        const uint32_t count = static_cast<uint32_t>(inputs.size());
        const uint64_t bytes = uint64_t{count} * 16;
        const auto input_buffer =
            Rhi::Buffer::Create(device, {.size_bytes = bytes, .heap = Rhi::BufferHeap::Upload, .stride = 16});
        REQUIRE(input_buffer.has_value());
        std::memcpy((*input_buffer)->Map().data(), inputs.data(), bytes);
        REQUIRE((*input_buffer)->CreateSrv(gpu.GetHeap()).has_value());

        const auto output_buffer = Rhi::Buffer::Create(
            device,
            {.size_bytes = bytes, .heap = Rhi::BufferHeap::Default, .stride = 16, .allow_unordered_access = true});
        REQUIRE(output_buffer.has_value());
        REQUIRE((*output_buffer)->CreateUav(gpu.GetHeap()).has_value());
        const auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, bytes);
        REQUIRE(readback.has_value());

        const auto commands = Rhi::CommandList::Create(device);
        REQUIRE(commands.has_value());
        REQUIRE((*commands)->Begin().has_value());
        (*commands)->SetDescriptorHeaps(gpu.GetHeap());
        (*luts)->RecordLuts(**commands, gpu.GetRootSignature(), (*params_buffer)->GetSrvIndex());
        (*aerial)->Record(**commands, gpu.GetRootSignature(), (*frame_buffer)->GetSrvIndex(), 0,
                          (*params_buffer)->GetSrvIndex(), **luts);

        (*commands)->SetComputePipeline(gpu.GetRootSignature(), **pipeline);
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
        constants[0] = (*input_buffer)->GetSrvIndex();
        constants[1] = (*output_buffer)->GetUavIndex();
        constants[2] = (*aerial)->GetLut().GetUavIndex();
        constants[3] = count;
        (*commands)->SetComputeRootConstants(constants);
        (*commands)->Dispatch((count + 63) / 64, 1, 1);
        (*commands)->CopyBufferToReadback(**output_buffer, **readback);
        REQUIRE((*commands)->End().has_value());
        REQUIRE(device.ExecuteAndWait(**commands).has_value());

        const auto data = (*readback)->Read();
        REQUIRE(data.has_value());
        std::vector<std::array<float, 4>> result(count);
        std::memcpy(result.data(), data->data(), bytes);
        return result;
    }

    VolumeInput Global(const VolumeProfile& profile)
    {
        VolumeInput input;
        input.mode = VolumeMode::Global;
        input.profile = &profile;
        input.weight = 1.0f;
        return input;
    }

    bool ShouldAdd(const VolumeProfile* profile)
    {
        VolumeManager manager;
        VolumeStack stack;
        std::vector<VolumeInput> volumes;
        if (profile != nullptr)
        {
            volumes.push_back(Global(*profile));
        }
        manager.Update(stack, volumes, ORIGIN, LayerMask{});
        return ShouldAddAerialPerspectivePasses(stack);
    }
}

TEST_SUITE("aerial_perspective")
{
    TEST_CASE("aerial perspective from the 3D LUT matches the CPU formula within 2/255")
    {
        const AtmosphereParameters parameters = MakeParameters();
        const AtmosphereReference reference(parameters, {});
        const Matrix4x4 inverse_view_projection = MakeInverseViewProjection();
        const double exposure = FixedExposure();
        const double max_distance = AerialPerspectiveSettings::MAX_DISTANCE_KM;

        // LUT の枚の位置（距離 0 がカメラ、1 km が枚 0、範囲の外は最後の 1 枚）。
        CHECK(AerialPerspectiveSliceFromDistance(0.0f) == doctest::Approx(-1.0));
        CHECK(AerialPerspectiveSliceFromDistance(1.0f) == doctest::Approx(0.0));
        CHECK(AerialPerspectiveSliceFromDistance(25.5f) == doctest::Approx(24.5));
        CHECK(AerialPerspectiveSliceFromDistance(40.0f) == doctest::Approx(31.0));

        // CPU だけ: 距離 0 では、散乱光 0、透過率 1。
        const auto at_camera = reference.IntegrateAerialPerspective({0.8, 0.0, 0.6}, 0.0);
        CHECK(at_camera[0] == 0.0);
        CHECK(at_camera[1] == 0.0);
        CHECK(at_camera[2] == 0.0);
        CHECK(at_camera[3] == 1.0);

        std::vector<Sample> samples;
        for (const auto& uv : UVS)
        {
            for (const float distance : DISTANCES_KM)
            {
                samples.push_back({uv[0], uv[1], distance});
            }
        }

        Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
        const auto gpu_values = RunGpu(gpu, parameters, inverse_view_projection, samples);
        REQUIRE(gpu_values.size() == samples.size());

        const double tolerance = Tests::GetTolerance("aerial_perspective");
        double max_color_error = 0.0;
        double max_scattering_error = 0.0;
        double max_transmittance_error = 0.0;
        for (size_t i = 0; i < samples.size(); ++i)
        {
            const Sample& s = samples[i];
            const ReferenceVec3 dir = DirectionFromUv(inverse_view_projection, s.u, s.v);
            const auto expected =
                reference.IntegrateAerialPerspective(dir, std::min<double>(s.distance_km, max_distance));
            const std::array<double, 4> actual = {gpu_values[i][0], gpu_values[i][1], gpu_values[i][2],
                                                  gpu_values[i][3]};
            const auto expected_color = ApplyAerialPerspectiveReference(expected, exposure);
            const auto actual_color = ApplyAerialPerspectiveReference(actual, exposure);
            for (int c = 0; c < 3; ++c)
            {
                const double error = std::abs(actual_color[c] - expected_color[c]) * 255.0;
                max_color_error = std::max(max_color_error, error);
                max_scattering_error = std::max(max_scattering_error, std::abs(actual[c] - expected[c]) * exposure);
                CHECK_MESSAGE(error <= tolerance,
                              std::format("uv=({}, {}) distance={} km channel={} gpu={} cpu={}", s.u, s.v,
                                          s.distance_km, c, actual_color[c], expected_color[c]));
            }
            max_transmittance_error = std::max(max_transmittance_error, std::abs(actual[3] - expected[3]));
        }
        // 記録用（判定には使わない）。散乱光は露出の係数を掛けた値。
        MESSAGE(std::format("aerial perspective: max color error {:.4f}/255, scattering {:.6f}, transmittance {:.6f}",
                            max_color_error, max_scattering_error, max_transmittance_error));
        CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
    }

    TEST_CASE("aerial perspective passes are added only when the override is present and enabled")
    {
        // Volume が無い。
        CHECK_FALSE(ShouldAdd(nullptr));

        // Profile に AerialPerspective が無い。
        const VolumeProfile empty;
        CHECK_FALSE(ShouldAdd(&empty));

        // オーバーライドがあり、Enabled が false。
        VolumeProfile disabled;
        AerialPerspective& off = disabled.Add<AerialPerspective>();
        off.enabled.override_state = true;
        off.enabled.value = false;
        CHECK_FALSE(ShouldAdd(&disabled));

        // コンポーネントはあるが、Enabled を上書きしていない（既定の true は数えない）。
        VolumeProfile not_overridden;
        AerialPerspective& untouched = not_overridden.Add<AerialPerspective>();
        untouched.enabled.override_state = false;
        CHECK_FALSE(ShouldAdd(&not_overridden));

        // オーバーライドがあり、Enabled が true。
        VolumeProfile enabled;
        AerialPerspective& on = enabled.Add<AerialPerspective>();
        on.enabled.override_state = true;
        on.enabled.value = true;
        CHECK(ShouldAdd(&enabled));

        // 同じスタックで、Volume が無くなったら足さない（Reset で戻る）。
        VolumeManager manager;
        VolumeStack stack;
        const std::array<VolumeInput, 1> volumes = {Global(enabled)};
        manager.Update(stack, volumes, ORIGIN, LayerMask{});
        CHECK(ShouldAddAerialPerspectivePasses(stack));
        manager.Update(stack, {}, ORIGIN, LayerMask{});
        CHECK_FALSE(ShouldAddAerialPerspectivePasses(stack));
    }

    TEST_CASE("aerial perspective passes run when the test scene's profile is on a global volume")
    {
        // 画像テストのシーンが使う Profile の実ファイルを読む（YAML の欄の名前も確かめる）。
        const auto profile =
            LoadVolumeProfile(Tests::FindRepositoryRoot() / "Tests/Scenes/test_aerial_perspective.volumeprofile");
        REQUIRE(profile.has_value());
        CHECK(ShouldAdd(&*profile));

        Tests::DeferredFixture fixture(64, 64);
        const auto material = Guid::Parse("6a0000000000000000000000000000e1");
        REQUIRE(material.has_value());

        RenderScene scene;
        scene.camera =
            RenderCamera{.camera = Camera::LookAt({0.0f, 0.0f, -8.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f})};
        scene.materials.push_back({.asset = {.guid = *material, .file_id = 2100000}});
        RenderMeshItem item;
        item.world = MakeScaling({2.0f, 2.0f, 2.0f});
        item.previous_world = item.world;
        item.model = Tests::DeferredFixture::BUILTIN_MODEL;
        item.mesh = Tests::DeferredFixture::CUBE_MESH;
        item.material_first = 0;
        item.material_count = 1;
        scene.meshes.push_back(item);

        const auto ran = [&fixture](std::string_view name) {
            const std::vector<std::string>& names = fixture.GetExecutedPassNames();
            return std::ranges::find(names, name) != names.end();
        };

        // Volume が無いフレームでは、2 つのパスは動かない。
        (void)fixture.Render(scene);
        CHECK_FALSE(ran("AerialPerspectiveLut"));
        CHECK_FALSE(ran("AerialPerspective"));

        // Global Volume に Profile を載せると、2 つのパスが動く。Debug Layer のメッセージは 0。
        scene.volumes.push_back(Global(*profile));
        (void)fixture.Render(scene);
        CHECK(ran("AerialPerspectiveLut"));
        CHECK(ran("AerialPerspective"));
        CHECK(fixture.GetDebugMessageCount() == 0);
    }

    TEST_CASE("aerial perspective runs after the toon forward pass and before the transparent pass")
    {
        // MToon の不透明は Render Feature（ToonForward）が Scene Color に描く。空気遠近をその前に掛けると
        // 上書きされるので、Sky と ToonForward のあと、Transparent の前に掛ける（深度 0 の空は捨てる）。
        const auto profile =
            LoadVolumeProfile(Tests::FindRepositoryRoot() / "Tests/Scenes/test_aerial_perspective.volumeprofile");
        REQUIRE(profile.has_value());

        Tests::DeferredFixture fixture(64, 64);
        const uint32_t opaque_toon = fixture.AddToonMaterial(MToonMaterialGpu{});
        MToonMaterialGpu blend;
        blend.blend = true;
        const uint32_t blend_toon = fixture.AddToonMaterial(blend);

        RenderScene scene;
        scene.camera =
            RenderCamera{.camera = Camera::LookAt({0.0f, 0.0f, -8.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f})};
        scene.materials.push_back(
            {.model = Tests::DeferredFixture::BUILTIN_MODEL, .material = opaque_toon, .mtoon = true});
        scene.materials.push_back(
            {.model = Tests::DeferredFixture::BUILTIN_MODEL, .material = blend_toon, .mtoon = true});
        for (uint32_t i = 0; i < 2; ++i)
        {
            RenderMeshItem item;
            item.world = MakeScaling({2.0f - static_cast<float>(i), 2.0f, 2.0f});
            item.previous_world = item.world;
            item.model = Tests::DeferredFixture::BUILTIN_MODEL;
            item.mesh = Tests::DeferredFixture::CUBE_MESH;
            item.material_first = i;
            item.material_count = 1;
            scene.meshes.push_back(item);
        }
        scene.volumes.push_back(Global(*profile));
        (void)fixture.Render(scene);
        CHECK(fixture.GetDebugMessageCount() == 0);

        const std::vector<std::string>& names = fixture.GetExecutedPassNames();
        const auto index_of = [&names](std::string_view name) {
            const auto found = std::ranges::find(names, name);
            REQUIRE_MESSAGE(found != names.end(), name);
            return found - names.begin();
        };
        const auto aerial = index_of("AerialPerspective");
        CHECK(index_of("AerialPerspectiveLut") < aerial);
        CHECK(index_of("Sky") < aerial);
        CHECK(index_of("ToonForward") < aerial);
        CHECK(aerial < index_of("Transparent"));
    }
}
