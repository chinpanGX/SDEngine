#include "pch.h"

#include "RenderPipeline/ModelUploader.h"

#include <cstring>
#include <optional>
#include <unordered_map>

#include "Asset/TextureImporter.h"
#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // シェーダ（EditorMesh.hlsl）が、頂点を 32 バイトの並びで読む。
        static_assert(sizeof(Asset::Vertex) == 32);

        Asset::TextureImage MakeWhiteImage()
        {
            Asset::TextureImage image;
            image.format = Asset::TextureFormat::Rgba8Unorm;
            image.width = 1;
            image.height = 1;
            image.mips.push_back({.width = 1, .height = 1, .pixels = {255, 255, 255, 255}});
            return image;
        }
    }

    ModelUploader::ModelUploader(Rhi::Device& device_, Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_,
                                 TextureUploader& textures_)
        : device(device_), heap(heap_), frames(frames_), texture_uploader(textures_)
    {
    }

    ModelUploader::~ModelUploader() = default;

    Result<std::unique_ptr<Rhi::Buffer>> ModelUploader::CreateBuffer(const void* data, uint64_t size_bytes)
    {
        auto created = Rhi::Buffer::Create(this->device, {.size_bytes = size_bytes, .heap = Rhi::BufferHeap::Default});
        if (!created)
        {
            return std::unexpected(created.error());
        }
        std::unique_ptr<Rhi::Buffer> buffer = std::move(*created);

        Rhi::CommandList& commands = this->frames.GetCommandList();
        Rhi::UploadRingBuffer& ring = this->frames.GetUploadRing();
        // 送り元の用意と SRV の作成は、コピーを記録する前に済ませる（途中で失敗しても、コマンドリストに何も残さず、
        // SRV の番号も漏らさないため）。リングは、このフレームの予算（リングの 1/4）の範囲だけ使う。
        const uint64_t fence_value = this->frames.GetFrameFenceValue();
        if (fence_value != this->ring_budget_fence_value)
        {
            this->ring_budget_fence_value = fence_value;
            this->ring_bytes_in_frame = 0;
        }
        const uint64_t ring_budget = ring.GetSize() / 4;
        const bool use_ring = this->ring_bytes_in_frame + size_bytes <= ring_budget;
        std::optional<Rhi::UploadAllocation> allocation;
        std::unique_ptr<Rhi::Buffer> source;
        if (use_ring)
        {
            auto allocated = ring.Allocate(size_bytes);
            if (!allocated)
            {
                return std::unexpected(allocated.error());
            }
            allocation = *allocated;
            std::memcpy(allocation->data.data(), data, static_cast<size_t>(size_bytes));
        }
        else
        {
            auto upload =
                Rhi::Buffer::Create(this->device, {.size_bytes = size_bytes, .heap = Rhi::BufferHeap::Upload});
            if (!upload)
            {
                return std::unexpected(upload.error());
            }
            source = std::move(*upload);
            std::memcpy(source->Map().data(), data, static_cast<size_t>(size_bytes));
        }
        if (const auto srv = buffer->CreateSrv(this->heap); !srv)
        {
            return std::unexpected(srv.error());
        }

        if (use_ring)
        {
            this->ring_bytes_in_frame += size_bytes;
            commands.CopyUploadToDefaultBuffer(ring, *allocation, *buffer, size_bytes);
            ++this->ring_upload_count;
        }
        else
        {
            commands.CopyBufferToDefaultBuffer(*source, 0, *buffer, size_bytes);
            this->temporary_sources.push_back({.buffer = std::move(source), .fence_value = fence_value});
            ++this->temporary_upload_count;
        }
        return buffer;
    }

    Result<GpuModel> ModelUploader::Upload(const Asset::ModelData& source,
                                           std::span<const Asset::MToonMaterialDesc> mtoon)
    {
        GpuModel model;
        const auto fail = [this, &model](HRESULT error) -> Result<GpuModel> {
            this->Release(std::move(model));
            return std::unexpected(error);
        };

        // テクスチャ: 0 番は白。同じパスは 1 回だけ読む。
        {
            auto white = this->texture_uploader.Upload(MakeWhiteImage());
            if (!white)
            {
                return fail(white.error());
            }
            model.textures.push_back(std::move(*white));
        }
        std::unordered_map<std::string, uint32_t> texture_slots;
        for (const Asset::MaterialData& material : source.materials)
        {
            GpuMaterial gpu_material;
            gpu_material.base_color_factor = material.base_color_factor;
            gpu_material.double_sided = material.double_sided;
            // 埋め込みのテクスチャは ModelData::textures の番号で指す。外部のファイルは、パスで指してもよい。
            const Asset::TextureRef* embedded = nullptr;
            if (material.base_color_texture >= 0 &&
                static_cast<size_t>(material.base_color_texture) < source.textures.size())
            {
                const Asset::TextureRef& reference = source.textures[static_cast<size_t>(material.base_color_texture)];
                if (reference.kind == Asset::TextureRef::Kind::Embedded)
                {
                    embedded = &reference;
                }
            }
            const std::string& texture_path = material.base_color_texture_path;
            if (embedded != nullptr || !texture_path.empty())
            {
                const std::string slot_key =
                    embedded != nullptr ? std::format("#embedded:{}", material.base_color_texture) : texture_path;
                const auto found = texture_slots.find(slot_key);
                if (found != texture_slots.end())
                {
                    gpu_material.texture = found->second;
                }
                else
                {
                    auto image = embedded != nullptr
                                     ? Asset::ImportTextureFromMemory(embedded->data, Asset::ColorSpace::Srgb)
                                     : Asset::ImportTexture(texture_path, Asset::ColorSpace::Srgb);
                    if (!image)
                    {
                        LogError(std::format("テクスチャを読めない（0x{:08X}）: {}",
                                             static_cast<uint32_t>(image.error()), slot_key));
                        return fail(image.error());
                    }
                    auto uploaded = this->texture_uploader.Upload(*image, UploadMethod::Temporary);
                    if (!uploaded)
                    {
                        return fail(uploaded.error());
                    }
                    gpu_material.texture = static_cast<uint32_t>(model.textures.size());
                    texture_slots.emplace(slot_key, gpu_material.texture);
                    model.textures.push_back(std::move(*uploaded));
                }
            }
            model.materials.push_back(gpu_material);
        }
        const uint32_t default_material = static_cast<uint32_t>(model.materials.size());
        model.materials.push_back(GpuMaterial{});

        // MToon: マテリアルが使う埋め込みのテクスチャを載せ、ModelData::textures の番号から bindless の番号への表を作る
        // （FR-TOON-02）。Shading Shift だけ線形で読み、ほかは sRGB。
        if (!mtoon.empty())
        {
            const uint32_t white_index = model.textures[0].GetSrvIndex();
            std::vector<uint32_t> table_srgb(source.textures.size(), white_index);
            std::vector<uint32_t> table_linear(source.textures.size(), white_index);
            std::vector<bool> loaded_srgb(source.textures.size(), false);
            std::vector<bool> loaded_linear(source.textures.size(), false);
            HRESULT load_error = S_OK;
            const auto load = [&](const Asset::MToonTextureRef& reference, bool linear) {
                if (load_error != S_OK || !reference.IsSet() ||
                    static_cast<size_t>(reference.texture) >= source.textures.size())
                {
                    return;
                }
                const size_t index = static_cast<size_t>(reference.texture);
                std::vector<bool>& loaded = linear ? loaded_linear : loaded_srgb;
                const Asset::TextureRef& texture = source.textures[index];
                if (loaded[index] || texture.kind != Asset::TextureRef::Kind::Embedded)
                {
                    return;
                }
                auto image = Asset::ImportTextureFromMemory(texture.data, linear ? Asset::ColorSpace::Linear
                                                                                 : Asset::ColorSpace::Srgb);
                if (!image)
                {
                    LogError(std::format("MToon のテクスチャを読めない（0x{:08X}）: #{}",
                                         static_cast<uint32_t>(image.error()), index));
                    load_error = image.error();
                    return;
                }
                auto uploaded = this->texture_uploader.Upload(*image, UploadMethod::Temporary);
                if (!uploaded)
                {
                    load_error = uploaded.error();
                    return;
                }
                (linear ? table_linear : table_srgb)[index] = uploaded->GetSrvIndex();
                loaded[index] = true;
                model.textures.push_back(std::move(*uploaded));
            };
            for (const Asset::MToonMaterialDesc& desc : mtoon)
            {
                load(desc.base_color_texture, false);
                load(desc.shade_multiply_texture, false);
                load(desc.shading_shift_texture, true);
                load(desc.emissive_texture, false);
                load(desc.matcap_texture, false);
                load(desc.rim_multiply_texture, false);
                load(desc.normal_texture, true);
            }
            if (load_error != S_OK)
            {
                return fail(load_error);
            }
            for (const Asset::MToonMaterialDesc& desc : mtoon)
            {
                MToonMaterialGpu gpu = MakeMToonMaterial(desc, table_srgb, white_index);
                if (desc.shading_shift_texture.IsSet() &&
                    static_cast<size_t>(desc.shading_shift_texture.texture) < table_linear.size())
                {
                    gpu.shading_shift_texture.index =
                        table_linear[static_cast<size_t>(desc.shading_shift_texture.texture)];
                }
                if (desc.normal_texture.IsSet() &&
                    static_cast<size_t>(desc.normal_texture.texture) < table_linear.size())
                {
                    gpu.normal_texture.index = table_linear[static_cast<size_t>(desc.normal_texture.texture)];
                }
                // MatCap のテクスチャが無いときは、MatCap を足さない（係数だけの白を足さない）。
                if (!desc.matcap_texture.IsSet())
                {
                    gpu.matcap = {0, 0, 0};
                }
                model.mtoon_materials.push_back(gpu);
            }
        }

        // メッシュ。
        model.meshes.resize(source.meshes.size());
        for (size_t mesh = 0; mesh < source.meshes.size(); ++mesh)
        {
            for (const Asset::MeshPrimitive& primitive : source.meshes[mesh].primitives)
            {
                if (primitive.vertices.empty() || primitive.indices.empty())
                {
                    continue;
                }
                GpuPrimitive gpu_primitive;
                gpu_primitive.index_count = static_cast<uint32_t>(primitive.indices.size());
                gpu_primitive.material =
                    primitive.material < source.materials.size() ? primitive.material : default_material;
                auto vertices =
                    this->CreateBuffer(primitive.vertices.data(), primitive.vertices.size() * sizeof(Asset::Vertex));
                if (!vertices)
                {
                    return fail(vertices.error());
                }
                gpu_primitive.vertices = std::move(*vertices);
                auto indices =
                    this->CreateBuffer(primitive.indices.data(), primitive.indices.size() * sizeof(uint32_t));
                if (!indices)
                {
                    this->ReleaseBuffer(std::move(gpu_primitive.vertices));
                    return fail(indices.error());
                }
                gpu_primitive.indices = std::move(*indices);
                gpu_primitive.vertex_count = static_cast<uint32_t>(primitive.vertices.size());
                if (primitive.skin_vertices.size() == primitive.vertices.size())
                {
                    auto skin = this->CreateBuffer(primitive.skin_vertices.data(),
                                                   primitive.skin_vertices.size() * sizeof(Asset::SkinVertex));
                    if (!skin)
                    {
                        this->ReleaseBuffer(std::move(gpu_primitive.vertices));
                        this->ReleaseBuffer(std::move(gpu_primitive.indices));
                        return fail(skin.error());
                    }
                    gpu_primitive.skin = std::move(*skin);
                }
                model.meshes[mesh].primitives.push_back(std::move(gpu_primitive));
            }
        }

        // メッシュを指すノードごとの描画。
        const std::vector<Matrix4x4> world = source.ComputeWorldMatrices();
        for (size_t node = 0; node < source.nodes.size(); ++node)
        {
            const int32_t mesh = source.nodes[node].mesh;
            if (mesh >= 0 && static_cast<size_t>(mesh) < model.meshes.size())
            {
                model.draws.push_back({.world = world[node], .mesh = static_cast<uint32_t>(mesh)});
            }
        }
        model.bounds = source.ComputeBounds();
        return model;
    }

    void ModelUploader::ReleaseBuffer(std::unique_ptr<Rhi::Buffer> buffer)
    {
        if (buffer == nullptr)
        {
            return;
        }
        const Rhi::DescriptorIndex index = buffer->GetSrvIndex();
        this->pending_buffers.push_back(
            {.buffer = std::move(buffer), .srv_index = index, .fence_value = this->frames.GetFrameFenceValue()});
    }

    void ModelUploader::Release(GpuModel&& model)
    {
        GpuModel owned = std::move(model);
        for (GpuMesh& mesh : owned.meshes)
        {
            for (GpuPrimitive& primitive : mesh.primitives)
            {
                this->ReleaseBuffer(std::move(primitive.vertices));
                this->ReleaseBuffer(std::move(primitive.indices));
                this->ReleaseBuffer(std::move(primitive.skin));
            }
        }
        for (GpuTexture& texture : owned.textures)
        {
            this->texture_uploader.Release(std::move(texture));
        }
    }

    void ModelUploader::Collect()
    {
        const uint64_t completed = this->frames.GetCompletedFenceValue();
        std::erase_if(this->temporary_sources,
                      [completed](const TemporarySource& entry) { return entry.fence_value <= completed; });
        std::erase_if(this->pending_buffers, [this, completed](PendingBuffer& entry) {
            if (entry.fence_value > completed)
            {
                return false;
            }
            this->heap.FreeResourceIndex(entry.srv_index, entry.fence_value);
            return true;
        });
        this->heap.ReclaimResourceIndices(completed);
    }

    uint32_t ModelUploader::GetPendingReleaseCount() const noexcept
    {
        return static_cast<uint32_t>(this->pending_buffers.size());
    }

    uint32_t ModelUploader::GetTemporaryBufferCount() const noexcept
    {
        return static_cast<uint32_t>(this->temporary_sources.size());
    }

    uint32_t ModelUploader::GetRingUploadCount() const noexcept
    {
        return this->ring_upload_count;
    }

    uint32_t ModelUploader::GetTemporaryUploadCount() const noexcept
    {
        return this->temporary_upload_count;
    }
}
