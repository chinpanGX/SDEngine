#include "pch.h"

#include "RenderGraph/RenderGraph.h"

#include "Core/Assert.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraphCompiler.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/AccelerationStructure.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderGraph
{
    RenderPass& RenderGraph::BeginPass(std::string_view name)
    {
        if (this->pass_count == this->passes.size())
        {
            this->passes.emplace_back();
        }
        RenderPass& pass = this->passes[this->pass_count];
        ++this->pass_count;
        // 前のフレームの容量を使うので確保しない。
        pass.name.assign(name);
        pass.reads.clear();
        pass.writes.clear();
        pass.creates.clear();
        pass.allow_culling = true;
        pass.is_root = false;
        pass.queue = QueueType::Graphics;
        pass.execute.Reset();
        this->is_compiled = false;
        return pass;
    }

    TextureHandle RenderGraph::AddTransientResource(std::string_view name, const TextureDesc& desc)
    {
        if (this->resource_count == this->resources.size())
        {
            this->resources.emplace_back();
        }
        ResourceRecord& record = this->resources[this->resource_count];
        record.name.assign(name);
        record.desc = desc;
        record.is_imported = false;
        record.kind = ResourceKind::Texture;
        record.imported_texture = nullptr;
        record.imported_buffer = nullptr;
        record.imported_acceleration_structure = nullptr;
        record.initial_state = RenderHardwareInterface::ResourceState::Common;
        record.final_state = RenderHardwareInterface::ResourceState::Common;
        this->is_compiled = false;
        return TextureHandle{.index = this->resource_count++};
    }

    TextureHandle RenderGraph::ImportTexture(std::string_view name, const ImportedTextureDesc& desc)
    {
        Check(desc.width > 0 && desc.height > 0, "取り込むリソースの大きさが 0");
        const TextureHandle handle =
            this->AddTransientResource(name, {.width = desc.width, .height = desc.height, .format = desc.format});
        ResourceRecord& record = this->resources[handle.index];
        record.is_imported = true;
        record.initial_state = desc.initial_state;
        record.final_state = desc.final_state;
        return handle;
    }

    void RenderGraph::SetImportedTexture(TextureHandle handle, RenderHardwareInterface::Texture& texture)
    {
        Check(this->IsValidHandle(handle), "グラフに無いリソースに実物を結ぼうとした");
        ResourceRecord& record = this->resources[handle.index];
        Check(record.is_imported, "取り込んでいないリソースに実物を結ぼうとした");
        record.imported_texture = &texture;
    }

    BufferHandle RenderGraph::AddImportedResource(std::string_view name, ResourceKind kind,
                                                  const ImportedBufferDesc& desc)
    {
        const TextureHandle handle = this->AddTransientResource(name, {});
        ResourceRecord& record = this->resources[handle.index];
        record.is_imported = true;
        record.kind = kind;
        record.initial_state = desc.initial_state;
        record.final_state = desc.final_state;
        return BufferHandle{.index = handle.index};
    }

    BufferHandle RenderGraph::ImportBuffer(std::string_view name, const ImportedBufferDesc& desc)
    {
        return this->AddImportedResource(name, ResourceKind::Buffer, desc);
    }

    void RenderGraph::SetImportedBuffer(BufferHandle handle, RenderHardwareInterface::Buffer& buffer)
    {
        Check(this->IsValidHandle(TextureHandle{.index = handle.index}), "グラフに無いリソースに実物を結ぼうとした");
        ResourceRecord& record = this->resources[handle.index];
        Check(record.kind == ResourceKind::Buffer, "バッファでないリソースに、バッファの実物を結ぼうとした");
        record.imported_buffer = &buffer;
    }

    BufferHandle RenderGraph::ImportAccelerationStructure(std::string_view name)
    {
        return this->AddImportedResource(name, ResourceKind::AccelerationStructure, {});
    }

    void RenderGraph::SetImportedAccelerationStructure(BufferHandle handle,
                                                       RenderHardwareInterface::TopLevelAS& acceleration_structure)
    {
        Check(this->IsValidHandle(TextureHandle{.index = handle.index}), "グラフに無いリソースに実物を結ぼうとした");
        ResourceRecord& record = this->resources[handle.index];
        Check(record.kind == ResourceKind::AccelerationStructure, "TLAS でないリソースに、TLAS の実物を結ぼうとした");
        record.imported_acceleration_structure = &acceleration_structure;
    }

    bool RenderGraph::IsValidHandle(TextureHandle handle) const noexcept
    {
        return handle.IsValid() && handle.index < this->resource_count;
    }

    bool RenderGraph::IsImported(TextureHandle handle) const
    {
        Check(this->IsValidHandle(handle), "グラフに無いリソースのハンドルを使った");
        return this->resources[handle.index].is_imported;
    }

    const CompiledGraph& RenderGraph::Compile()
    {
        const std::span<const RenderPass> pass_span(this->passes.data(), this->pass_count);
        const std::span<const ResourceRecord> resource_span(this->resources.data(), this->resource_count);
        Detail::BuildExecutionOrder(pass_span, resource_span, this->compiled);
        Detail::CullPasses(pass_span, resource_span, this->compiled);
        Detail::ComputeLifetimes(pass_span, resource_span, this->compiled);
        this->compiled.pass_queue.clear();
        for (const RenderPass& pass : pass_span)
        {
            this->compiled.pass_queue.push_back(this->async_compute_enabled ? pass.queue : QueueType::Graphics);
        }
        Detail::PlanBarriers(pass_span, resource_span, this->compiled);
        Detail::PlanQueueSyncs(pass_span, resource_span, this->compiled, this->barrier_mode);
        this->compiled.barrier_mode = this->barrier_mode;
        this->compiled.emitted_barrier_count = Detail::CountEmittedBarriers(this->compiled, this->barrier_mode);
        this->compiled.transient_descs.clear();
        this->compiled.transient_index_of_resource.clear();
        this->compiled.transient_lifetimes.clear();
        for (uint32_t resource_index = 0; resource_index < this->resource_count; ++resource_index)
        {
            const ResourceRecord& record = this->resources[resource_index];
            // 取り込んだものと、カリングで使われなくなったものは、プールに作らせない。
            if (record.is_imported || this->compiled.scratch_resource_live[resource_index] == 0)
            {
                this->compiled.transient_index_of_resource.push_back(CompiledGraph::NO_TRANSIENT);
                continue;
            }
            this->compiled.transient_index_of_resource.push_back(
                static_cast<uint32_t>(this->compiled.transient_descs.size()));
            this->compiled.transient_descs.push_back(record.desc);
            this->compiled.transient_lifetimes.push_back(this->compiled.scratch_resource_lifetimes[resource_index]);
        }
        this->is_compiled = true;
        return this->compiled;
    }

    void RenderGraph::SetBarrierMode(RenderHardwareInterface::BarrierMode mode) noexcept
    {
        this->barrier_mode = mode;
    }

    void RenderGraph::SetAsyncComputeEnabled(bool enabled) noexcept
    {
        this->async_compute_enabled = enabled;
    }

    RenderGraphSnapshot RenderGraph::CaptureSnapshot() const
    {
        Check(this->is_compiled, "Compile の前に CaptureSnapshot を呼んだ");
        RenderGraphSnapshot snapshot;
        snapshot.barrier_mode = this->compiled.barrier_mode;
        snapshot.barrier_count = this->compiled.emitted_barrier_count;
        snapshot.passes.reserve(this->pass_count);
        snapshot.resources.reserve(this->resource_count);

        // パス。order は、実行するパスの中での位置（pass_order は登録の順で、カリングされたパスを除いたもの）。
        int32_t next_order = 0;
        for (uint32_t pass_index = 0; pass_index < this->pass_count; ++pass_index)
        {
            const bool culled = this->compiled.IsCulled(pass_index);
            snapshot.passes.push_back({.name = this->passes[pass_index].name,
                                       .order = culled ? -1 : next_order,
                                       .queue = this->compiled.pass_queue[pass_index],
                                       .culled = culled});
            if (!culled)
            {
                ++next_order;
            }
        }

        // リソース。生存区間は ComputeLifetimes の結果（実行の一覧の位置）を、パスの名前に直す。
        for (uint32_t resource_index = 0; resource_index < this->resource_count; ++resource_index)
        {
            ResourceInfo info{.name = this->resources[resource_index].name};
            const TransientLifetime& lifetime = this->compiled.scratch_resource_lifetimes[resource_index];
            if (lifetime.IsUsed())
            {
                info.first_pass = this->passes[this->compiled.pass_order[lifetime.first]].name;
                info.last_pass = this->passes[this->compiled.pass_order[lifetime.last]].name;
            }
            snapshot.resources.push_back(std::move(info));
        }

        // アクセス。同じパスの同じリソースは 1 件にまとめる。読みだけ R、書きだけ W、両方と UnorderedAccess の書きは
        // RW。
        struct PassAccess
        {
            uint32_t resource = 0;
            AccessKind kind = AccessKind::Read;
        };
        std::vector<PassAccess> in_pass;
        for (uint32_t pass_index = 0; pass_index < this->pass_count; ++pass_index)
        {
            const RenderPass& pass = this->passes[pass_index];
            in_pass.clear();
            const auto add = [&in_pass](TextureHandle handle, AccessKind kind) {
                for (PassAccess& existing : in_pass)
                {
                    if (existing.resource == handle.index)
                    {
                        existing.kind = existing.kind == kind ? kind : AccessKind::ReadWrite;
                        return;
                    }
                }
                in_pass.push_back({.resource = handle.index, .kind = kind});
            };
            for (const ResourceUse& use : pass.reads)
            {
                add(use.handle, AccessKind::Read);
            }
            for (const ResourceUse& use : pass.writes)
            {
                add(use.handle, use.access == Access::UnorderedAccess ? AccessKind::ReadWrite : AccessKind::Write);
            }
            for (const PassAccess& access : in_pass)
            {
                snapshot.accesses.push_back(
                    {.pass = pass.name, .resource = this->resources[access.resource].name, .kind = access.kind});
            }
        }
        return snapshot;
    }

    uint64_t RenderGraph::GetStructureHash() const noexcept
    {
        // FNV-1a。確保しない。区切りの値を混ぜ、名前の切れ目が違う並びを同じ値にしにくくする。
        constexpr uint64_t OFFSET = 14695981039346656037ull;
        constexpr uint64_t PRIME = 1099511628211ull;
        uint64_t hash = OFFSET;
        const auto mix = [&hash](uint64_t value) {
            for (uint32_t shift = 0; shift < 64; shift += 8)
            {
                hash = (hash ^ ((value >> shift) & 0xFFu)) * PRIME;
            }
        };
        const auto mix_text = [&hash, &mix](const std::string& text) {
            for (const char character : text)
            {
                hash = (hash ^ static_cast<uint8_t>(character)) * PRIME;
            }
            mix(text.size());
        };
        mix(this->pass_count);
        mix(this->resource_count);
        for (uint32_t resource_index = 0; resource_index < this->resource_count; ++resource_index)
        {
            const ResourceRecord& record = this->resources[resource_index];
            mix_text(record.name);
            mix((record.is_imported ? 1u : 0u) | (static_cast<uint32_t>(record.kind) << 1u));
            // バリアの計画は、取り込みの始まりと終わりの状態から作る。状態が違うグラフに、前の計画を使わない。
            mix(static_cast<uint32_t>(record.initial_state) | (static_cast<uint32_t>(record.final_state) << 16u));
        }
        for (uint32_t pass_index = 0; pass_index < this->pass_count; ++pass_index)
        {
            const RenderPass& pass = this->passes[pass_index];
            mix_text(pass.name);
            mix((pass.allow_culling ? 1u : 0u) | (pass.is_root ? 2u : 0u) | (static_cast<uint32_t>(pass.queue) << 2u));
            mix(pass.creates.size());
            for (const TextureHandle handle : pass.creates)
            {
                mix(handle.index);
            }
            mix(pass.reads.size());
            for (const ResourceUse& use : pass.reads)
            {
                mix(use.handle.index);
                mix(static_cast<uint64_t>(use.access));
            }
            mix(pass.writes.size());
            for (const ResourceUse& use : pass.writes)
            {
                mix(use.handle.index);
                mix(static_cast<uint64_t>(use.access));
            }
        }
        return hash;
    }

    Result<void> RenderGraph::ResolveResources(TransientResourcePool& pool)
    {
        if (const auto prepared = pool.Prepare(this->compiled.transient_descs, this->compiled.transient_lifetimes);
            !prepared)
        {
            return std::unexpected(prepared.error());
        }

        this->resolved_textures.clear();
        this->resolved_srv_indices.clear();
        for (uint32_t resource_index = 0; resource_index < this->resource_count; ++resource_index)
        {
            const ResourceRecord& record = this->resources[resource_index];
            if (record.kind != ResourceKind::Texture)
            {
                // バッファと TLAS は今の状態を持たないので、記述子と比べられるものが無い。結んだことだけを確かめる。
                const bool is_bound = record.kind == ResourceKind::Buffer
                                          ? record.imported_buffer != nullptr
                                          : record.imported_acceleration_structure != nullptr;
                if (!is_bound)
                {
                    return std::unexpected(E_INVALIDARG);
                }
                this->resolved_textures.push_back(nullptr);
                this->resolved_srv_indices.push_back(RenderGraphContext::NO_SRV_INDEX);
                continue;
            }
            if (record.is_imported)
            {
                Check(record.imported_texture != nullptr, "取り込んだリソースに実物を結んでいない");
                Check(record.imported_texture->GetWidth() == record.desc.width &&
                          record.imported_texture->GetHeight() == record.desc.height &&
                          record.imported_texture->GetFormat() == record.desc.format,
                      "取り込んだリソースの実物が、記述子と大きさか形式が違う");
                Check(record.imported_texture->GetState() ==
                          RenderHardwareInterface::ToD3D12State(record.initial_state),
                      "取り込んだリソースの実物の今の状態が、記述子の initial_state と違う");
                this->resolved_textures.push_back(record.imported_texture);
                this->resolved_srv_indices.push_back(RenderGraphContext::NO_SRV_INDEX);
                continue;
            }
            const uint32_t transient_index = this->compiled.transient_index_of_resource[resource_index];
            if (transient_index == CompiledGraph::NO_TRANSIENT)
            {
                // カリングで作らないリソース。実行するパスは使わないので、実物は引かれない。
                this->resolved_textures.push_back(nullptr);
                this->resolved_srv_indices.push_back(RenderGraphContext::NO_SRV_INDEX);
                continue;
            }
            this->resolved_textures.push_back(&pool.GetTexture(transient_index));
            this->resolved_srv_indices.push_back(pool.GetSrvIndex(transient_index));
        }

        return {};
    }

    Result<void> RenderGraph::Execute(TransientResourcePool& pool, RenderHardwareInterface::CommandList& commands,
                                      RenderHardwareInterface::GpuMarkers& markers, GpuTimer& timer)
    {
        Check(this->is_compiled, "Compile の前に Execute を呼んだ");
        if (const auto resolved = this->ResolveResources(pool); !resolved)
        {
            return std::unexpected(resolved.error());
        }

        const uint32_t barriers_before = commands.GetEmittedBarrierCount();
        RenderGraphContext context(commands, *this);
        for (uint32_t position = 0; position < this->compiled.pass_order.size(); ++position)
        {
            RenderPass& pass = this->passes[this->compiled.pass_order[position]];
            markers.Begin(commands, pass.name);
            timer.BeginPass(commands, pass.name);
            this->EmitAliasing(commands, pool, position);
            this->EmitBarriers(commands, this->compiled.pass_barrier_ranges[position]);
            pass.execute(context);
            timer.EndPass(commands);
            markers.End(commands);
        }
        this->EmitBarriers(commands, this->compiled.final_barrier_range);
        // Compile の見積もりを、CommandList が実際に出した本数（エイリアスと従来の遷移を含む）で置き換える。
        this->compiled.emitted_barrier_count = commands.GetEmittedBarrierCount() - barriers_before;
        return {};
    }

    Result<void> RenderGraph::Execute(TransientResourcePool& pool, RenderHardwareInterface::FrameResources& frames,
                                      RenderHardwareInterface::GpuMarkers& markers, GpuTimer& timer)
    {
        Check(this->is_compiled, "Compile の前に Execute を呼んだ");
        if (const auto resolved = this->ResolveResources(pool); !resolved)
        {
            return std::unexpected(resolved.error());
        }

        RenderHardwareInterface::CommandList& graphics = frames.GetCommandList();
        const uint32_t barriers_before = graphics.GetEmittedBarrierCount();
        // queue_syncs は wait_position の順。位置ごとに、その位置で待つ同期を前から使う。
        size_t sync_cursor = 0;
        const auto submit_syncs = [&](uint32_t position, QueueType wait_queue) -> Result<void> {
            for (size_t index = sync_cursor; index < this->compiled.queue_syncs.size(); ++index)
            {
                const QueueSync& sync = this->compiled.queue_syncs[index];
                if (sync.wait_position != position)
                {
                    break;
                }
                if (sync.wait_queue != wait_queue)
                {
                    continue;
                }
                // 同じ位置で同じキューが待つ同期は、1 回の提出でまとめて満たす。
                const auto submitted = wait_queue == QueueType::Graphics ? frames.SubmitComputeForGraphics()
                                                                         : frames.SubmitGraphicsForCompute();
                if (!submitted)
                {
                    return std::unexpected(submitted.error());
                }
                return {};
            }
            return {};
        };
        const auto advance_cursor = [&](uint32_t position) {
            while (sync_cursor < this->compiled.queue_syncs.size() &&
                   this->compiled.queue_syncs[sync_cursor].wait_position <= position)
            {
                ++sync_cursor;
            }
        };

        for (uint32_t position = 0; position < this->compiled.pass_order.size(); ++position)
        {
            const uint32_t pass_index = this->compiled.pass_order[position];
            RenderPass& pass = this->passes[pass_index];
            const QueueType queue = this->compiled.pass_queue[pass_index];
            if (const auto waited = submit_syncs(position, QueueType::Graphics); !waited)
            {
                return std::unexpected(waited.error());
            }
            if (queue == QueueType::Graphics)
            {
                // 1 本のリストの版と同じく、バリアの時間もパスに含める。
                markers.Begin(graphics, pass.name);
                timer.BeginPass(graphics, pass.name, queue);
            }
            this->EmitAliasing(graphics, pool, position);
            this->EmitBarriers(graphics, this->compiled.pass_barrier_ranges[position]);
            if (const auto waited = submit_syncs(position, QueueType::Compute); !waited)
            {
                return std::unexpected(waited.error());
            }
            advance_cursor(position);
            if (queue == QueueType::Graphics)
            {
                RenderGraphContext context(graphics, *this);
                pass.execute(context);
                timer.EndPass(graphics);
                markers.End(graphics);
                continue;
            }
            auto compute = frames.GetComputeCommandList();
            if (!compute)
            {
                return std::unexpected(compute.error());
            }
            RenderHardwareInterface::CommandList& compute_commands = **compute;
            // フレームの初めにグラフィックスのリストへ 1 回だけ結んだヒープを、コンピュートのリストにも結ぶ。
            if (const RenderHardwareInterface::DescriptorHeap* heap = graphics.GetBoundDescriptorHeap();
                heap != nullptr && compute_commands.GetBoundDescriptorHeap() != heap)
            {
                compute_commands.SetDescriptorHeaps(*heap);
            }
            markers.Begin(compute_commands, pass.name);
            timer.BeginPass(compute_commands, pass.name, queue);
            RenderGraphContext context(compute_commands, *this);
            pass.execute(context);
            timer.EndPass(compute_commands);
            markers.End(compute_commands);
        }
        // 残った Compute の仕事を合流させてから、取り込んだリソースを最後の状態へ戻す。
        if (const auto joined = frames.SubmitComputeForGraphics(); !joined)
        {
            return std::unexpected(joined.error());
        }
        this->EmitBarriers(graphics, this->compiled.final_barrier_range);
        this->compiled.emitted_barrier_count = graphics.GetEmittedBarrierCount() - barriers_before;
        return {};
    }

    void RenderGraph::EmitAliasing(RenderHardwareInterface::CommandList& commands, TransientResourcePool& pool,
                                   uint32_t position)
    {
        for (uint32_t index = 0; index < this->compiled.transient_lifetimes.size(); ++index)
        {
            if (this->compiled.transient_lifetimes[index].first != position)
            {
                continue;
            }
            RenderHardwareInterface::Texture& texture = pool.GetTexture(index);
            if (pool.SharesMemory(index))
            {
                // 前に同じメモリを使っていたリソースは、切り替える前に、作ったときの状態へ戻す。切り替えたあとは、
                // 使っていないリソースの状態を変えられない。
                const std::span<const uint32_t> predecessors = pool.GetAliasedPredecessors(index);
                for (const uint32_t predecessor : predecessors)
                {
                    this->transitions.clear();
                    this->transitions.push_back(
                        {.texture = &pool.GetTexture(predecessor), .after = Detail::TRANSIENT_INITIAL_STATE});
                    commands.ResourceBarriers(this->transitions);
                }
                if (predecessors.size() == 1)
                {
                    commands.AliasingBarrier(pool.GetTexture(predecessors.front()), texture);
                }
                else
                {
                    // 前のフレームの最後に使ったリソースなど、この中で相手が決まらないものから切り替える。
                    commands.AliasingBarrierFromAll(texture);
                }
            }
            // メモリの中身は未定義（Placed Resource の決まり）。描画先は、最初に使う前に中身を決める。
            commands.DiscardResource(texture);
        }
    }

    void RenderGraph::EmitBarriers(RenderHardwareInterface::CommandList& commands, const BarrierRange& range)
    {
        if (range.count == 0)
        {
            return;
        }
        // テクスチャの前の状態は実物が持つ（前のフレームの終わりの状態から始まるトランジェントのため）。計画の
        // before は使わない。バッファは実物が状態を持たないので、計画の before を使う。
        this->transitions.clear();
        for (uint32_t index = range.first; index < range.first + range.count; ++index)
        {
            const PlannedBarrier& barrier = this->compiled.barriers[index];
            const ResourceRecord& record = this->resources[barrier.resource.index];
            switch (record.kind)
            {
            case ResourceKind::Texture:
                this->transitions.push_back(
                    {.texture = this->resolved_textures[barrier.resource.index], .after = barrier.after});
                break;
            case ResourceKind::Buffer:
                commands.TransitionBuffer(*record.imported_buffer, barrier.before, barrier.after);
                break;
            case ResourceKind::AccelerationStructure:
                commands.UavBarrier(record.imported_acceleration_structure->GetResultBuffer());
                break;
            }
        }
        if (!this->transitions.empty())
        {
            commands.ResourceBarriers(this->transitions);
        }
    }

    const CompiledGraph& RenderGraph::GetCompiledGraph() const
    {
        Check(this->is_compiled, "Compile の前に GetCompiledGraph を呼んだ");
        return this->compiled;
    }

    void RenderGraph::Reset()
    {
        this->pass_count = 0;
        this->resource_count = 0;
        this->is_compiled = false;
        this->compiled.pass_order.clear();
        this->compiled.pass_culled.clear();
        this->compiled.dependencies.clear();
        this->compiled.barriers.clear();
        this->compiled.pass_barrier_ranges.clear();
        this->compiled.final_barrier_range = {};
        this->compiled.pass_queue.clear();
        this->compiled.queue_syncs.clear();
        this->compiled.transient_descs.clear();
        this->compiled.transient_index_of_resource.clear();
        this->resolved_textures.clear();
        this->resolved_srv_indices.clear();
    }

    uint32_t RenderGraph::GetPassCount() const noexcept
    {
        return this->pass_count;
    }

    const RenderPass& RenderGraph::GetPass(uint32_t index) const
    {
        Check(index < this->pass_count, "グラフに無いパスの番号を使った");
        return this->passes[index];
    }

    uint32_t RenderGraph::GetResourceCount() const noexcept
    {
        return this->resource_count;
    }

    const ResourceRecord& RenderGraph::GetResource(TextureHandle handle) const
    {
        Check(this->IsValidHandle(handle), "グラフに無いリソースのハンドルを使った");
        return this->resources[handle.index];
    }
}
