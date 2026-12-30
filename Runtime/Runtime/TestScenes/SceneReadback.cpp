#include "Runtime/TestScenes/SceneReadback.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <utility>

#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/PathTracer/PathTracer.h"
#include "RenderPipeline/PathTracer/PathTracerEnvironment.h"
#include "RenderPipeline/RaytracingScene.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // --capture-texture MotionVectors の書き出し。値は UV の単位で小さいので、この倍率で 0.5 を中心に広げる。
        constexpr float MOTION_VECTOR_CAPTURE_SCALE = 32.0f;

        float HalfToFloat(uint16_t half) noexcept
        {
            const int exponent = (half >> 10) & 0x1F;
            const float mantissa = static_cast<float>(half & 0x3FF);
            float value = 0.0f;
            if (exponent == 0)
            {
                value = std::ldexp(mantissa, -24);
            }
            else if (exponent == 31)
            {
                value = mantissa == 0.0f ? INFINITY : NAN;
            }
            else
            {
                value = std::ldexp(mantissa + 1024.0f, exponent - 25);
            }
            return (half & 0x8000) != 0 ? -value : value;
        }

        uint8_t ToUnorm8(float value) noexcept
        {
            // NaN は 0 に落とす。
            if (!(value > 0.0f))
            {
                return 0;
            }
            return static_cast<uint8_t>(std::lround(std::min(value, 1.0f) * 255.0f));
        }
    }

    // Scene Color（Rgba16Float）を、掛けてあった露出係数で割って、露出前の線形の RGB（float 3 つ）に戻す。
    // 露出の状態が無い（ポストプロセスを通らない）ときは割らない。バイト数が足りないときは空を返す。
    std::vector<float> DecodeSceneColor(const std::vector<uint8_t>& state, const std::vector<uint8_t>& color,
                                        uint32_t width, uint32_t height, bool has_exposure)
    {
        const size_t count = static_cast<size_t>(width) * height;
        if (color.size() < count * 4 * sizeof(uint16_t))
        {
            return {};
        }
        float used = 1.0f;
        if (has_exposure && state.size() >= RenderPipeline::EXPOSURE_BUFFER_SIZE)
        {
            std::memcpy(&used, state.data() + RenderPipeline::EXPOSURE_OFFSET_USED, sizeof(float));
            used = used > 0.0f ? used : 1.0f;
        }
        std::vector<float> rgb(count * 3);
        for (size_t pixel = 0; pixel < count; ++pixel)
        {
            uint16_t half[4] = {};
            std::memcpy(half, color.data() + pixel * sizeof(half), sizeof(half));
            for (size_t channel = 0; channel < 3; ++channel)
            {
                rgb[pixel * 3 + channel] = HalfToFloat(half[channel]) / used;
            }
        }
        return rgb;
    }
    // 露出のバッファと最後のフレームの Scene Color（Rgba16Float）から、自動露出の報告を作る。
    // 度数は Shaders/PostProcess/ExposureHistogram.hlsl
    // と同じ式で数える（掛けてあった露出係数で割って放射輝度に戻す）。 バイト数が足りないときは、is_valid
    // が偽のまま返す。深度を読まないので、カメラの背景の色で塗った画素も数える。背景の色を塗るシーンでは、
    // GPU の度数と合わない。
    ExposureReport MakeExposureReport(const std::vector<uint8_t>& state, const std::vector<uint8_t>& color,
                                      uint32_t width, uint32_t height, const RenderPipeline::ExposureSettings& settings)
    {
        ExposureReport report;
        const size_t count = static_cast<size_t>(width) * height;
        if (state.size() < RenderPipeline::EXPOSURE_BUFFER_SIZE || color.size() < count * 4 * sizeof(uint16_t))
        {
            return report;
        }
        float used = 1.0f;
        std::memcpy(&used, state.data() + RenderPipeline::EXPOSURE_OFFSET_USED, sizeof(float));
        std::memcpy(&report.ev, state.data() + RenderPipeline::EXPOSURE_OFFSET_EV, sizeof(float));
        used = used > 0.0f ? used : 1.0f;
        report.histogram.assign(RenderPipeline::EXPOSURE_HISTOGRAM_BIN_COUNT, 0);
        for (uint32_t y = 0; y < height; ++y)
        {
            for (uint32_t x = 0; x < width; ++x)
            {
                uint16_t half[4] = {};
                std::memcpy(half, color.data() + (static_cast<size_t>(y) * width + x) * sizeof(half), sizeof(half));
                const float luminance =
                    (0.2126f * HalfToFloat(half[0]) + 0.7152f * HalfToFloat(half[1]) + 0.0722f * HalfToFloat(half[2])) /
                    used;
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
                const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
                const uint32_t weight =
                    RenderPipeline::ComputeMeteringWeight(static_cast<int32_t>(settings.metering_mode), u, v);
                if (weight > 0)
                {
                    report.histogram[RenderPipeline::ComputeHistogramBin(
                        luminance, RenderPipeline::EXPOSURE_HISTOGRAM_EV_MIN,
                        RenderPipeline::EXPOSURE_HISTOGRAM_EV_MAX)] += weight;
                }
            }
        }
        report.histogram_ev_min = RenderPipeline::EXPOSURE_HISTOGRAM_EV_MIN;
        report.histogram_ev_max = RenderPipeline::EXPOSURE_HISTOGRAM_EV_MAX;
        report.mode = static_cast<int32_t>(settings.mode);
        report.limit_min = settings.limit_min;
        report.limit_max = settings.limit_max;
        report.low_percent = settings.low_percent;
        report.high_percent = settings.high_percent;
        report.compensation = settings.compensation;
        report.is_valid = true;
        return report;
    }

    // Rg16Float のモーションベクトルを Rgba8（R = 0.5 + 倍率 * x、G = 0.5 + 倍率 * y、B = 0、A = 1）にする。
    std::vector<uint8_t> EncodeMotionVectors(const std::vector<uint8_t>& source, uint32_t width, uint32_t height)
    {
        const size_t count = static_cast<size_t>(width) * height;
        std::vector<uint8_t> pixels(count * 4, 0);
        for (size_t index = 0; index < count && (index + 1) * 4 <= source.size(); ++index)
        {
            uint16_t half[2] = {};
            std::memcpy(half, source.data() + index * sizeof(half), sizeof(half));
            pixels[index * 4 + 0] = ToUnorm8(0.5f + MOTION_VECTOR_CAPTURE_SCALE * HalfToFloat(half[0]));
            pixels[index * 4 + 1] = ToUnorm8(0.5f + MOTION_VECTOR_CAPTURE_SCALE * HalfToFloat(half[1]));
            pixels[index * 4 + 3] = 255;
        }
        return pixels;
    }

    // リファレンス・パストレーサで、目標の spp まで蓄積して float の RGBA（RGB が平均、A が
    // spp）を返す。
    Result<std::vector<float>> RenderPathTraced(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                Rhi::FrameResources& frames, const RenderPipeline::RenderScene& scene,
                                                std::span<const RenderPipeline::GpuModel> models,
                                                RenderPipeline::MaterialCache& materials,
                                                const TestSceneRequest& request, uint32_t width, uint32_t height)
    {
        // TLAS の行（メッシュの数）の上限。Sponza（約 100）が入る大きさ。
        constexpr uint32_t MAX_ROWS = 1024;
        RenderPipeline::PathTracerSettings settings;
        if (*request.path_tracer == "indirect-diffuse")
        {
            settings.mode = RenderPipeline::PathTracerMode::IndirectDiffuse;
        }
        else if (*request.path_tracer != "all")
        {
            LogError(std::format("--path-tracer の値が正しくない: {}", *request.path_tracer));
            return std::unexpected(E_INVALIDARG);
        }
        settings.spp = request.path_tracer_spp;
        settings.seed = request.path_tracer_seed;

        auto root = Rhi::RootSignature::Create(device);
        if (!root)
        {
            return std::unexpected(root.error());
        }
        const auto shader_directory = Rhi::GetShaderDirectory();
        if (!shader_directory)
        {
            return std::unexpected(shader_directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const RenderPipeline::PathTracerEnvironment environment = RenderPipeline::MakePathTracerEnvironment(scene);
        auto tracer = RenderPipeline::PathTracer::Create(
            device, heap, **root, compiler, *shader_directory / "PathTracer" / "PathTracer.hlsl", width, height,
            MAX_ROWS, std::max<uint32_t>(16, static_cast<uint32_t>(scene.lights.size())));
        if (!tracer)
        {
            return std::unexpected(tracer.error());
        }
        auto raytracing = RenderPipeline::RaytracingScene::Create(device, heap, 1, MAX_ROWS);
        if (!raytracing)
        {
            return std::unexpected(raytracing.error());
        }
        const uint64_t bytes = static_cast<uint64_t>(width) * height * 4 * sizeof(float);
        auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, bytes);
        if (!readback)
        {
            return std::unexpected(readback.error());
        }
        bool first = true;
        while (!(*tracer)->IsConverged())
        {
            if (const auto begun = frames.BeginFrame(); !begun)
            {
                return std::unexpected(begun.error());
            }
            Rhi::CommandList& commands = frames.GetCommandList();
            Result<void> recorded;
            if (first)
            {
                recorded = (*raytracing)->Update(commands, scene, models, &materials, 0);
                first = false;
            }
            if (recorded)
            {
                recorded =
                    (*tracer)->Render(commands, scene, environment, **raytracing, 0, models, materials, settings);
            }
            if (recorded && (*tracer)->IsConverged())
            {
                commands.CopyBufferToReadback((*tracer)->GetAccumulation(), **readback);
            }
            // 記録に失敗しても、フレームは閉じる。
            const auto ended = frames.EndFrame();
            if (!recorded)
            {
                return std::unexpected(recorded.error());
            }
            if (!ended)
            {
                return std::unexpected(ended.error());
            }
        }
        if (const auto idle = frames.WaitIdle(); !idle)
        {
            return std::unexpected(idle.error());
        }
        const auto data = (*readback)->Read();
        if (!data)
        {
            return std::unexpected(data.error());
        }
        if (data->size() < bytes)
        {
            return std::unexpected(E_FAIL);
        }
        std::vector<float> pixels(static_cast<size_t>(width) * height * 4);
        std::memcpy(pixels.data(), data->data(), bytes);
        LogInfo(std::format("パストレーサ: {} x {}、{} spp、seed {}、モード {}", width, height, settings.spp,
                            settings.seed, *request.path_tracer));
        return pixels;
    }
}
