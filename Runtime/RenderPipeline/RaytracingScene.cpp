#include "pch.h"

#include "RenderPipeline/RaytracingScene.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/Skinning/SkinningPass.h"
#include "Shaders/Raytracing/RaytracingInstance.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // Asset::Vertex の大きさ。
        constexpr uint32_t VERTEX_STRIDE = sizeof(Asset::Vertex);

        // 半透明のメッシュは影を落とさない（DeferredRenderer と同じ判定。モデルのマテリアルは不透明）。
        bool IsTransparent(const RenderScene& scene, const RenderMeshItem& item, uint32_t material_slot,
                           MaterialCache* materials)
        {
            if (materials == nullptr || material_slot >= item.material_count)
            {
                return false;
            }
            const RenderMaterialRef& reference = scene.materials[item.material_first + material_slot];
            if (reference.asset.guid == Guid{})
            {
                return false;
            }
            const LitMaterialGpu* lit = materials->Find(reference.asset);
            return lit != nullptr && lit->transparent;
        }
    }

    Result<std::unique_ptr<RaytracingScene>> RaytracingScene::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                     uint32_t slot_count, uint32_t max_instances)
    {
        std::unique_ptr<RaytracingScene> self(new RaytracingScene());
        self->device = &device;
        self->max_instances = max_instances;
        self->row_sources.reserve(max_instances);
        self->keep_frames = slot_count + 1;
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
                                         std::span<const GpuModel> models, MaterialCache* materials, uint32_t slot)
    {
        Check(slot < this->tables.size(), "RaytracingScene::Update の slot が範囲外");
        this->instances.clear();
        this->row_sources.clear();
        ++this->update_count;
        bool overflow = false;
        const std::span<std::byte> table = this->tables[slot]->Map();
        auto* rows = reinterpret_cast<RaytracingInstanceData*>(table.data());
        // インスタンスの表の行の数。スキニングした BLAS はジオメトリの数だけ行を使うので、instances の数以上になる。
        uint32_t row_count = 0;
        const auto write_row = [rows](uint32_t row, uint32_t vertex_srv, uint32_t index_srv, uint32_t material,
                                      const Rhi::TlasInstance& instance) {
            RaytracingInstanceData& data = rows[row];
            data.vertex_index = vertex_srv;
            data.index_index = index_srv;
            data.vertex_stride = VERTEX_STRIDE;
            data.material_index = material;
            for (uint32_t i = 0; i < 12; ++i)
            {
                data.object_to_world[i] = instance.transform[i / 4][i % 4];
            }
        };

        for (uint32_t item_index = 0; item_index < scene.meshes.size(); ++item_index)
        {
            const RenderMeshItem& item = scene.meshes[item_index];
            if (item.model >= models.size() || item.mesh >= models[item.model].meshes.size())
            {
                continue;
            }
            const GpuModel& model = models[item.model];
            const auto& primitives = model.meshes[item.mesh].primitives;
            Rhi::TlasInstance instance;
            // 行ベクトルの Matrix4x4（平行移動は m[3]）を、3x4 の列ベクトルの形へ置き換える。
            for (uint32_t r = 0; r < 3; ++r)
            {
                for (uint32_t c = 0; c < 4; ++c)
                {
                    instance.transform[r][c] = item.world.m[c][r];
                }
            }

            // スキニングした BLAS がある項目は、1 つのインスタンスにし、ジオメトリの数だけ続いた行を使う（FR-GI-06）。
            const SkinnedBlas* skinned = nullptr;
            if (const auto found = this->skinned_blases.find(item_index);
                item.bone_count > 0 && found != this->skinned_blases.end() && found->second.model == item.model &&
                found->second.mesh == item.mesh &&
                // 載せ直したモデルの古い BLAS は使わない。次の UpdateSkinnedBlas が作り直すまで、バインド姿勢にする。
                std::ranges::all_of(found->second.geometries, [&primitives](const SkinnedGeometry& geometry) {
                    return geometry.primitive < primitives.size() &&
                           primitives[geometry.primitive].upload_id == geometry.upload_id;
                }))
            {
                const uint32_t geometry_count = static_cast<uint32_t>(found->second.geometries.size());
                if (row_count + geometry_count > this->max_instances)
                {
                    overflow = true;
                    continue;
                }
                skinned = &found->second;
                found->second.last_used = this->update_count;
                instance.instance_id = row_count;
                instance.blas = skinned->blas.get();
                this->instances.push_back(instance);
                for (const SkinnedGeometry& geometry : skinned->geometries)
                {
                    const uint32_t material =
                        geometry.primitive < primitives.size() ? primitives[geometry.primitive].material : 0;
                    this->row_sources.push_back({item_index, geometry.primitive});
                    write_row(row_count++, geometry.vertex_srv, geometry.indices->GetSrvIndex(), material, instance);
                }
            }

            uint32_t primitive_index = 0;
            for (const GpuPrimitive& primitive : primitives)
            {
                const uint32_t material_slot = primitive_index++;
                if (!primitive.vertices || !primitive.indices || primitive.index_count == 0)
                {
                    continue;
                }
                if (skinned != nullptr &&
                    std::ranges::contains(skinned->geometries, material_slot, &SkinnedGeometry::primitive))
                {
                    continue;
                }
                if (IsTransparent(scene, item, material_slot, materials))
                {
                    continue;
                }
                if (row_count >= this->max_instances)
                {
                    overflow = true;
                    break;
                }
                auto found = this->blases.find(primitive.indices.get());
                if (found != this->blases.end() && (found->second.vertices != primitive.vertices.get() ||
                                                    found->second.index_count != primitive.index_count ||
                                                    found->second.upload_id != primitive.upload_id))
                {
                    // アドレスが再利用された古い BLAS。前のフレームの TLAS が指しているので、すぐには消さない。
                    this->retired_blases.emplace_back(this->update_count, std::move(found->second.blas));
                    this->blases.erase(found);
                    found = this->blases.end();
                }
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
                    ++this->static_blas_build_count;
                    found =
                        this->blases
                            .emplace(primitive.indices.get(), BlasEntry{std::move(*blas), primitive.vertices.get(),
                                                                        primitive.index_count, primitive.upload_id, 0})
                            .first;
                }

                const uint32_t row = row_count++;
                instance.instance_id = row;
                found->second.last_used = this->update_count;
                instance.blas = found->second.blas.get();
                this->instances.push_back(instance);
                this->row_sources.push_back({item_index, material_slot});
                write_row(row, primitive.vertices->GetSrvIndex(), primitive.indices->GetSrvIndex(), primitive.material,
                          instance);
            }
        }
        if (overflow && !this->overflow_warned)
        {
            this->overflow_warned = true;
            LogWarning("Render", std::format("RT のインスタンスが上限 {} を超えた。超えた分は影を落とさない",
                                             this->max_instances));
        }
        // 使われなくなった BLAS を捨てる（飛行中のフレームが使い終えるまで残す）。
        std::erase_if(this->blases, [this](const auto& entry) {
            return entry.second.last_used + this->keep_frames < this->update_count;
        });
        std::erase_if(this->skinned_blases, [this](const auto& entry) {
            return entry.second.last_used + this->keep_frames < this->update_count;
        });
        std::erase_if(this->retired_blases,
                      [this](const auto& entry) { return entry.first + this->keep_frames < this->update_count; });
        this->tlas->SetInstances(slot, this->instances);
        commands.BuildTopLevelAS(*this->tlas, slot);
        return {};
    }

    Result<void> RaytracingScene::UpdateSkinnedBlas(Rhi::CommandList& commands, const RenderScene& scene,
                                                    std::span<const GpuModel> models, MaterialCache* materials,
                                                    const SkinningPass& skinning)
    {
        const auto processed = this->ProcessSkinnedBlas(&commands, scene, models, materials, skinning);
        if (!processed)
        {
            return std::unexpected(processed.error());
        }
        return {};
    }

    uint32_t RaytracingScene::CountPendingSkinnedBlas(const RenderScene& scene, std::span<const GpuModel> models,
                                                      MaterialCache* materials, const SkinningPass& skinning)
    {
        // 数えるだけのときは BLAS を作らないので、失敗しない。
        return this->ProcessSkinnedBlas(nullptr, scene, models, materials, skinning).value_or(0);
    }

    uint64_t RaytracingScene::GetBlasUpdateCount(uint32_t item_index) const noexcept
    {
        const auto found = this->skinned_blases.find(item_index);
        return found == this->skinned_blases.end() ? 0 : found->second.update_count;
    }

    Result<uint32_t> RaytracingScene::ProcessSkinnedBlas(Rhi::CommandList* commands, const RenderScene& scene,
                                                         std::span<const GpuModel> models, MaterialCache* materials,
                                                         const SkinningPass& skinning)
    {
        // Update が最初に update_count を進めるので、このあとの Update の番号は +1。
        const uint64_t frame = this->update_count + 1;
        uint32_t pending = 0;
        for (uint32_t item_index = 0; item_index < scene.meshes.size(); ++item_index)
        {
            const RenderMeshItem& item = scene.meshes[item_index];
            if (item.bone_count == 0 || item.model >= models.size() || item.mesh >= models[item.model].meshes.size())
            {
                continue;
            }
            // 変形後の頂点バッファがあり、影を落とすプリミティブを、ジオメトリにする。上限を超えた分と、変形後の
            // 頂点バッファが無い分は、Update がバインド姿勢の BLAS にする。
            const auto& primitives = models[item.model].meshes[item.mesh].primitives;
            this->skinned_scratch.clear();
            for (uint32_t index = 0;
                 index < primitives.size() && this->skinned_scratch.size() < Rhi::BottomLevelAS::MAX_GEOMETRY_COUNT;
                 ++index)
            {
                const GpuPrimitive& primitive = primitives[index];
                SkinnedGeometry geometry;
                geometry.primitive = index;
                geometry.vertices = skinning.GetDeformedBuffer(item_index, index);
                if (!primitive.vertices || !primitive.indices || primitive.index_count == 0 ||
                    geometry.vertices == nullptr || !skinning.FindDeformed(item_index, index, geometry.vertex_srv) ||
                    IsTransparent(scene, item, index, materials))
                {
                    continue;
                }
                geometry.indices = primitive.indices.get();
                geometry.index_count = primitive.index_count;
                geometry.upload_id = primitive.upload_id;
                this->skinned_scratch.push_back(geometry);
            }
            if (this->skinned_scratch.empty())
            {
                continue;
            }

            const auto found = this->skinned_blases.find(item_index);
            // 項目の番号が別のメッシュを指すようになったか、ジオメトリの並びが変わったら、作り直す。
            const bool same = found != this->skinned_blases.end() && found->second.model == item.model &&
                              found->second.mesh == item.mesh &&
                              std::ranges::equal(found->second.geometries, this->skinned_scratch,
                                                 [](const SkinnedGeometry& a, const SkinnedGeometry& b) {
                                                     return a.primitive == b.primitive && a.indices == b.indices &&
                                                            a.index_count == b.index_count &&
                                                            a.upload_id == b.upload_id;
                                                 });
            // ポーズの版の番号で比べるので、BLAS を更新しないあいだ（SCGI が無効のフレーム）に変わったポーズも、
            // 次に呼ばれたときに拾う。同じフレームの 2 回目の呼び出しは、番号が同じなので何もしない。
            const uint64_t pose_version = skinning.GetPoseVersion(item_index);
            if (same && found->second.pose_version == pose_version)
            {
                continue;
            }
            ++pending;
            if (commands == nullptr)
            {
                continue;
            }

            const uint32_t geometry_count = static_cast<uint32_t>(this->skinned_scratch.size());
            // 作り直しのときだけ、ヒープを確保する（refit のフレームは確保しない。NFR-11）。
            SkinnedBlas& entry = same ? found->second : this->skinned_blases[item_index];
            if (same)
            {
                for (uint32_t g = 0; g < geometry_count; ++g)
                {
                    entry.geometries[g] = this->skinned_scratch[g];
                    entry.blas->SetVertexBuffer(g, *this->skinned_scratch[g].vertices);
                }
                commands->UpdateBottomLevelAS(*entry.blas);
            }
            else
            {
                std::array<Rhi::BlasDesc, Rhi::BottomLevelAS::MAX_GEOMETRY_COUNT> descs;
                for (uint32_t g = 0; g < geometry_count; ++g)
                {
                    const SkinnedGeometry& geometry = this->skinned_scratch[g];
                    descs[g].vertices = geometry.vertices;
                    descs[g].vertex_count = static_cast<uint32_t>(geometry.vertices->GetSize() / VERTEX_STRIDE);
                    descs[g].vertex_stride = VERTEX_STRIDE;
                    descs[g].indices = geometry.indices;
                    descs[g].index_count = geometry.index_count;
                }
                auto blas = Rhi::BottomLevelAS::Create(*this->device, std::span(descs.data(), geometry_count), true);
                if (!blas)
                {
                    return std::unexpected(blas.error());
                }
                commands->BuildBottomLevelAS(**blas);
                if (entry.blas)
                {
                    this->retired_blases.emplace_back(frame, std::move(entry.blas));
                }
                entry.blas = std::move(*blas);
                entry.model = item.model;
                entry.mesh = item.mesh;
                entry.geometries = this->skinned_scratch;
                entry.last_used = frame;
            }
            ++entry.update_count;
            entry.pose_version = pose_version;
        }
        return pending;
    }

    RenderGraph::BufferHandle RaytracingScene::ImportAccelerationStructures(RenderGraph::RenderGraph& graph)
    {
        const RenderGraph::BufferHandle handle = graph.ImportAccelerationStructure("SCGI Acceleration Structures");
        graph.SetImportedAccelerationStructure(handle, *this->tlas);
        return handle;
    }
}
