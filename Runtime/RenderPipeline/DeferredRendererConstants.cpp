#include "pch.h"

#include "RenderPipeline/DeferredRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

#include "Core/Assert.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/AtmosphereParameters.h"
#include "RenderPipeline/Debug/PostTaaDebugSettings.h"
#include "RenderPipeline/DeferredPipelines.h"
#include "RenderPipeline/FrameConstants.h"
#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/PunctualLights.h"
#include "RenderPipeline/ReflectionProbeCapture.h"
#include "RenderPipeline/Shadows/CascadedShadowMap.h"
#include "RenderPipeline/Shadows/ShadowAtlas.h"
#include "RenderPipeline/Shadows/ShadowConstants.h"
#include "RenderPipeline/TemporalAA/JitterSequence.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"
#include "RenderPipeline/Toon/ToonLightInput.h"
#include "RenderPipeline/Volume/Overrides/PhysicallyBasedSky.h"
#include "Shaders/MToonShading.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;
    }

    Float3 DeferredRenderer::SunTransmittance(const RenderScene& scene)
    {
        if (!scene.sun || scene.uniform_environment)
        {
            return {1, 1, 1};
        }
        return ComputeSunTransmittance(MakeAtmosphereParameters(PhysicallyBasedSky{}, scene.sun->to_light, {1, 1, 1}));
    }

    std::array<float, 32> DeferredRenderer::ComputeAtmosphereParams(const RenderScene& scene)
    {
        // Volume の解決はまだ renderer に無いので、PhysicallyBasedSky の既定値を使う。太陽が無いときは、光の色
        // 0（空は暗い）。
        const PhysicallyBasedSky sky;
        const Float3 sun_direction = scene.sun ? scene.sun->to_light : Float3{0, 1, 0};
        const Float3 sun_color =
            scene.sun ? Float3{scene.sun->color.x * scene.sun->intensity, scene.sun->color.y * scene.sun->intensity,
                               scene.sun->color.z * scene.sun->intensity}
                      : Float3{0, 0, 0};
        AtmosphereParameters atmosphere = MakeAtmosphereParameters(sky, sun_direction, sun_color);
        if (scene.uniform_environment)
        {
            atmosphere.sun_color = *scene.uniform_environment;
            atmosphere.uniform_environment = true;
        }
        return PackAtmosphereParameters(atmosphere);
    }

    MToonLight DeferredRenderer::WriteFrameConstants(const RenderScene& scene, const RenderView& view, float aspect,
                                                     bool keep_ssr_history, const ObjectConstantsRing& ring)
    {
        DeferredPassData& d = this->data;
        FrameConstants frame = {};
        frame.view_projection = view.camera->GetViewProjectionMatrix(aspect);
        frame.previous_view_projection = view.previous_camera.value_or(*view.camera).GetViewProjectionMatrix(aspect);
        frame.inverse_view_projection = Invert(frame.view_projection);
        // TAA のときだけ、ラスタライズの位置にジッタを掛ける。ほかは view_projection と同じ。
        frame.jittered_view_projection = frame.view_projection;
        // PP を通らないビューには掛けない（ジッタだけが残るため）。履歴を作れなければ TAA なしで描く。
        this->active_post->taa_inputs = {};
        // 被写界深度、モーションブラー、パニーニ投影が使うカメラの値。
        this->active_post->camera_fov_y = view.camera->fov_y;
        this->active_post->camera_near = view.camera->near_plane;
        this->active_post->camera_far = view.camera->far_plane;
        this->active_post->camera_reprojection =
            Multiply(frame.inverse_view_projection, frame.previous_view_projection);
        // アップスケールするときは、履歴を出力の大きさで作り、ジッタを常に掛ける（TAAU が TAA の代わりをする）。
        this->active_post->upscale_input_width = view.IsUpscaling() ? view.width : 0;
        this->active_post->upscale_input_height = view.IsUpscaling() ? view.height : 0;
        if ((view.anti_aliasing == AntiAliasingMode::TemporalAntiAliasing || view.IsUpscaling()) &&
            view.temporal_history != nullptr && !view.skip_exposure_and_post &&
            Report(EnsureTemporalHistory(*this->active_post->device, this->heap, this->frames, *view.temporal_history,
                                         view.IsUpscaling() ? view.output_width : view.width,
                                         view.IsUpscaling() ? view.output_height : view.height),
                   "TAA の履歴を作れない"))
        {
            // 前のカメラが無い（最初のフレームかカメラの切り替え）と、履歴の位置が求まらないので捨てる。
            // None から TAA に戻したフレームも、SSR History Copy が書いた履歴（透明の前の色）なので捨てる。
            if (!view.previous_camera || view.temporal_history->ssr_copy)
            {
                view.temporal_history->valid = false;
            }
            view.temporal_history->ssr_copy = false;
            this->active_post->taa_inputs.history = view.temporal_history;
            // Freeze Jitter のときは 0 にする（TAA は掛け続ける。ジッタが原因のちらつきかを切り分ける）。
            // アップスケールするときだけ列を長くする（出力の 1 画素に落ちるサンプルが、面積の比だけ減るため）。
            const uint32_t jitter_sequence_length =
                view.IsUpscaling()
                    ? GetUpscaleJitterSequenceLength(view.width, view.height, view.output_width, view.output_height)
                    : JITTER_SEQUENCE_LENGTH;
            frame.jitter = GetPostTaaDebugSettings().freeze_jitter
                               ? Float2{0.0f, 0.0f}
                               : GetHaltonJitter(view.temporal_history->frame_index, jitter_sequence_length);
            this->active_post->upscale_jitter = frame.jitter;
            frame.jittered_view_projection =
                Multiply(view.camera->GetViewMatrix(),
                         ApplyJitter(view.camera->GetProjectionMatrix(aspect), frame.jitter, view.width, view.height));
        }
        else if (view.temporal_history != nullptr && keep_ssr_history && !view.skip_exposure_and_post &&
                 Report(EnsureTemporalHistory(*this->active_post->device, this->heap, this->frames,
                                              *view.temporal_history, view.width, view.height),
                        "SSR の履歴を作れない"))
        {
            // TAA でなくても、SSR が前のフレームの色を拾えるように、履歴を Render の SSR History Copy で書く。
            if (!view.previous_camera)
            {
                view.temporal_history->valid = false;
            }
        }
        else if (view.temporal_history != nullptr)
        {
            // TAA なしで描いたフレームの間に、履歴は古くなる。None から TAA に戻したフレームで使わない。
            view.temporal_history->valid = false;
        }
        frame.camera_position = view.camera->position;
        frame.sampler_index = Rhi::LINEAR_WRAP_SAMPLER_INDEX;
        // 0 なら、シェーダはプリエクスポージャを掛けない（Exposure.hlsli の GetPreExposure）。
        frame.exposure_buffer_index =
            view.skip_exposure_and_post ? 0u : this->active_post->exposure_state->GetSrvIndex();
        frame.screen = {static_cast<float>(view.width), static_cast<float>(view.height),
                        1.0f / static_cast<float>(view.width), 1.0f / static_cast<float>(view.height)};
        // 最初の Directional の光だけを使う。光が無いときは、光なし（色 0）。MToon にも同じ光を渡す。
        MToonLight toon_light = {};
        toon_light.direction = {0.0f, 1.0f, 0.0f};
        for (const RenderLight& light : scene.lights)
        {
            if (light.type == RenderLightType::Directional)
            {
                toon_light = ToonLightInput::Make(light, light.to_light, 1.0f, 1.0f);
                frame.to_light = light.to_light;
                const Float3 transmittance = SunTransmittance(scene); // 地平線の下では 0
                frame.light_radiance = {light.color.x * light.intensity * transmittance.x,
                                        light.color.y * light.intensity * transmittance.y,
                                        light.color.z * light.intensity * transmittance.z};
                break;
            }
        }
        std::memcpy(ring.base, &frame, sizeof(frame));
        d.frame_offset = ring.base_offset;
        d.atmosphere_params = ComputeAtmosphereParams(scene);
        {
            // 太陽が動いたか（空のキューブの更新の契機）。一様な環境のときは、その放射輝度。
            const Float3 radiance = scene.uniform_environment ? *scene.uniform_environment
                                    : scene.sun               ? Float3{scene.sun->color.x * scene.sun->intensity,
                                                                       scene.sun->color.y * scene.sun->intensity,
                                                                       scene.sun->color.z * scene.sun->intensity}
                                                              : Float3{0, 0, 0};
            d.sun_moved = d.sun_state.Update(scene.sun ? scene.sun->to_light : Float3{0, 1, 0}, radiance,
                                             scene.uniform_environment.has_value(), scene.sun.has_value());
        }
        d.environment_intensity = scene.environment_intensity;
        d.reflection_intensity = scene.reflection_intensity;

        d.reflection_probe_data.assign(
            scene.reflection_probes.begin(),
            scene.reflection_probes.begin() +
                static_cast<std::ptrdiff_t>(std::min<size_t>(scene.reflection_probes.size(), MAX_REFLECTION_PROBES)));
        d.reflection_probes->Update(d.reflection_probe_data);
        return toon_light;
    }

    std::span<PunctualLightGpu> DeferredRenderer::WriteClusterConstants(const RenderScene& scene,
                                                                        const RenderView& view)
    {
        DeferredPassData& d = this->data;
        // Point と Spot（クラスタードライト）。ClusterConstants のあとに、PunctualLightGpu の並びを書く。
        uint32_t punctual_total = 0;
        for (const RenderLight& light : scene.lights)
        {
            if (light.type != RenderLightType::Directional)
            {
                ++punctual_total;
            }
        }
        punctual_total = std::min(punctual_total, MAX_PUNCTUAL_LIGHTS);
        const uint64_t cluster_size = sizeof(ClusterConstants) + uint64_t{punctual_total} * sizeof(PunctualLightGpu);
        const auto cluster_allocation = this->frames.GetUploadRing().Allocate(cluster_size);
        Check(cluster_allocation.has_value(), "クラスタの定数とライトをリングから取れない");
        Check(cluster_allocation->offset + cluster_size <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        std::byte* const cluster_base = cluster_allocation->data.data();
        auto* const lights_out = reinterpret_cast<PunctualLightGpu*>(cluster_base + sizeof(ClusterConstants));
        d.punctual_light_count = PackPunctualLights(scene, std::span<PunctualLightGpu>(lights_out, punctual_total));
        ClusterConstants cluster = {};
        cluster.view = view.camera->GetViewMatrix();
        cluster.tan_half_fov_y = std::tan(view.camera->fov_y * 0.5f);
        cluster.aspect = static_cast<float>(view.width) / static_cast<float>(view.height);
        cluster.near_plane = view.camera->near_plane;
        cluster.far_plane = view.camera->far_plane;
        cluster.light_count = d.punctual_light_count;
        cluster.screen_width = view.width;
        cluster.screen_height = view.height;
        std::memcpy(cluster_base, &cluster, sizeof(cluster));
        d.cluster_constants_offset = static_cast<uint32_t>(cluster_allocation->offset);
        d.punctual_lights_offset = d.cluster_constants_offset + static_cast<uint32_t>(sizeof(ClusterConstants));
        return std::span<PunctualLightGpu>(lights_out, punctual_total);
    }

    void DeferredRenderer::PrepareShadows(const RenderScene& scene, const RenderView& view, float aspect,
                                          std::span<PunctualLightGpu> punctual_lights)
    {
        DeferredPassData& d = this->data;
        ShadowConstants constants = {};
        constants.cascade_srv = d.cascade_shadow_map->GetSrvIndex();
        constants.atlas_srv = d.atlas_shadow_map->GetSrvIndex();
        constants.comparison_sampler = Rhi::SHADOW_COMPARISON_SAMPLER_INDEX;
        constants.atlas_inverse_size = 1.0f / static_cast<float>(SHADOW_ATLAS_SIZE);
        constants.directional_filter = static_cast<uint32_t>(d.shadow_settings.directional_filter);
        constants.directional_pcf_radius = d.shadow_settings.directional_pcf_radius;
        constants.pcss_tan_angular_diameter =
            std::tan(d.shadow_settings.pcss_angular_diameter_degrees * (std::numbers::pi_v<float> / 180.0f));

        // Directional: フレームの定数と同じ、最初の Directional の光。
        for (const RenderLight& light : scene.lights)
        {
            if (light.type != RenderLightType::Directional)
            {
                continue;
            }
            const Float3 transmittance = SunTransmittance(scene);
            // 透過率が 0 のライト（地平線の下の太陽）は影を描かない
            if (light.cast_shadows && (transmittance.x > 0.0f || transmittance.y > 0.0f || transmittance.z > 0.0f))
            {
                const CascadedShadowSetup setup =
                    ComputeCascadedShadowSetup(*view.camera, aspect, light.to_light, d.shadow_settings);
                d.shadow_cascade_count = setup.cascade_count;
                constants.cascade_count = setup.cascade_count;
                for (uint32_t index = 0; index < setup.cascade_count; ++index)
                {
                    constants.cascade_view_projection[index] = setup.cascades[index].view_projection;
                    constants.cascade_far[index] = setup.splits[index + 1];
                    constants.cascade_texel_size[index] = setup.cascades[index].texel_size;
                }
                const Matrix4x4 camera_view = view.camera->GetViewMatrix();
                constants.camera_forward_depth = {camera_view.m[0][2], camera_view.m[1][2], camera_view.m[2][2],
                                                  camera_view.m[3][2]};
                d.directional_bias = {light.depth_bias, light.normal_bias};
                for (uint32_t index = 0; index < MAX_SHADOW_CASCADES; ++index)
                {
                    d.cascade_texel_size[index] = constants.cascade_texel_size[index];
                }
            }
            break;
        }

        // Point と Spot: PackPunctualLights と同じ順で、影を持つものをアトラスに割り当てる。
        d.shadow_inputs.clear();
        d.punctual_biases.clear();
        uint32_t packed = 0;
        for (const RenderLight& light : scene.lights)
        {
            if (light.type == RenderLightType::Directional)
            {
                continue;
            }
            if (packed >= punctual_lights.size())
            {
                break;
            }
            d.punctual_biases.push_back({light.depth_bias, light.normal_bias, light.position});
            if (light.cast_shadows)
            {
                ShadowAtlasLightInput input;
                input.light_index = packed;
                input.is_point = light.type == RenderLightType::Point;
                input.position = light.position;
                input.spot_direction = {-light.to_light.x, -light.to_light.y, -light.to_light.z};
                input.spot_angle = light.spot_angle;
                input.range = light.range;
                d.shadow_inputs.push_back(input);
            }
            ++packed;
        }
        AllocateShadowAtlas(d.shadow_inputs, view.camera->position, d.shadow_settings, d.shadow_atlas);

        const uint64_t size = sizeof(ShadowConstants) + d.shadow_atlas.tiles.size() * sizeof(ShadowTileGpu);
        const auto allocation = this->frames.GetUploadRing().Allocate(size);
        Check(allocation.has_value(), "影の定数をリングから取れない");
        Check(allocation->offset + size <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        std::byte* const base = allocation->data.data();
        std::memcpy(base, &constants, sizeof(constants));
        const float inverse_size = 1.0f / static_cast<float>(SHADOW_ATLAS_SIZE);
        for (size_t index = 0; index < d.shadow_atlas.tiles.size(); ++index)
        {
            const ShadowAtlasTile& tile = d.shadow_atlas.tiles[index];
            ShadowTileGpu gpu = {};
            gpu.view_projection = tile.view_projection;
            gpu.uv_offset = {static_cast<float>(tile.x) * inverse_size, static_cast<float>(tile.y) * inverse_size};
            gpu.uv_size = static_cast<float>(tile.size) * inverse_size;
            gpu.texel_size_at_unit_distance = tile.texel_size_at_unit_distance;
            std::memcpy(base + sizeof(ShadowConstants) + index * sizeof(ShadowTileGpu), &gpu, sizeof(gpu));
        }
        for (const ShadowAtlasLight& light : d.shadow_atlas.lights)
        {
            punctual_lights[light.light_index].shadow_index = light.first_tile;
        }
        d.shadow_offset = static_cast<uint32_t>(allocation->offset);
    }
}
