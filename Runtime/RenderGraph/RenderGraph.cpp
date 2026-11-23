#include "pch.h"

#include "RenderGraph/RenderGraph.h"

#include "Core/Assert.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraphCompiler.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/CommandList.h"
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
        record.imported_texture = nullptr;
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
        Detail::PlanBarriers(pass_span, resource_span, this->compiled);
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

    Result<void> RenderGraph::Execute(TransientResourcePool& pool, RenderHardwareInterface::CommandList& commands,
                                      RenderHardwareInterface::GpuMarkers& markers, GpuTimer& timer)
    {
        Check(this->is_compiled, "Compile の前に Execute を呼んだ");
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
        // 前の状態は実物が持つ（前のフレームの終わりの状態から始まるトランジェントのため）。計画の before は使わない。
        this->transitions.clear();
        for (uint32_t index = range.first; index < range.first + range.count; ++index)
        {
            const PlannedBarrier& barrier = this->compiled.barriers[index];
            this->transitions.push_back(
                {.texture = this->resolved_textures[barrier.resource.index], .after = barrier.after});
        }
        commands.ResourceBarriers(this->transitions);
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
