#include "pch.h"

#include "RenderPipeline/PathTracer/PathTracer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderPipeline/LitMaterial.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/PathTracer/PathTracerPass.h"
#include "RenderPipeline/PunctualLights.h"
#include "RenderPipeline/RaytracingScene.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        constexpr float DEGREES_TO_RADIANS = 3.14159265358979f / 180.0f;

        // PathTracer.hlsl の MaterialRow と同じ並び。TLAS の行（RaytracingScene::GetRowSources）ごとに 1 つ。
        // shortcut: MetallicGloss、Occlusion
        // のテクスチャとアルファの切り抜きは読まない、正解の絵で要るようになったら足す
        struct MaterialRow
        {
            float base_color[4];
            float emission[3];
            float metallic;
            float smoothness;
            uint32_t base_texture;
            uint32_t emission_texture;
            uint32_t padding;
        };
        static_assert(sizeof(MaterialRow) == 48);

        // PathTracer.hlsl の LightRow と同じ並び。
        struct LightRow
        {
            float position[3];
            uint32_t type;
            // Directional は光源へ向かう向き、Spot は光の進む向き（軸）。
            float direction[3];
            float range;
            // 色 x 光度（cd）か、色 x 照度（lux）。
            float radiance[3];
            float spot_scale;
            float spot_offset;
            float padding[3];
        };
        static_assert(sizeof(LightRow) == 64);

        // PathTracer.hlsl の SceneData と同じ並び。
        struct SceneData
        {
            float camera_position[3];
            float padding0;
            // 画面の右端までの向き（tan(fov/2) x アスペクト比 を掛けてある）。
            float right[3];
            float padding1;
            // 画面の上端までの向き（tan(fov/2) を掛けてある）。
            float up[3];
            float padding2;
            float forward[3];
            float padding3;
            float background[3];
            float padding4;
            float probe_position[3];
            uint32_t has_probe;
            float probe_normal[3];
            float padding5;
        };
        static_assert(sizeof(SceneData) == 112);

        void Store(float* target, const Float3& value)
        {
            target[0] = value.x;
            target[1] = value.y;
            target[2] = value.z;
        }

        LitMaterialGpu ResolveMaterial(const RaytracingRowSource& source, const RenderScene& scene,
                                       std::span<const GpuModel> models, MaterialCache& materials, uint32_t white)
        {
            // 決め方は DeferredRenderer と同じ（.mat の参照、別のモデルのマテリアル、メッシュのマテリアルの順）。
            LitMaterialGpu fallback;
            fallback.base_texture = white;
            fallback.emission_texture = white;
            if (source.item >= scene.meshes.size())
            {
                return fallback;
            }
            const RenderMeshItem& item = scene.meshes[source.item];
            const RenderMaterialRef* reference = source.primitive < item.material_count
                                                     ? &scene.materials[item.material_first + source.primitive]
                                                     : nullptr;
            if (reference != nullptr && reference->asset.guid != Guid{})
            {
                const LitMaterialGpu* found = materials.Find(reference->asset);
                return found != nullptr ? *found : fallback;
            }
            if (item.model >= models.size())
            {
                return fallback;
            }
            const GpuModel* material_model = &models[item.model];
            const GpuMaterial* material = nullptr;
            if (item.mesh < material_model->meshes.size() &&
                source.primitive < material_model->meshes[item.mesh].primitives.size())
            {
                const uint32_t index = material_model->meshes[item.mesh].primitives[source.primitive].material;
                if (index < material_model->materials.size())
                {
                    material = &material_model->materials[index];
                }
            }
            if (reference != nullptr && reference->model != NO_MODEL && reference->model < models.size() &&
                reference->material < models[reference->model].materials.size())
            {
                material_model = &models[reference->model];
                material = &material_model->materials[reference->material];
            }
            return material != nullptr ? MakeLitMaterial(*material, *material_model, white) : fallback;
        }

        LightRow MakeLightRow(const RenderLight& light)
        {
            LightRow row = {};
            Store(row.position, light.position);
            row.type = static_cast<uint32_t>(light.type);
            row.range = light.range;
            row.spot_scale = 0.0f;
            row.spot_offset = 1.0f;
            float intensity = light.intensity;
            if (light.type == RenderLightType::Directional)
            {
                Store(row.direction, light.to_light);
            }
            else
            {
                intensity = LumensToCandela(light.intensity);
                Store(row.direction, {-light.to_light.x, -light.to_light.y, -light.to_light.z});
            }
            if (light.type == RenderLightType::Spot)
            {
                // PunctualLights.cpp と同じ式。
                const float outer = std::clamp(light.spot_angle, 1.0f, 179.0f);
                const float inner = std::clamp(light.inner_spot_angle, 0.0f, outer);
                const float cos_outer = std::cos(outer * 0.5f * DEGREES_TO_RADIANS);
                const float cos_inner = std::cos(inner * 0.5f * DEGREES_TO_RADIANS);
                row.spot_scale = 1.0f / std::max(cos_inner - cos_outer, 1e-4f);
                row.spot_offset = -cos_outer * row.spot_scale;
            }
            Store(row.radiance, {light.color.x * intensity, light.color.y * intensity, light.color.z * intensity});
            return row;
        }

        template <typename T> void Append(std::vector<std::byte>& bytes, const T& value)
        {
            const auto* begin = reinterpret_cast<const std::byte*>(&value);
            bytes.insert(bytes.end(), begin, begin + sizeof(T));
        }

        Result<std::unique_ptr<Rhi::Buffer>> CreateTable(Rhi::Device& device, Rhi::DescriptorHeap& heap, uint32_t count,
                                                         uint32_t stride)
        {
            auto buffer = Rhi::Buffer::Create(device, {.size_bytes = static_cast<uint64_t>(count) * stride,
                                                       .heap = Rhi::BufferHeap::Upload,
                                                       .stride = stride});
            if (!buffer)
            {
                return std::unexpected(buffer.error());
            }
            if (const auto view = (*buffer)->CreateSrv(heap); !view)
            {
                return std::unexpected(view.error());
            }
            return buffer;
        }
    }

    PathTracer::~PathTracer() = default;

    Result<std::unique_ptr<PathTracer>> PathTracer::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                           const Rhi::RootSignature& root,
                                                           Rhi::ShaderCompiler& compiler,
                                                           const std::filesystem::path& shader_path, uint32_t width,
                                                           uint32_t height, uint32_t max_rows, uint32_t max_lights)
    {
        if (width == 0 || height == 0 || max_rows == 0 || max_lights == 0)
        {
            return std::unexpected(E_INVALIDARG);
        }
        std::unique_ptr<PathTracer> self(new PathTracer());
        self->heap = &heap;
        self->width = width;
        self->height = height;
        self->max_rows = max_rows;
        self->max_lights = max_lights;

        auto pass = PathTracerPass::Create(device, root, compiler, shader_path);
        if (!pass)
        {
            return std::unexpected(pass.error());
        }
        self->pass = std::move(*pass);

        // Texture には UAV が無いので、蓄積は float4 の StructuredBuffer にする。
        auto accumulation =
            Rhi::Buffer::Create(device, {.size_bytes = static_cast<uint64_t>(width) * height * 4 * sizeof(float),
                                         .heap = Rhi::BufferHeap::Default,
                                         .stride = 4 * sizeof(float),
                                         .allow_unordered_access = true});
        if (!accumulation)
        {
            return std::unexpected(accumulation.error());
        }
        if (const auto view = (*accumulation)->CreateUav(heap); !view)
        {
            return std::unexpected(view.error());
        }
        self->accumulation = std::move(*accumulation);

        auto material_table = CreateTable(device, heap, max_rows, sizeof(MaterialRow));
        auto light_table = CreateTable(device, heap, max_lights, sizeof(LightRow));
        auto scene_buffer = CreateTable(device, heap, 1, sizeof(SceneData));
        if (!material_table || !light_table || !scene_buffer)
        {
            return std::unexpected(E_FAIL);
        }
        self->material_table = std::move(*material_table);
        self->light_table = std::move(*light_table);
        self->scene_buffer = std::move(*scene_buffer);
        return self;
    }

    Result<void> PathTracer::Render(Rhi::CommandList& commands, const RenderScene& scene,
                                    const PathTracerEnvironment& environment, RaytracingScene& raytracing,
                                    uint32_t slot, std::span<const GpuModel> models, MaterialCache& materials,
                                    const PathTracerSettings& settings)
    {
        const std::span<const RaytracingRowSource> sources = raytracing.GetRowSources();
        if (sources.size() > this->max_rows || environment.lights.size() > this->max_lights)
        {
            return std::unexpected(E_INVALIDARG);
        }

        // 表を CPU で組む。前のフレームと 1 バイトでも違えば、蓄積をやり直す
        // （RenderScene に版の番号が無いので、送る内容そのものを比べる）。
        const uint32_t white = materials.GetWhiteTextureIndex();
        std::vector<MaterialRow> material_rows;
        material_rows.reserve(sources.size());
        for (const RaytracingRowSource& source : sources)
        {
            const LitMaterialGpu material = ResolveMaterial(source, scene, models, materials, white);
            MaterialRow row = {};
            row.base_color[0] = material.base_color.x;
            row.base_color[1] = material.base_color.y;
            row.base_color[2] = material.base_color.z;
            row.base_color[3] = material.base_color.w;
            row.emission[0] = material.emission_color.x;
            row.emission[1] = material.emission_color.y;
            row.emission[2] = material.emission_color.z;
            row.metallic = material.metallic;
            row.smoothness = material.smoothness;
            row.base_texture = material.base_texture;
            row.emission_texture = material.emission_texture;
            material_rows.push_back(row);
        }
        std::vector<LightRow> light_rows;
        light_rows.reserve(environment.lights.size());
        for (const RenderLight& light : environment.lights)
        {
            light_rows.push_back(MakeLightRow(light));
        }

        SceneData data = {};
        if (scene.camera)
        {
            const Camera& camera = scene.camera->camera;
            const Matrix4x4 rotation = MakeRotation(camera.rotation);
            const float tan_half = std::tan(camera.fov_y * 0.5f);
            const float aspect = static_cast<float>(this->width) / static_cast<float>(this->height);
            const Float3 right = TransformPoint({tan_half * aspect, 0, 0}, rotation);
            const Float3 up = TransformPoint({0, tan_half, 0}, rotation);
            const Float3 forward = TransformPoint({0, 0, 1}, rotation);
            Store(data.camera_position, camera.position);
            Store(data.right, right);
            Store(data.up, up);
            Store(data.forward, forward);
        }
        Store(data.background, environment.background_radiance);
        if (settings.probe)
        {
            Store(data.probe_position, settings.probe->position);
            Store(data.probe_normal, settings.probe->normal);
            data.has_probe = 1;
        }

        std::vector<std::byte> next;
        next.reserve(material_rows.size() * sizeof(MaterialRow) + light_rows.size() * sizeof(LightRow) +
                     sizeof(SceneData) + 5 * sizeof(uint32_t));
        for (const MaterialRow& row : material_rows)
        {
            Append(next, row);
        }
        for (const LightRow& row : light_rows)
        {
            Append(next, row);
        }
        Append(next, data);
        Append(next, static_cast<uint32_t>(settings.mode));
        Append(next, settings.seed);
        Append(next, settings.max_bounces);
        Append(next, static_cast<uint32_t>(sources.size()));
        Append(next, static_cast<uint32_t>(raytracing.GetInstanceTableSrvIndex(slot)));

        this->target_spp = settings.spp;
        const bool reset = this->sample_count == 0 || next != this->state;
        if (reset)
        {
            // shortcut: 表のバッファは 1 組だけ。前のフレームがまだ GPU で動いていると新しい表を読むが、
            // その結果は reset で捨てるので絵には残らない。カメラを動かしながら見る用途が出たらフレームごとに分ける
            this->sample_count = 0;
            if (!material_rows.empty())
            {
                std::memcpy(this->material_table->Map().data(), material_rows.data(),
                            material_rows.size() * sizeof(MaterialRow));
            }
            if (!light_rows.empty())
            {
                std::memcpy(this->light_table->Map().data(), light_rows.data(), light_rows.size() * sizeof(LightRow));
            }
            std::memcpy(this->scene_buffer->Map().data(), &data, sizeof(data));
            this->state = std::move(next);
        }
        if (this->sample_count >= settings.spp)
        {
            return {};
        }

        const uint32_t count = std::min(std::max(settings.spp_per_frame, 1u), settings.spp - this->sample_count);
        const PathTracerPassConstants constants = {
            .output_uav = static_cast<uint32_t>(this->accumulation->GetUavIndex()),
            .tlas = static_cast<uint32_t>(raytracing.GetTlas().GetSrvIndex()),
            .instance_table = static_cast<uint32_t>(raytracing.GetInstanceTableSrvIndex(slot)),
            .material_table = static_cast<uint32_t>(this->material_table->GetSrvIndex()),
            .light_table = static_cast<uint32_t>(this->light_table->GetSrvIndex()),
            .light_count = static_cast<uint32_t>(light_rows.size()),
            .scene_buffer = static_cast<uint32_t>(this->scene_buffer->GetSrvIndex()),
            .width = this->width,
            .height = this->height,
            .sample_base = this->sample_count,
            .sample_count = count,
            .seed = settings.seed,
            .mode = static_cast<uint32_t>(settings.mode),
            .max_bounces = settings.max_bounces,
            .sampler = Rhi::LINEAR_WRAP_SAMPLER_INDEX,
            .reset = reset ? 1u : 0u,
        };
        this->pass->Record(commands, *this->heap, constants);
        commands.UavBarrier(*this->accumulation);
        this->sample_count += count;
        return {};
    }
}
