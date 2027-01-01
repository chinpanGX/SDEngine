#include "pch.h"

#include "RenderPipeline/Skinning/SkinningPass.h"

#include <array>
#include <cstring>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    std::vector<Float3> SkinVerticesOnCpu(std::span<const Asset::Vertex> vertices,
                                          std::span<const Asset::SkinVertex> skin, std::span<const Matrix4x4> bones)
    {
        Check(vertices.size() == skin.size(), "スキニングの頂点と JOINTS/WEIGHTS の数が違う");
        std::vector<Float3> result;
        result.reserve(vertices.size());
        for (size_t vertex = 0; vertex < vertices.size(); ++vertex)
        {
            const Float3 p = vertices[vertex].position;
            double out[3] = {0, 0, 0};
            for (int influence = 0; influence < 4; ++influence)
            {
                const double weight = skin[vertex].weights[influence];
                const size_t joint = skin[vertex].joints[influence];
                if (weight <= 0.0 || joint >= bones.size())
                {
                    continue;
                }
                const Matrix4x4& m = bones[joint];
                for (int column = 0; column < 3; ++column)
                {
                    out[column] += weight * (double{p.x} * m.m[0][column] + double{p.y} * m.m[1][column] +
                                             double{p.z} * m.m[2][column] + double{m.m[3][column]});
                }
            }
            result.push_back({static_cast<float>(out[0]), static_cast<float>(out[1]), static_cast<float>(out[2])});
        }
        return result;
    }

    SkinningPass::~SkinningPass() = default;

    Result<std::unique_ptr<SkinningPass>> SkinningPass::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                               Rhi::FrameResources& frames,
                                                               const Rhi::RootSignature& root)
    {
        std::unique_ptr<SkinningPass> pass(new SkinningPass());
        pass->device = &device;
        pass->heap = &heap;
        pass->frames = &frames;
        pass->root = &root;
        const auto directory = Rhi::GetShaderDirectory();
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        auto shader = compiler.Compile(*directory / "Skinning.hlsl", "CSMain", Rhi::ShaderStage::Compute);
        if (!shader)
        {
            LogError(shader.error().message);
            return std::unexpected(E_FAIL);
        }
        auto pipeline = Rhi::ComputePipelineState::Create(device, root, *shader);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        pass->pipeline = std::move(*pipeline);
        const auto ring = frames.GetUploadRing().GetOrCreateSrv(heap);
        if (!ring)
        {
            return std::unexpected(ring.error());
        }
        pass->ring_index = *ring;
        return pass;
    }

    void SkinningPass::DiscardHistory() noexcept
    {
        for (Instance& instance : this->instances)
        {
            instance.has_last = false;
            for (Deformed& deformed : instance.primitives)
            {
                if (deformed.history != nullptr)
                {
                    deformed.history->Discard();
                }
            }
        }
    }

    uint32_t SkinningPass::GetDispatchCount() const noexcept
    {
        return static_cast<uint32_t>(this->dispatches.size());
    }

    uint64_t SkinningPass::GetPoseVersion(uint32_t item_index) const noexcept
    {
        return item_index < this->instances.size() ? this->instances[item_index].pose_version : 0;
    }

    const SkinnedVertexHistory* SkinningPass::FindHistory(uint32_t item_index, uint32_t primitive_index) const
    {
        if (item_index >= this->instances.size() || primitive_index >= this->instances[item_index].primitives.size())
        {
            return nullptr;
        }
        return this->instances[item_index].primitives[primitive_index].history.get();
    }

    bool SkinningPass::FindDeformed(uint32_t item_index, uint32_t primitive_index, Rhi::DescriptorIndex& srv) const
    {
        const SkinnedVertexHistory* history = this->FindHistory(item_index, primitive_index);
        if (history == nullptr)
        {
            return false;
        }
        srv = history->GetCurrent().GetSrvIndex();
        return true;
    }

    bool SkinningPass::FindPreviousDeformed(uint32_t item_index, uint32_t primitive_index,
                                            Rhi::DescriptorIndex& srv) const
    {
        const SkinnedVertexHistory* history = this->FindHistory(item_index, primitive_index);
        if (history == nullptr)
        {
            return false;
        }
        srv = history->GetPrevious().GetSrvIndex();
        return true;
    }

    Rhi::Buffer* SkinningPass::GetDeformedBuffer(uint32_t item_index, uint32_t primitive_index) const
    {
        const SkinnedVertexHistory* history = this->FindHistory(item_index, primitive_index);
        return history == nullptr ? nullptr : &history->GetCurrent();
    }

    Rhi::Buffer* SkinningPass::GetPreviousDeformedBuffer(uint32_t item_index, uint32_t primitive_index) const
    {
        const SkinnedVertexHistory* history = this->FindHistory(item_index, primitive_index);
        return history == nullptr ? nullptr : &history->GetPrevious();
    }

    void SkinningPass::Retire(Deformed& deformed)
    {
        if (deformed.history == nullptr)
        {
            return;
        }
        for (uint32_t slot = 0; slot < 2; ++slot)
        {
            Rhi::Buffer& buffer = deformed.history->GetBuffer(slot);
            Retired entry;
            entry.srv = buffer.GetSrvIndex();
            entry.uav = buffer.GetUavIndex();
            entry.fence_value = this->frames->GetFrameFenceValue();
            entry.buffer = deformed.history->TakeBuffer(slot);
            this->retired.push_back(std::move(entry));
        }
        // upload_id は残す（消すと、次の Prepare が載せ直しと見て作り直す）。
        deformed.history.reset();
    }

    void SkinningPass::MatchInstances(const RenderScene& scene)
    {
        const size_t item_count = scene.meshes.size();
        for (size_t index = 0; index < item_count; ++index)
        {
            const RenderMeshItem& item = scene.meshes[index];
            // ずれていないフレームは、比べるだけで探さない。
            if (item.bone_count == 0 || item.entity_index == 0 ||
                this->instances[index].entity_index == item.entity_index)
            {
                continue;
            }
            // もう自分の項目と合っている結果は、動かさない。
            for (size_t other = 0; other < this->instances.size(); ++other)
            {
                const bool is_in_place = other < item_count && scene.meshes[other].bone_count != 0 &&
                                         scene.meshes[other].entity_index == item.entity_index;
                if (other != index && !is_in_place && this->instances[other].entity_index == item.entity_index)
                {
                    std::swap(this->instances[index], this->instances[other]);
                    break;
                }
            }
        }
        // 骨の無いメッシュが、消えたキャラクターの頂点で描かれないようにする。
        for (size_t index = 0; index < item_count; ++index)
        {
            Instance& instance = this->instances[index];
            if (scene.meshes[index].bone_count != 0 || instance.primitives.empty())
            {
                continue;
            }
            for (Deformed& old : instance.primitives)
            {
                this->Retire(old);
            }
            instance = Instance{};
        }
    }

    void SkinningPass::Prepare(const RenderScene& scene, std::span<const GpuModel> models)
    {
        const bool first_call_of_frame = this->dispatch_frame != this->frames->GetFrameFenceValue();
        if (first_call_of_frame)
        {
            this->dispatches.clear();
            this->dispatch_frame = this->frames->GetFrameFenceValue();
            if (this->instances.size() < scene.meshes.size())
            {
                this->instances.resize(scene.meshes.size());
            }
            // 縮める前に並べ替える。後ろへずれた番号に残った結果を、捨てる前に拾うため。
            this->MatchInstances(scene);
            // 項目が減って余ったインスタンスの変形後のバッファは、完了待ちの解放に回す。
            // フレームの最初の Prepare だけで縮める（dispatches は添字で持つので、同じフレームの後の View
            // では縮めない）。
            for (size_t index = scene.meshes.size(); index < this->instances.size(); ++index)
            {
                for (Deformed& old : this->instances[index].primitives)
                {
                    this->Retire(old);
                }
            }
            if (this->instances.size() > scene.meshes.size())
            {
                this->instances.resize(scene.meshes.size());
            }
        }
        // 使い終えた変形後のバッファを、GPU の完了のあとに解放する。
        const uint64_t completed = this->frames->GetCompletedFenceValue();
        std::erase_if(this->retired, [this, completed](Retired& entry) {
            if (entry.fence_value > completed)
            {
                return false;
            }
            this->heap->FreeResourceIndex(entry.srv, entry.fence_value);
            this->heap->FreeResourceIndex(entry.uav, entry.fence_value);
            return true;
        });
        if (this->instances.size() < scene.meshes.size())
        {
            this->instances.resize(scene.meshes.size());
        }

        // 骨の行列が変わった項目を数え、行列の合計をリングへ 1 回で取る。
        uint64_t ring_bytes = 0;
        for (uint32_t item_index = 0; item_index < scene.meshes.size(); ++item_index)
        {
            const RenderMeshItem& item = scene.meshes[item_index];
            Instance& instance = this->instances[item_index];
            instance.pending_upload = false;
            if (item.bone_count == 0 || item.model >= models.size() || item.mesh >= models[item.model].meshes.size())
            {
                continue;
            }
            Check(item.bone_first + item.bone_count <= scene.bone_matrices.size(), "骨の行列の範囲が表の外");
            const GpuMesh& mesh = models[item.model].meshes[item.mesh];
            // エンティティが違えば、同じモデルでも別のキャラクター。前の頂点を使わずに作り直す。
            if (instance.model != item.model || instance.mesh != item.mesh ||
                instance.entity_index != item.entity_index || instance.primitives.size() != mesh.primitives.size() ||
                !std::ranges::equal(instance.primitives, mesh.primitives, {}, &Deformed::upload_id,
                                    &GpuPrimitive::upload_id))
            {
                for (Deformed& old : instance.primitives)
                {
                    this->Retire(old);
                }
                instance.primitives.clear();
                instance.primitives.resize(mesh.primitives.size());
                for (size_t index = 0; index < mesh.primitives.size(); ++index)
                {
                    instance.primitives[index].upload_id = mesh.primitives[index].upload_id;
                }
                instance.model = item.model;
                instance.mesh = item.mesh;
                instance.entity_index = item.entity_index;
                instance.has_last = false;
            }
            const std::span<const Matrix4x4> bones(scene.bone_matrices.data() + item.bone_first, item.bone_count);
            const bool bones_changed = !instance.has_last || instance.last_bones.size() != bones.size() ||
                                       std::memcmp(instance.last_bones.data(), bones.data(), bones.size_bytes()) != 0;
            if (!bones_changed)
            {
                // 変形しないフレームは、前の位置を今と同じにする（モーションベクトルが 0 になる）。
                // 同じフレームの 2 つめの View では、最初の View の変形を消さない。
                if (first_call_of_frame)
                {
                    for (Deformed& deformed : instance.primitives)
                    {
                        if (deformed.history != nullptr)
                        {
                            deformed.history->HoldCurrent();
                        }
                    }
                }
                continue;
            }
            instance.last_bones.assign(bones.begin(), bones.end());
            instance.has_last = true;
            instance.pending_upload = true;
            instance.pose_version = ++this->pose_counter;
            ring_bytes += bones.size_bytes();
        }
        if (ring_bytes == 0)
        {
            return;
        }
        auto allocation = this->frames->GetUploadRing().Allocate(ring_bytes);
        Check(allocation.has_value(), "スキニングの骨の行列をリングから取れない");
        Check(allocation->offset + ring_bytes <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        uint64_t written = 0;
        for (uint32_t item_index = 0; item_index < scene.meshes.size(); ++item_index)
        {
            const RenderMeshItem& item = scene.meshes[item_index];
            Instance& instance = this->instances[item_index];
            if (!instance.pending_upload)
            {
                continue;
            }
            const uint64_t bytes = uint64_t{item.bone_count} * sizeof(Matrix4x4);
            std::memcpy(allocation->data.data() + written, scene.bone_matrices.data() + item.bone_first, bytes);
            const GpuMesh& mesh = models[item.model].meshes[item.mesh];
            for (size_t primitive = 0; primitive < mesh.primitives.size(); ++primitive)
            {
                const GpuPrimitive& source = mesh.primitives[primitive];
                if (source.skin == nullptr)
                {
                    continue;
                }
                Deformed& deformed = instance.primitives[primitive];
                if (deformed.history == nullptr || deformed.history->GetVertexCount() != source.vertex_count)
                {
                    this->Retire(deformed);
                    deformed.history = SkinnedVertexHistory::Create(*this->device, *this->heap, source.vertex_count);
                }
                deformed.history->BeginDeform();
                Dispatch dispatch;
                dispatch.item_index = item_index;
                dispatch.primitive_index = static_cast<uint32_t>(primitive);
                dispatch.bind_srv = source.vertices->GetSrvIndex();
                dispatch.skin_srv = source.skin->GetSrvIndex();
                dispatch.bones_offset = static_cast<uint32_t>(allocation->offset + written);
                dispatch.bone_count = item.bone_count;
                this->dispatches.push_back(dispatch);
            }
            written += bytes;
        }
    }

    void SkinningPass::AddPass(RenderGraph::RenderGraph& graph)
    {
        // 変形する項目が無いフレーム（骨が動かないフレームを含む）は、パスを登録しない。
        if (this->dispatches.empty())
        {
            return;
        }
        SkinningPass* self = this;
        graph.AddPass(
            "Skinning", [](RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [self](RenderGraph::RenderGraphContext& context) {
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*self->heap);
                commands.SetComputePipeline(*self->root, *self->pipeline);
                for (const Dispatch& dispatch : self->dispatches)
                {
                    SkinnedVertexHistory& target =
                        *self->instances[dispatch.item_index].primitives[dispatch.primitive_index].history;
                    Rhi::Buffer& buffer = target.GetCurrent();
                    Rhi::ResourceState& state = target.GetCurrentState();
                    commands.TransitionBuffer(buffer, state, Rhi::ResourceState::UnorderedAccess);
                    std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {};
                    values[0] = dispatch.bind_srv;
                    values[1] = dispatch.skin_srv;
                    values[2] = buffer.GetUavIndex();
                    values[3] = target.GetVertexCount();
                    values[4] = self->ring_index;
                    values[5] = dispatch.bones_offset;
                    values[6] = dispatch.bone_count;
                    commands.SetComputeRootConstants(values);
                    commands.Dispatch((target.GetVertexCount() + 63) / 64, 1, 1);
                    commands.TransitionBuffer(buffer, Rhi::ResourceState::UnorderedAccess,
                                              Rhi::ResourceState::AllShaderResource);
                    state = Rhi::ResourceState::AllShaderResource;
                }
            });
    }
}
