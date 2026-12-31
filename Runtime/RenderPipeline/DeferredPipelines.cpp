#include "pch.h"

#include "RenderPipeline/DeferredPipelines.h"

#include <array>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>

#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/GBuffer.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/Shadows/ShadowConstants.h"
#include "RenderPipeline/Shadows/ShadowSettings.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // 拡散項に合わせて、Deferred Lighting と Transparent のシェーダをコンパイルする。Burley は、ソース
        // の先頭に DIFFUSE_MODEL_BURLEY の定義を足す（#line で、エラーの行の番号はファイルのまま）。
        Result<ShaderPair> CompileLitPair(Rhi::ShaderCompiler& compiler, const std::filesystem::path& directory,
                                          const char* file, const char* vertex_entry, DiffuseModel diffuse_model)
        {
            if (diffuse_model == DiffuseModel::Lambert)
            {
                return CompilePair(compiler, directory, file, vertex_entry);
            }
            const std::filesystem::path path = directory / file;
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
            {
                LogError(std::format("シェーダを開けない: {}", path.string()));
                return std::unexpected(E_FAIL);
            }
            const std::string source =
                "#define DIFFUSE_MODEL_BURLEY 1\n#line 1\n" + std::string(std::istreambuf_iterator<char>(stream), {});
            auto vertex = compiler.CompileSource(source, vertex_entry, Rhi::ShaderStage::Vertex, path);
            auto pixel = compiler.CompileSource(source, "PSMain", Rhi::ShaderStage::Pixel, path);
            if (!vertex || !pixel)
            {
                LogError(vertex ? pixel.error().message : vertex.error().message);
                return std::unexpected(E_FAIL);
            }
            return ShaderPair{.vertex = std::move(*vertex), .pixel = std::move(*pixel)};
        }
    }

    Result<ShaderPair> CompilePair(Rhi::ShaderCompiler& compiler, const std::filesystem::path& directory,
                                   const char* file, const char* vertex_entry, const char* pixel_entry)
    {
        auto vertex = compiler.Compile(directory / file, vertex_entry, Rhi::ShaderStage::Vertex);
        auto pixel = compiler.Compile(directory / file, pixel_entry, Rhi::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            LogError(vertex ? pixel.error().message : vertex.error().message);
            return std::unexpected(E_FAIL);
        }
        return ShaderPair{.vertex = std::move(*vertex), .pixel = std::move(*pixel)};
    }

    Result<void> CreateGeometryPipelines(Rhi::Device& device, DeferredPassData& data, Rhi::ShaderCompiler& compiler,
                                         const std::filesystem::path& directory)
    {
        const auto prepass = CompilePair(compiler, directory, "DepthPrepass.hlsl");
        const auto gbuffer = CompilePair(compiler, directory, "GBuffer.hlsl");
        const auto toon = CompilePair(compiler, directory, "MToon.hlsl", "MToonVS");
        const auto toon_prepass = CompilePair(compiler, directory, "MToonDepth.hlsl", "MToonVS", "PSDepth");
        const auto toon_transparent = CompilePair(compiler, directory, "MToon.hlsl", "MToonVS", "PSMainTransparent");
        const auto toon_outline = CompilePair(compiler, directory, "MToonOutline.hlsl", "OutlineVS", "OutlinePS");
        if (!prepass || !gbuffer || !toon || !toon_prepass || !toon_transparent || !toon_outline)
        {
            return std::unexpected(E_FAIL);
        }
        for (int double_sided = 0; double_sided < 2; ++double_sided)
        {
            Rhi::GraphicsPipelineOptions prepass_options;
            prepass_options.depth_format = DEPTH_FORMAT;
            prepass_options.double_sided = double_sided != 0;
            // Lit は参照値 0 を書く（MToon の印 1 の前に Lit が来たら、印を消す）。
            prepass_options.stencil = Rhi::StencilMode::WriteReference;
            auto prepass_pso =
                Report(Rhi::GraphicsPipelineState::Create(device, *data.root, prepass->vertex, prepass->pixel,
                                                          std::span<const Rhi::Format>(), prepass_options),
                       "Depth Prepass の PSO を作れない");
            if (!prepass_pso)
            {
                return std::unexpected(prepass_pso.error());
            }
            data.prepass[double_sided] = std::move(*prepass_pso);

            Rhi::GraphicsPipelineOptions gbuffer_options;
            gbuffer_options.depth_format = DEPTH_FORMAT;
            gbuffer_options.depth_compare = Rhi::DepthCompare::Equal;
            gbuffer_options.depth_write = false;
            gbuffer_options.double_sided = double_sided != 0;
            const std::array<Rhi::Format, 5> gbuffer_formats = {GBUFFER0_FORMAT, GBUFFER1_FORMAT, GBUFFER2_FORMAT,
                                                                GBUFFER3_FORMAT, MOTION_VECTORS_FORMAT};
            auto gbuffer_pso =
                Report(Rhi::GraphicsPipelineState::Create(device, *data.root, gbuffer->vertex, gbuffer->pixel,
                                                          gbuffer_formats, gbuffer_options),
                       "GBuffer の PSO を作れない");
            if (!gbuffer_pso)
            {
                return std::unexpected(gbuffer_pso.error());
            }
            data.gbuffer[double_sided] = std::move(*gbuffer_pso);

            // MToon の Depth Prepass（OPAQUE と MASK）。深度を書き、ステンシルに 1 を書く。
            Rhi::GraphicsPipelineOptions toon_prepass_options;
            toon_prepass_options.depth_format = DEPTH_FORMAT;
            toon_prepass_options.double_sided = double_sided != 0;
            toon_prepass_options.stencil = Rhi::StencilMode::WriteReference;
            auto toon_prepass_pso =
                Report(Rhi::GraphicsPipelineState::Create(device, *data.root, toon_prepass->vertex, toon_prepass->pixel,
                                                          std::span<const Rhi::Format>(), toon_prepass_options),
                       "MToon の Depth Prepass の PSO を作れない");
            if (!toon_prepass_pso)
            {
                return std::unexpected(toon_prepass_pso.error());
            }
            data.toon_prepass[double_sided] = std::move(*toon_prepass_pso);

            // MToon の Toon Forward（パス 9）: 深度は EQUAL で書かない。Scene Color と Motion Vectors に書く。
            Rhi::GraphicsPipelineOptions toon_options;
            toon_options.depth_format = DEPTH_FORMAT;
            toon_options.depth_compare = Rhi::DepthCompare::Equal;
            toon_options.depth_write = false;
            toon_options.double_sided = double_sided != 0;
            const std::array<Rhi::Format, 2> toon_formats = {SCENE_COLOR_FORMAT, MOTION_VECTORS_FORMAT};
            auto toon_pso = Report(Rhi::GraphicsPipelineState::Create(device, *data.root, toon->vertex, toon->pixel,
                                                                      toon_formats, toon_options),
                                   "MToon の PSO を作れない");
            if (!toon_pso)
            {
                return std::unexpected(toon_pso.error());
            }
            data.toon[double_sided] = std::move(*toon_pso);

            if (double_sided == 0)
            {
                // MToon のアウトライン（パス 10）: 表面を捨て、裏面を深度 Greater で書く。
                Rhi::GraphicsPipelineOptions outline_options;
                outline_options.depth_format = DEPTH_FORMAT;
                outline_options.depth_compare = Rhi::DepthCompare::Greater;
                outline_options.depth_write = true;
                outline_options.cull_front = true;
                auto outline_pso =
                    Report(Rhi::GraphicsPipelineState::Create(device, *data.root, toon_outline->vertex,
                                                              toon_outline->pixel, toon_formats, outline_options),
                           "MToon のアウトラインの PSO を作れない");
                if (!outline_pso)
                {
                    return std::unexpected(outline_pso.error());
                }
                data.toon_outline = std::move(*outline_pso);
            }

            // MToon の BLEND（パス 13）。Premultiplied Alpha。transparentWithZWrite で深度を書く PSO を選ぶ。
            for (int z_write = 0; z_write < 2; ++z_write)
            {
                Rhi::GraphicsPipelineOptions toon_blend_options;
                toon_blend_options.depth_format = DEPTH_FORMAT;
                toon_blend_options.depth_write = z_write != 0;
                toon_blend_options.double_sided = double_sided != 0;
                toon_blend_options.premultiplied_alpha = true;
                // Scene Color のアルファは、背景が残っている割合。重ねた分だけ減らす。
                toon_blend_options.attenuate_destination_alpha = true;
                auto toon_blend_pso = Report(
                    Rhi::GraphicsPipelineState::Create(device, *data.root, toon_transparent->vertex,
                                                       toon_transparent->pixel, SCENE_COLOR_FORMAT, toon_blend_options),
                    "MToon の Transparent の PSO を作れない");
                if (!toon_blend_pso)
                {
                    return std::unexpected(toon_blend_pso.error());
                }
                data.toon_transparent[double_sided][z_write] = std::move(*toon_blend_pso);
            }
        }
        return {};
    }

    Result<void> CreateShadowResources(Rhi::Device& device, Rhi::DescriptorHeap& heap, DeferredPassData& data,
                                       Rhi::ShaderCompiler& compiler, const std::filesystem::path& directory)
    {
        const auto shadow_caster = CompilePair(compiler, directory, "ShadowCaster.hlsl");
        if (!shadow_caster)
        {
            return std::unexpected(E_FAIL);
        }
        // 影の深度（D32_FLOAT）。Depth Bias は PSO のラスタライザの深度バイアスで掛ける（Normal Bias は
        // ShadowCaster.hlsl）。 ライトごとの値に合わせて選べるように、段ごとに PSO
        // を作る。薄い面も落とすように、裏面も描く。Reverse-Z なので、 奥へずらすには負の値。
        for (uint32_t level = 0; level < SHADOW_DEPTH_BIAS_LEVELS; ++level)
        {
            const float bias = static_cast<float>(level) * SHADOW_DEPTH_BIAS_STEP;
            Rhi::GraphicsPipelineOptions caster_options;
            caster_options.depth_format = Rhi::Format::D32Float;
            caster_options.double_sided = true;
            caster_options.depth_bias = -static_cast<int32_t>(bias * static_cast<float>(SHADOW_DEPTH_BIAS_UNITS));
            caster_options.slope_scaled_depth_bias = -bias * SHADOW_SLOPE_BIAS_PER_UNIT;
            auto caster_pso = Report(Rhi::GraphicsPipelineState::Create(device, *data.root, shadow_caster->vertex,
                                                                        shadow_caster->pixel,
                                                                        std::span<const Rhi::Format>(), caster_options),
                                     "影の PSO を作れない");
            if (!caster_pso)
            {
                return std::unexpected(caster_pso.error());
            }
            data.shadow_caster[level] = std::move(*caster_pso);
        }

        auto cascade_map =
            Report(Rhi::Texture::CreateShadowMap(device, data.shadow_settings.resolution,
                                                 data.shadow_settings.resolution, data.shadow_settings.cascade_count),
                   "カスケードの影のテクスチャを作れない");
        auto atlas_map = Report(Rhi::Texture::CreateShadowMap(device, SHADOW_ATLAS_SIZE, SHADOW_ATLAS_SIZE, 1),
                                "影のアトラスを作れない");
        if (!cascade_map || !atlas_map)
        {
            return std::unexpected(E_FAIL);
        }
        data.cascade_shadow_map = std::move(*cascade_map);
        data.atlas_shadow_map = std::move(*atlas_map);
        if (!Report(data.cascade_shadow_map->CreateSrv(heap), "カスケードの影の SRV を作れない") ||
            !Report(data.atlas_shadow_map->CreateSrv(heap), "影のアトラスの SRV を作れない"))
        {
            return std::unexpected(E_FAIL);
        }
        return {};
    }

    Result<void> CreateLitPipelines(Rhi::Device& device, DeferredPassData& data, Rhi::ShaderCompiler& compiler,
                                    const std::filesystem::path& directory, DiffuseModel diffuse_model)
    {
        const auto lighting = CompileLitPair(compiler, directory, "DeferredLighting.hlsl", "VSMain", diffuse_model);
        const auto transparent =
            CompileLitPair(compiler, directory, "Transparent.hlsl", "TransparentVS", diffuse_model);
        if (!lighting || !transparent)
        {
            return std::unexpected(E_FAIL);
        }
        // フルスクリーンの三角形は、裏表を見ない。
        Rhi::GraphicsPipelineOptions fullscreen_options;
        fullscreen_options.double_sided = true;
        auto lighting_pso =
            Report(Rhi::GraphicsPipelineState::Create(device, *data.root, lighting->vertex, lighting->pixel,
                                                      SCENE_COLOR_FORMAT, fullscreen_options),
                   "Deferred Lighting の PSO を作れない");
        if (!lighting_pso)
        {
            return std::unexpected(lighting_pso.error());
        }
        std::array<std::unique_ptr<Rhi::GraphicsPipelineState>, 2> transparent_psos;
        for (uint32_t double_sided = 0; double_sided < 2; ++double_sided)
        {
            // 透明: 深度は読むだけ（書かない）。Premultiplied Alpha。
            Rhi::GraphicsPipelineOptions transparent_options;
            transparent_options.depth_format = DEPTH_FORMAT;
            transparent_options.depth_write = false;
            transparent_options.double_sided = double_sided != 0;
            transparent_options.premultiplied_alpha = true;
            // Scene Color のアルファは、背景が残っている割合。重ねた分だけ減らす。
            transparent_options.attenuate_destination_alpha = true;
            auto transparent_pso =
                Report(Rhi::GraphicsPipelineState::Create(device, *data.root, transparent->vertex, transparent->pixel,
                                                          SCENE_COLOR_FORMAT, transparent_options),
                       "Transparent の PSO を作れない");
            if (!transparent_pso)
            {
                return std::unexpected(transparent_pso.error());
            }
            transparent_psos[double_sided] = std::move(*transparent_pso);
        }
        data.lighting = std::move(*lighting_pso);
        data.transparent[0] = std::move(transparent_psos[0]);
        data.transparent[1] = std::move(transparent_psos[1]);
        return {};
    }
}
