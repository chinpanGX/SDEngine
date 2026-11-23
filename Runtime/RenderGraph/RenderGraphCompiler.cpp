#include "pch.h"

#include <ranges>

#include "RenderGraph/RenderGraphCompiler.h"

#include "Core/Assert.h"

namespace SDEngine::RenderGraph::Detail
{
    namespace
    {
        constexpr uint32_t NO_WRITER = 0xFFFFFFFFu;
        // 取り込んだリソースは、グラフの外で書かれている扱い（依存は作らない）。
        constexpr uint32_t EXTERNAL_WRITER = 0xFFFFFFFEu;

        void AddDependency(CompiledGraph& compiled, size_t first_dependency, uint32_t pass_index, uint32_t writer)
        {
            const bool is_known = std::ranges::any_of(
                std::span<const PassDependency>(compiled.dependencies).subspan(first_dependency),
                [writer](const PassDependency& dependency) { return dependency.depends_on == writer; });
            if (!is_known)
            {
                compiled.dependencies.push_back({.pass = pass_index, .depends_on = writer});
            }
        }
    }

    void BuildExecutionOrder(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                             CompiledGraph& compiled)
    {
        const auto pass_count = static_cast<uint32_t>(passes.size());
        compiled.pass_order.clear();
        compiled.dependencies.clear();
        compiled.scratch_last_writer.assign(resources.size(), NO_WRITER);
        for (uint32_t resource_index = 0; resource_index < resources.size(); ++resource_index)
        {
            if (resources[resource_index].is_imported)
            {
                compiled.scratch_last_writer[resource_index] = EXTERNAL_WRITER;
            }
        }

        for (uint32_t pass_index = 0; pass_index < pass_count; ++pass_index)
        {
            compiled.pass_order.push_back(pass_index);
            const RenderPass& pass = passes[pass_index];
            const size_t first_dependency = compiled.dependencies.size();
            for (const ResourceUse& use : pass.reads)
            {
                const uint32_t writer = compiled.scratch_last_writer[use.handle.index];
                Check(writer != NO_WRITER, "まだどのパスも書いていないリソースを読む宣言");
                if (writer == EXTERNAL_WRITER)
                {
                    continue;
                }
                AddDependency(compiled, first_dependency, pass_index, writer);
            }
            for (const ResourceUse& use : pass.writes)
            {
                // 同じリソースへ続けて書くパスは、書いた順を保つため、前の書き手にも依存する（書いたあとの書き）。
                // 前の書き手を、根から逆にたどるカリングで落とさないためでもある。
                const uint32_t previous_writer = compiled.scratch_last_writer[use.handle.index];
                if (previous_writer != NO_WRITER && previous_writer != EXTERNAL_WRITER && previous_writer != pass_index)
                {
                    AddDependency(compiled, first_dependency, pass_index, previous_writer);
                }
                // 取り込んだリソースは、書いたパスがあっても、最初から書かれている扱いのまま。
                if (previous_writer != EXTERNAL_WRITER)
                {
                    compiled.scratch_last_writer[use.handle.index] = pass_index;
                }
            }
        }
    }

    void CullPasses(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                    CompiledGraph& compiled)
    {
        const auto pass_count = static_cast<uint32_t>(passes.size());
        compiled.pass_culled.assign(pass_count, 1);
        // 依存は前のパスにだけ向き、pass の昇順に並んでいる。後ろのパスから見ていけば、根からの到達を 1
        // 回で決められる。
        size_t dependency_end = compiled.dependencies.size();
        for (uint32_t pass_index = pass_count; pass_index-- > 0;)
        {
            const RenderPass& pass = passes[pass_index];
            if (pass.is_root || !pass.allow_culling)
            {
                compiled.pass_culled[pass_index] = 0;
            }
            // pass_index の依存は、dependencies の末尾側にまとまっている。
            size_t dependency_begin = dependency_end;
            while (dependency_begin > 0 && compiled.dependencies[dependency_begin - 1].pass == pass_index)
            {
                --dependency_begin;
            }
            if (compiled.pass_culled[pass_index] == 0)
            {
                for (size_t index = dependency_begin; index < dependency_end; ++index)
                {
                    compiled.pass_culled[compiled.dependencies[index].depends_on] = 0;
                }
            }
            dependency_end = dependency_begin;
        }

        std::erase_if(compiled.pass_order,
                      [&compiled](uint32_t pass_index) { return compiled.pass_culled[pass_index] != 0; });

        compiled.scratch_resource_live.assign(resources.size(), 0);
        for (const uint32_t pass_index : compiled.pass_order)
        {
            const RenderPass& pass = passes[pass_index];
            for (const ResourceUse& use : pass.reads)
            {
                compiled.scratch_resource_live[use.handle.index] = 1;
            }
            for (const ResourceUse& use : pass.writes)
            {
                compiled.scratch_resource_live[use.handle.index] = 1;
            }
            for (const TextureHandle handle : pass.creates)
            {
                compiled.scratch_resource_live[handle.index] = 1;
            }
        }
    }

    void ComputeLifetimes(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                          CompiledGraph& compiled)
    {
        compiled.scratch_resource_lifetimes.assign(resources.size(), {});
        const auto touch = [&compiled](TextureHandle handle, uint32_t position) {
            TransientLifetime& lifetime = compiled.scratch_resource_lifetimes[handle.index];
            if (!lifetime.IsUsed())
            {
                lifetime.first = position;
            }
            // pass_order は昇順に回すので、最後に触れた位置がそのまま last になる。
            lifetime.last = position;
        };
        for (const auto& [position, pass_index] : std::views::enumerate(compiled.pass_order))
        {
            const RenderPass& pass = passes[pass_index];
            const auto pass_position = static_cast<uint32_t>(position);
            for (const TextureHandle handle : pass.creates)
            {
                touch(handle, pass_position);
            }
            for (const ResourceUse& use : pass.reads)
            {
                touch(use.handle, pass_position);
            }
            for (const ResourceUse& use : pass.writes)
            {
                touch(use.handle, pass_position);
            }
        }
    }

    void PlanBarriers(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                      CompiledGraph& compiled)
    {
        using RenderHardwareInterface::ResourceState;

        compiled.barriers.clear();
        compiled.pass_barrier_ranges.clear();
        compiled.final_barrier_range = {};
        compiled.scratch_state.resize(resources.size());
        compiled.scratch_pass_state.resize(resources.size());
        compiled.scratch_pass_stamp.assign(resources.size(), 0);
        for (uint32_t resource_index = 0; resource_index < resources.size(); ++resource_index)
        {
            const ResourceRecord& record = resources[resource_index];
            compiled.scratch_state[resource_index] =
                record.is_imported ? record.initial_state : TRANSIENT_INITIAL_STATE;
        }

        const auto plan_use = [&compiled](const ResourceUse& use, uint32_t stamp) {
            const uint32_t resource_index = use.handle.index;
            const ResourceState required = ToResourceState(use.access);
            if (compiled.scratch_pass_stamp[resource_index] == stamp)
            {
                Check(compiled.scratch_pass_state[resource_index] == required,
                      "1 つのパスの中で、同じリソースを違う使い方で宣言した");
                return;
            }
            compiled.scratch_pass_stamp[resource_index] = stamp;
            compiled.scratch_pass_state[resource_index] = required;
            if (compiled.scratch_state[resource_index] != required)
            {
                compiled.barriers.push_back(
                    {.resource = use.handle, .before = compiled.scratch_state[resource_index], .after = required});
                compiled.scratch_state[resource_index] = required;
            }
        };

        uint32_t stamp = 0;
        for (const uint32_t pass_index : compiled.pass_order)
        {
            ++stamp;
            const auto first = static_cast<uint32_t>(compiled.barriers.size());
            for (const ResourceUse& use : passes[pass_index].reads)
            {
                plan_use(use, stamp);
            }
            for (const ResourceUse& use : passes[pass_index].writes)
            {
                plan_use(use, stamp);
            }
            compiled.pass_barrier_ranges.push_back(
                {.first = first, .count = static_cast<uint32_t>(compiled.barriers.size()) - first});
        }

        const auto final_first = static_cast<uint32_t>(compiled.barriers.size());
        for (uint32_t resource_index = 0; resource_index < resources.size(); ++resource_index)
        {
            const ResourceRecord& record = resources[resource_index];
            // トランジェントは、プールが次のフレームにそのまま使うので、作ったときの状態へ戻す。
            const ResourceState end_state = record.is_imported ? record.final_state : TRANSIENT_INITIAL_STATE;
            if (compiled.scratch_state[resource_index] != end_state)
            {
                compiled.barriers.push_back({.resource = TextureHandle{.index = resource_index},
                                             .before = compiled.scratch_state[resource_index],
                                             .after = end_state});
            }
        }
        compiled.final_barrier_range = {.first = final_first,
                                        .count = static_cast<uint32_t>(compiled.barriers.size()) - final_first};
    }

    uint32_t CountEmittedBarriers(const CompiledGraph& compiled, RenderHardwareInterface::BarrierMode mode) noexcept
    {
        uint32_t count = 0;
        for (const PlannedBarrier& barrier : compiled.barriers)
        {
            if (RenderHardwareInterface::ToD3D12State(barrier.before) ==
                RenderHardwareInterface::ToD3D12State(barrier.after))
            {
                continue;
            }
            if (mode == RenderHardwareInterface::BarrierMode::Enhanced &&
                RenderHardwareInterface::ToEnhancedBarrier(barrier.before) ==
                    RenderHardwareInterface::ToEnhancedBarrier(barrier.after))
            {
                continue;
            }
            ++count;
        }
        return count;
    }
}
