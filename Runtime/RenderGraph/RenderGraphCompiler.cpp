#include "pch.h"

#include "RenderGraph/RenderGraphCompiler.h"

#include "Core/Assert.h"

namespace SDEngine::RenderGraph::Detail
{
    namespace
    {
        constexpr uint32_t NO_WRITER = 0xFFFFFFFFu;
        // 取り込んだリソースは、グラフの外で書かれている扱い（依存は作らない）。
        constexpr uint32_t EXTERNAL_WRITER = 0xFFFFFFFEu;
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
                const bool is_known = std::ranges::any_of(
                    std::span<const PassDependency>(compiled.dependencies).subspan(first_dependency),
                    [writer](const PassDependency& dependency) { return dependency.depends_on == writer; });
                if (!is_known)
                {
                    compiled.dependencies.push_back({.pass = pass_index, .depends_on = writer});
                }
            }
            for (const ResourceUse& use : pass.writes)
            {
                // 取り込んだリソースは、書いたパスがあっても、最初から書かれている扱いのまま。
                if (compiled.scratch_last_writer[use.handle.index] != EXTERNAL_WRITER)
                {
                    compiled.scratch_last_writer[use.handle.index] = pass_index;
                }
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
}
