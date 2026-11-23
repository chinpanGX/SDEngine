#include "pch.h"

#include "RenderPipeline/RaytracingScene.h"

#include <cstring>

#include "Core/Assert.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "Shaders/Raytracing/RaytracingInstance.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // Asset::Vertex の大きさ。
        constexpr uint32_t VERTEX_STRIDE = sizeof(Asset::Vertex);
    }

    Result<std::unique_ptr<RaytracingScene>> RaytracingScene::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                     uint32_t slot_count, uint32_t max_instances)
    {
        std::unique_ptr<RaytracingScene> self(new RaytracingScene());
        self->device = &device;
        self->max_instances = max_instances;
        auto tlas = Rhi::TopLevelAS::Create(device, max_instances, slot_count);
        if (!tlas)
        {
            return std::unexpected(tlas.error());
        }
        self->tlas = std::move(*tlas);
        if (const auto srv = self->tlas->CreateSrv(heap); !srv)
        {
            return std::unexpected(srv.error());
        }
        for (uint32_t slot = 0; slot < slot_count; ++slot)
        {
            Rhi::BufferDesc desc;
            desc.size_bytes = static_cast<uint64_t>(sizeof(RaytracingInstanceData)) * max_instances;
            desc.heap = Rhi::BufferHeap::Upload;
            desc.stride = sizeof(RaytracingInstanceData);
            auto table = Rhi::Buffer::Create(device, desc);
            if (!table)
            {
                return std::unexpected(table.error());
            }
            if (const auto srv = (*table)->CreateSrv(heap); !srv)
            {
                return std::unexpected(srv.error());
            }
            self->tables.push_back(std::move(*table));
        }
        self->instances.reserve(max_instances);
        return self;
    }

    uint32_t RaytracingScene::GetInstanceTableSrvIndex(uint32_t slot) const noexcept
    {
        return this->tables[slot]->GetSrvIndex();
    }

    Result<void> RaytracingScene::Update(Rhi::CommandList& commands, const RenderScene& scene,
                                         std::span<const GpuModel> models, uint32_t slot)
    {
        Check(slot < this->tables.size(), "RaytracingScene::Update の slot が範囲外");
        this->instances.clear();
        const std::span<std::byte> table = this->tables[slot]->Map();
        auto* rows = reinterpret_cast<RaytracingInstanceData*>(table.data());

        for (const RenderMeshItem& item : scene.meshes)
        {
            if (item.model >= models.size() || item.mesh >= models[item.model].meshes.size())
            {
                continue;
            }
            const GpuModel& model = models[item.model];
            for (const GpuPrimitive& primitive : model.meshes[item.mesh].primitives)
            {
                if (!primitive.vertices || !primitive.indices || primitive.index_count == 0)
                {
                    continue;
                }
                // 半透明のメッシュは影を落とさない。
                if (primitive.material < model.materials.size() &&
                    model.materials[primitive.material].base_color_factor.w < 1.0f)
                {
                    continue;
                }
                if (this->instances.size() >= this->max_instances)
                {
                    break;
                }
                auto found = this->blases.find(primitive.indices.get());
                if (found == this->blases.end())
                {
                    Rhi::BlasDesc desc;
                    desc.vertices = primitive.vertices.get();
                    desc.vertex_count = static_cast<uint32_t>(primitive.vertices->GetSize() / VERTEX_STRIDE);
                    desc.vertex_stride = VERTEX_STRIDE;
                    desc.indices = primitive.indices.get();
                    desc.index_count = primitive.index_count;
                    auto blas = Rhi::BottomLevelAS::Create(*this->device, desc);
                    if (!blas)
                    {
                        return std::unexpected(blas.error());
                    }
                    commands.BuildBottomLevelAS(**blas);
                    found = this->blases.emplace(primitive.indices.get(), std::move(*blas)).first;
                }

                const uint32_t row = static_cast<uint32_t>(this->instances.size());
                Rhi::TlasInstance instance;
                // 行ベクトルの Matrix4x4（平行移動は m[3]）を、3x4 の列ベクトルの形へ置き換える。
                for (uint32_t r = 0; r < 3; ++r)
                {
                    for (uint32_t c = 0; c < 4; ++c)
                    {
                        instance.transform[r][c] = item.world.m[c][r];
                    }
                }
                instance.instance_id = row;
                instance.blas = found->second.get();
                this->instances.push_back(instance);

                RaytracingInstanceData& data = rows[row];
                data.vertex_index = primitive.vertices->GetSrvIndex();
                data.index_index = primitive.indices->GetSrvIndex();
                data.vertex_stride = VERTEX_STRIDE;
                data.material_index = primitive.material;
                for (uint32_t i = 0; i < 12; ++i)
                {
                    data.object_to_world[i] = instance.transform[i / 4][i % 4];
                }
            }
        }
        this->tlas->SetInstances(slot, this->instances);
        commands.BuildTopLevelAS(*this->tlas, slot);
        return {};
    }
}
