#pragma once

#include <cstdint>
#include <filesystem>
#include <format>
#include <string_view>

#include "Core/Log.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/RenderPipelineAsset.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
}

// DeferredRenderer の PSO と資源を作る関数。DeferredRenderer の実装のファイルだけが使う。
// SRV と UAV の番号は作る順番で決まるので、呼ぶ順番を変えない。
namespace SDEngine::RenderPipeline
{
    struct DeferredPassData;

    // 失敗をログに書いて、そのまま返す。
    template <typename T> Result<T> Report(Result<T> result, std::string_view what)
    {
        if (!result)
        {
            LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
        }
        return result;
    }

    struct ShaderPair
    {
        RenderHardwareInterface::ShaderBinary vertex;
        RenderHardwareInterface::ShaderBinary pixel;
    };

    // 同じファイルから、頂点とピクセルのシェーダをコンパイルする。失敗はログに書く。
    [[nodiscard]] Result<ShaderPair> CompilePair(RenderHardwareInterface::ShaderCompiler& compiler,
                                                 const std::filesystem::path& directory, const char* file,
                                                 const char* vertex_entry = "VSMain",
                                                 const char* pixel_entry = "PSMain");
    // 拡散項に合わせて、光を計算するシェーダ（Deferred Lighting、Transparent、粒）をコンパイルする。
    [[nodiscard]] Result<ShaderPair> CompileLitPair(RenderHardwareInterface::ShaderCompiler& compiler,
                                                    const std::filesystem::path& directory, const char* file,
                                                    const char* vertex_entry, DiffuseModel diffuse_model,
                                                    const char* pixel_entry = "PSMain");
    // Depth Prepass、GBuffer、MToon の PSO。
    [[nodiscard]] Result<void> CreateGeometryPipelines(RenderHardwareInterface::Device& device, DeferredPassData& data,
                                                       RenderHardwareInterface::ShaderCompiler& compiler,
                                                       const std::filesystem::path& directory);
    // 影の PSO と、カスケードとアトラスのテクスチャと SRV。data.shadow_settings を先に入れておく。
    [[nodiscard]] Result<void> CreateShadowResources(RenderHardwareInterface::Device& device,
                                                     RenderHardwareInterface::DescriptorHeap& heap,
                                                     DeferredPassData& data,
                                                     RenderHardwareInterface::ShaderCompiler& compiler,
                                                     const std::filesystem::path& directory);
    // Deferred Lighting と Transparent（片面と両面）の PSO。拡散項を変えたときも、これで作り直す。
    [[nodiscard]] Result<void> CreateLitPipelines(RenderHardwareInterface::Device& device, DeferredPassData& data,
                                                  RenderHardwareInterface::ShaderCompiler& compiler,
                                                  const std::filesystem::path& directory, DiffuseModel diffuse_model);
    // Sky の PSO、大気の LUT、空気遠近の LUT と PSO。
    [[nodiscard]] Result<void> CreateAtmosphereResources(RenderHardwareInterface::Device& device,
                                                         RenderHardwareInterface::DescriptorHeap& heap,
                                                         DeferredPassData& data,
                                                         RenderHardwareInterface::ShaderCompiler& compiler,
                                                         const std::filesystem::path& directory);
    // 深度のピラミッド、GTAO、SSR、Contact Shadows の PSO。
    [[nodiscard]] Result<void> CreateScreenSpacePipelines(RenderHardwareInterface::Device& device,
                                                          DeferredPassData& data,
                                                          RenderHardwareInterface::ShaderCompiler& compiler,
                                                          const std::filesystem::path& directory);
    // デバッグ表示、Post / TAA の確認表示、背景の塗りつぶし、Wireframe の PSO。
    [[nodiscard]] Result<void> CreateDebugPipelines(RenderHardwareInterface::Device& device, DeferredPassData& data,
                                                    RenderHardwareInterface::ShaderCompiler& compiler,
                                                    const std::filesystem::path& directory,
                                                    RenderHardwareInterface::Format output_format);
}
