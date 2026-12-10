#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Common/GpuTestContext.h"
#include "Common/TestFiles.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/Toon/MToonObjectConstants.h"
#include "RenderPipeline/Toon/MToonReference.h"
#include "Shaders/MToonShading.h"

// 共通ヘッダ（MToonShading.h）の float と、double の参照実装（MToonReference）と、GPU
// を比べる。
namespace
{
    namespace Reference = SDEngine::RenderPipeline::MToonReference;
    using SDEngine::Double3;

    // 入力の並び: 法線と光の向きの角度（0 から 180 度を 15 度ごと）、影の減衰（0、0.5、1）、shadingShift（-1、0、1）、
    // shadingToony（0、0.5、0.9、1）、giEqualization（0、0.9、1）、rimFresnelPower（0.5、5）、rimLift（0、0.3）、
    // rimLightingMix（0、1）。色と SH9 は固定の値。
    std::vector<MToonShadeInput> MakeCases()
    {
        MToonSh9 sh9{};
        for (int i = 0; i < 9; ++i)
        {
            sh9.c[i] = {0.9f / (1.0f + static_cast<float>(i)), 0.5f - 0.07f * static_cast<float>(i),
                        0.2f + 0.05f * static_cast<float>(i % 3)};
        }
        const float3 view = normalize(float3{0.3f, 0.5f, 0.81f});
        std::vector<MToonShadeInput> cases;
        for (int degrees = 0; degrees <= 180; degrees += 15)
        {
            const float angle = static_cast<float>(degrees) * std::numbers::pi_v<float> / 180.0f;
            for (const float shadow : {0.0f, 0.5f, 1.0f})
                for (const float shift : {-1.0f, 0.0f, 1.0f})
                    for (const float toony : {0.0f, 0.5f, 0.9f, 1.0f})
                        for (const float gi : {0.0f, 0.9f, 1.0f})
                            for (const float power : {0.5f, 5.0f})
                                for (const float lift : {0.0f, 0.3f})
                                    for (const float mix : {0.0f, 1.0f})
                                    {
                                        MToonShadeInput c{};
                                        c.surface.normal = {0.0f, 1.0f, 0.0f};
                                        c.surface.view = view;
                                        c.surface.lit_color = {0.9f, 0.7f, 0.6f};
                                        c.surface.shade_color = {0.4f, 0.3f, 0.35f};
                                        c.surface.emission = {0.05f, 0.0f, 0.1f};
                                        c.surface.matcap = {0.1f, 0.12f, 0.08f};
                                        c.surface.rim_color = {0.8f, 0.9f, 1.0f};
                                        c.surface.rim_multiply = {1.0f, 0.5f, 0.75f};
                                        c.surface.shading_shift = shift;
                                        c.surface.shading_toony = toony;
                                        c.surface.gi_equalization = gi;
                                        c.surface.rim_fresnel_power = power;
                                        c.surface.rim_lift = lift;
                                        c.surface.rim_lighting_mix = mix;
                                        c.light.direction = {std::sin(angle), std::cos(angle), 0.0f};
                                        c.light.color = {2.0f, 1.8f, 1.5f};
                                        c.light.shadow_attenuation = shadow;
                                        c.sh9 = sh9;
                                        cases.push_back(c);
                                    }
        }
        return cases;
    }

    // Normal Map の入力: 傾いた TBN（直交でなくてもよい。接線は UV の微分から作るため）と、法線のテクスチャの値と scale
    // を 振る。
    std::vector<MToonNormalMapInput> MakeNormalMapCases()
    {
        std::vector<MToonNormalMapInput> cases;
        for (const float tilt : {0.0f, 0.4f, 1.1f})
            for (const float scale : {0.0f, 0.5f, 1.0f, 2.0f})
                for (const float3 sampled :
                     {float3{0.5f, 0.5f, 1.0f}, float3{0.8f, 0.3f, 0.9f}, float3{0.1f, 0.9f, 0.7f}})
                {
                    MToonNormalMapInput c{};
                    c.normal = normalize(float3{std::sin(tilt), 0.6f, std::cos(tilt)});
                    c.tangent = normalize(float3{std::cos(tilt), 0.1f, -std::sin(tilt)});
                    c.bitangent = normalize(float3{0.05f, 1.0f, 0.2f});
                    c.sampled = sampled;
                    c.scale = scale;
                    cases.push_back(c);
                }
        return cases;
    }

    double MaxError(const float3& actual, const Double3& expected)
    {
        return std::max(
            {std::abs(actual.x - expected.x), std::abs(actual.y - expected.y), std::abs(actual.z - expected.z)});
    }

    double MaxScaledError(const float3& actual, const Double3& expected)
    {
        const auto scaled = [](double a, double e) { return std::abs(a - e) / std::max(1.0, std::abs(e)); };
        return std::max({scaled(actual.x, expected.x), scaled(actual.y, expected.y), scaled(actual.z, expected.z)});
    }
}

TEST_CASE("the shared MToon header compiled as C++ matches the double reference within 1e-5") // (2)
{
    double max_error = 0.0;
    for (const MToonShadeInput& c : MakeCases())
    {
        max_error = std::max(max_error, MaxError(MToonShade(c.surface, c.light, c.sh9), Reference::Shade(c)));
    }
    SDEngine::LogInfo(std::format("MToon CPU max error: {}", max_error));
    CHECK(max_error <= SDEngine::Tests::GetTolerance("mtoon_cpu"));
}

TEST_CASE("each MToon term matches the reference on its own") // (2) の補助。項ごとに切り分ける
{
    double factor_error = 0.0;
    double direct_error = 0.0;
    double gi_error = 0.0;
    double rim_error = 0.0;
    double emission_error = 0.0;
    for (const MToonShadeInput& c : MakeCases())
    {
        factor_error = std::max(factor_error, std::abs(MToonShadingFactor(c.surface, c.light) -
                                                       Reference::ShadingFactor(c.surface, c.light)));
        direct_error = std::max(
            direct_error, MaxError(MToonDirectLight(c.surface, c.light), Reference::DirectLight(c.surface, c.light)));
        gi_error = std::max(gi_error, MaxError(MToonGlobalIllumination(c.surface, c.sh9),
                                               Reference::GlobalIllumination(c.surface, c.sh9)));
        const float3 lighting = float3{0.5f, 0.6f, 0.7f};
        rim_error =
            std::max(rim_error, MaxError(MToonRim(c.surface, lighting), Reference::Rim(c.surface, {0.5, 0.6, 0.7})));
        emission_error = std::max(emission_error, MaxError(MToonEmission(c.surface), Reference::Emission(c.surface)));
    }
    const double tolerance = SDEngine::Tests::GetTolerance("mtoon_cpu");
    CHECK(factor_error <= tolerance);
    CHECK(direct_error <= tolerance);
    CHECK(gi_error <= tolerance);
    CHECK(rim_error <= tolerance);
    CHECK(emission_error <= tolerance);
}

TEST_CASE("each debug term equals the matching intermediate value of the reference")
{
    double errors[5] = {};
    for (const MToonShadeInput& c : MakeCases())
    {
        const float3 direct = MToonDirectLight(c.surface, c.light);
        const Double3 ref_direct = Reference::DirectLight(c.surface, c.light);
        const Double3 ref_gi = Reference::GlobalIllumination(c.surface, c.sh9);
        const double factor = Reference::ShadingFactor(c.surface, c.light);
        const double shadow = c.light.shadow_attenuation;
        const Double3 ref_lighting{ref_direct.x + ref_gi.x, ref_direct.y + ref_gi.y, ref_direct.z + ref_gi.z};
        // GI Equalization の表示は、Lit の色を掛けない係数の平均（灰色）
        MToonSurface white = c.surface;
        white.lit_color = float3{1.0f, 1.0f, 1.0f};
        const Double3 ref_white_gi = Reference::GlobalIllumination(white, c.sh9);
        const double gi_gray = (ref_white_gi.x + ref_white_gi.y + ref_white_gi.z) / 3.0;
        const Double3 expected[5] = {{factor, factor, factor},
                                     {shadow, shadow, shadow},
                                     {gi_gray, gi_gray, gi_gray},
                                     Reference::Rim(c.surface, ref_lighting),
                                     Reference::Emission(c.surface)};
        const int modes[5] = {MTOON_DEBUG_SHADING, MTOON_DEBUG_SHADOW, MTOON_DEBUG_GI_EQUALIZATION, MTOON_DEBUG_RIM,
                              MTOON_DEBUG_EMISSION};
        for (int i = 0; i < 5; ++i)
        {
            errors[i] =
                std::max(errors[i], MaxError(MToonDebugTerm(modes[i], c.surface, c.light, direct, c.sh9), expected[i]));
        }
    }
    const double tolerance = SDEngine::Tests::GetTolerance("mtoon_cpu");
    for (const double error : errors)
    {
        CHECK(error <= tolerance);
    }
    // Off は使わない値。0 を返す
    const MToonShadeInput c = MakeCases().front();
    const float3 off = MToonDebugTerm(MTOON_DEBUG_OFF, c.surface, c.light, float3{}, c.sh9);
    CHECK(off.x == 0.0f);
}

TEST_CASE("the shared MToon Normal Map function matches the double reference within 1e-5") // (2)
{
    double max_error = 0.0;
    for (const MToonNormalMapInput& c : MakeNormalMapCases())
    {
        max_error = std::max(max_error, MaxError(MToonApplyNormalMap(c), Reference::ApplyNormalMap(c)));
    }
    SDEngine::LogInfo(std::format("MToon Normal Map CPU max error: {}", max_error));
    CHECK(max_error <= SDEngine::Tests::GetTolerance("mtoon_cpu"));
}

TEST_CASE("a flat Normal Map sample keeps the geometric normal")
{
    MToonNormalMapInput c = MakeNormalMapCases().front();
    c.sampled = {0.5f, 0.5f, 1.0f};
    c.scale = 1.0f;
    const float3 result = MToonApplyNormalMap(c);
    CHECK(result.x == doctest::Approx(c.normal.x).epsilon(1e-5));
    CHECK(result.y == doctest::Approx(c.normal.y).epsilon(1e-5));
    CHECK(result.z == doctest::Approx(c.normal.z).epsilon(1e-5));
}

TEST_CASE("MToon shading keeps its basic behaviour")
{
    MToonShadeInput c = MakeCases().front();
    c.light.shadow_attenuation = 1.0f;
    c.surface.shading_shift = 0.0f;
    c.surface.shading_toony = 0.5f;
    c.light.direction = {0.0f, 1.0f, 0.0f}; // 法線と同じ向き: Lit
    CHECK(MToonShadingFactor(c.surface, c.light) == doctest::Approx(1.0f));
    c.light.direction = {0.0f, -1.0f, 0.0f}; // 逆: Shade
    CHECK(MToonShadingFactor(c.surface, c.light) == doctest::Approx(0.0f));
    c.light.direction = {0.0f, 1.0f, 0.0f};
    c.light.shadow_attenuation = 0.0f; // 影の中は Shade
    CHECK(MToonShadingFactor(c.surface, c.light) == doctest::Approx(0.0f));
}

TEST_CASE("MToon on the GPU matches the double reference within 1e-4 x max(1, |cpu|)") // (3)
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<MToonShadeInput> inputs = MakeCases();
    const std::vector<float3> gpu_values =
        SDEngine::Tests::RunComputeAndReadBack<float3>(gpu, "MToonReadback.hlsl", inputs);
    REQUIRE(gpu_values.size() == inputs.size());
    double max_scaled_error = 0.0;
    for (size_t i = 0; i < inputs.size(); ++i)
    {
        max_scaled_error = std::max(max_scaled_error, MaxScaledError(gpu_values[i], Reference::Shade(inputs[i])));
    }
    SDEngine::LogInfo(std::format("MToon GPU max scaled error: {}", max_scaled_error)); // 暫定値の記録
    CHECK(max_scaled_error <= SDEngine::Tests::GetTolerance("mtoon_gpu"));
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("the MToon Normal Map on the GPU matches the double reference within 1e-4 x max(1, |cpu|)") // (3)
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<MToonNormalMapInput> inputs = MakeNormalMapCases();
    const std::vector<float3> gpu_values =
        SDEngine::Tests::RunComputeAndReadBack<float3>(gpu, "MToonNormalReadback.hlsl", inputs);
    REQUIRE(gpu_values.size() == inputs.size());
    double max_scaled_error = 0.0;
    for (size_t i = 0; i < inputs.size(); ++i)
    {
        max_scaled_error =
            std::max(max_scaled_error, MaxScaledError(gpu_values[i], Reference::ApplyNormalMap(inputs[i])));
    }
    SDEngine::LogInfo(std::format("MToon Normal Map GPU max scaled error: {}", max_scaled_error));
    CHECK(max_scaled_error <= SDEngine::Tests::GetTolerance("mtoon_gpu"));
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("MToon.hlsl compiles for the vertex and pixel stages")
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    const auto directory = Rhi::GetShaderDirectory();
    REQUIRE(directory.has_value());
    Rhi::ShaderCompiler compiler;
    CHECK(compiler.Compile(*directory / "MToon.hlsl", "MToonVS", Rhi::ShaderStage::Vertex).has_value());
    CHECK(compiler.Compile(*directory / "MToon.hlsl", "PSMain", Rhi::ShaderStage::Pixel).has_value());
}

namespace
{
    // テストシーンを Runtime.exe で frames フレーム描いて、PNG のバイト列を返す。テストのデータが無ければ空を返す。
    std::vector<char> CaptureScene(const std::string& scene, int frames)
    {
        namespace Tests = SDEngine::Tests;
        const std::filesystem::path runtime_exe = Tests::RuntimeExePath();
        REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                        "Runtime.exe がまだビルドされていない: " << runtime_exe.string());
        const std::filesystem::path png_path = Tests::MakeTemporaryDirectory() / (scene + ".png");
        const std::vector<std::string> arguments = {
            "--scene", scene, "--frames", std::to_string(frames), "--capture", png_path.string(), "--debug-layer"};
        const auto result = Tests::RunChildProcess(runtime_exe, arguments);
        INFO(result.output);
        // 5 は、テストのデータ（モデル）が無いときの終了コード。画像テストと同じく、比べずに終わる。
        if (result.exit_code == 5)
        {
            return {};
        }
        REQUIRE(result.exit_code == 0);
        std::ifstream file(png_path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }
}

// 既定の露出（Physical Camera）では、最初のフレームから 2 フレーム目と同じ絵になる。露出を掛けずに書く項
// （GI、Emission、MatCap、Rim）が、最初のフレームだけ暗くならないことを見る。シーンは動かないので、絵は一致する。
TEST_CASE("MToon: the first frame is the same image as the second frame")
{
    const std::vector<char> first = CaptureScene("test_toon_upper_body", 1);
    if (first.empty())
    {
        MESSAGE("test_toon_upper_body のデータが無いので、比べない");
        return;
    }
    const std::vector<char> second = CaptureScene("test_toon_upper_body", 2);
    CHECK(first == second);
}

// 環境光は、シェーダが空の SH9 を読む。物体の定数は、それに掛ける Environment Intensity だけを運ぶ。
TEST_CASE("MToon object constants carry the environment intensity for the sky SH9")
{
    const SDEngine::RenderPipeline::MToonObjectConstants constants = SDEngine::RenderPipeline::MakeMToonObjectConstants(
        {}, SDEngine::Matrix4x4{}, SDEngine::Matrix4x4{}, 1.0f, MToonLight{}, 0.25f);
    CHECK(constants.ambient.x == 0.25f);
}
