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

        const auto plan_use = [&compiled, &resources](const ResourceUse& use, uint32_t stamp, QueueType queue) {
            const uint32_t resource_index = use.handle.index;
            if (resources[resource_index].kind == ResourceKind::AccelerationStructure)
            {
                // TLAS は状態を変えない。scratch_state は「構築のあと、まだ読みの前のバリアを出していない」の印に
                // 使う（UnorderedAccess が印）。構築のあとの最初の読みの前にだけ、UAV のバリアを 1 つ計画する。
                if (use.access == Access::AccelerationStructureWrite)
                {
                    compiled.scratch_state[resource_index] = ResourceState::UnorderedAccess;
                }
                else if (compiled.scratch_state[resource_index] == ResourceState::UnorderedAccess)
                {
                    compiled.barriers.push_back({.resource = use.handle,
                                                 .before = ResourceState::UnorderedAccess,
                                                 .after = ResourceState::UnorderedAccess});
                    compiled.scratch_state[resource_index] = ResourceState::Common;
                }
                return;
            }
            ResourceState required = ToResourceState(use.access);
            // Compute のキューは、ピクセルシェーダの読みの状態を受け付けないので、ピクセル以外の読みにする。
            if (queue == QueueType::Compute &&
                (required == ResourceState::PixelShaderResource || required == ResourceState::AllShaderResource))
            {
                required = ResourceState::NonPixelShaderResource;
            }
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
            const QueueType queue = compiled.pass_queue[pass_index];
            for (const ResourceUse& use : passes[pass_index].reads)
            {
                plan_use(use, stamp, queue);
            }
            for (const ResourceUse& use : passes[pass_index].writes)
            {
                plan_use(use, stamp, queue);
            }
            compiled.pass_barrier_ranges.push_back(
                {.first = first, .count = static_cast<uint32_t>(compiled.barriers.size()) - first});
        }

        const auto final_first = static_cast<uint32_t>(compiled.barriers.size());
        for (uint32_t resource_index = 0; resource_index < resources.size(); ++resource_index)
        {
            const ResourceRecord& record = resources[resource_index];
            if (record.kind == ResourceKind::AccelerationStructure)
            {
                continue;
            }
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

    void PlanQueueSyncs(std::span<const RenderPass> passes, std::span<const ResourceRecord> resources,
                        CompiledGraph& compiled, RenderHardwareInterface::BarrierMode mode)
    {
        compiled.queue_syncs.clear();
        if (std::ranges::find(compiled.pass_queue, QueueType::Compute) == compiled.pass_queue.end())
        {
            return;
        }

        using RenderHardwareInterface::ResourceState;
        constexpr int64_t NONE = -1;
        const auto queue_slot = [](QueueType queue) { return static_cast<size_t>(queue); };
        const auto other_queue = [](QueueType queue) {
            return queue == QueueType::Graphics ? QueueType::Compute : QueueType::Graphics;
        };
        // リソースとキューごとの、最後に使った位置。PlanBarriers が使い終えた scratch_pass_stamp を借りる。
        // 値は位置 + 1 で、0 は「まだ使っていない」。
        std::vector<uint32_t>& last_use = compiled.scratch_pass_stamp;
        last_use.assign(resources.size() * 2, 0);
        const auto last_use_position = [&](uint32_t resource_index, QueueType queue) {
            return static_cast<int64_t>(last_use[(resource_index * 2) + queue_slot(queue)]) - 1;
        };
        // リソースごとの、最後に書いた位置とキュー。依存の計算が使い終えた scratch_last_writer を借りる。
        // 値は (位置 + 1) * 2 + キューで、0 は「まだ書いていない」。
        std::vector<uint32_t>& last_write = compiled.scratch_last_writer;
        last_write.assign(resources.size(), 0);
        // 相手のキューが最後に書いた位置。相手が書いていなければ NONE。
        const auto last_write_position = [&](uint32_t resource_index, QueueType writer) {
            const uint32_t stamp = last_write[resource_index];
            return stamp != 0 && static_cast<QueueType>(stamp % 2) == writer ? static_cast<int64_t>(stamp / 2) - 1
                                                                             : NONE;
        };
        // Compute の読みと同時に出せる遷移か。Enhanced Barriers で、前後とも読みで、Layout が Compute のパスの読みと
        // 同じまま変わらないものだけ。Layout が変わらなければ、Compute のキューから見たリソースは変わらない。
        // 従来のバリアは状態そのものを変える。Compute のキューは、ピクセルシェーダの読みを含む状態を使えないので、
        // 重ねない。
        const uint32_t compute_read_layout =
            RenderHardwareInterface::ToEnhancedBarrier(ResourceState::NonPixelShaderResource).layout;
        const auto overlaps_compute_read = [&](const PlannedBarrier& barrier) {
            if (mode != RenderHardwareInterface::BarrierMode::Enhanced)
            {
                return false;
            }
            const auto before = RenderHardwareInterface::ToEnhancedBarrier(barrier.before);
            const auto after = RenderHardwareInterface::ToEnhancedBarrier(barrier.after);
            return !before.has_write_access && !after.has_write_access && before.layout == compute_read_layout &&
                   after.layout == compute_read_layout;
        };
        // Graphics が出すバリアとエイリアスは、Graphics のその位置での書きとして残す。あとの Compute のパスが、自分の
        // 位置にバリアが無くても、これを待つ。
        const auto record_graphics_write = [&](uint32_t resource_index, uint32_t position) {
            last_use[(resource_index * 2) + queue_slot(QueueType::Graphics)] = position + 1;
            last_write[resource_index] = ((position + 1) * 2) + static_cast<uint32_t>(queue_slot(QueueType::Graphics));
        };

        // キューごとの、最後に仕事をした位置、最後に読み書きを宣言しないパスを実行した位置、待ち終えた相手の位置。
        std::array<int64_t, 2> last_work = {NONE, NONE};
        std::array<int64_t, 2> last_undeclared = {NONE, NONE};
        std::array<int64_t, 2> waited = {NONE, NONE};

        const auto add_wait = [&](QueueType wait_queue, int64_t signal_position, uint32_t wait_position) {
            if (signal_position <= waited[queue_slot(wait_queue)])
            {
                return;
            }
            waited[queue_slot(wait_queue)] = signal_position;
            compiled.queue_syncs.push_back({.signal_queue = other_queue(wait_queue),
                                            .wait_queue = wait_queue,
                                            .signal_position = static_cast<uint32_t>(signal_position),
                                            .wait_position = wait_position});
        };

        for (const auto& [index, pass_index] : std::views::enumerate(compiled.pass_order))
        {
            const auto position = static_cast<uint32_t>(index);
            const RenderPass& pass = passes[pass_index];
            const QueueType queue = compiled.pass_queue[pass_index];
            const QueueType other = other_queue(queue);
            const bool undeclared = pass.reads.empty() && pass.writes.empty() && pass.creates.empty();

            // この位置のバリアとエイリアスは Graphics で出す。Compute が使っているリソースに触れるなら、Graphics が
            // Compute を待つ。
            const BarrierRange range = compiled.pass_barrier_ranges[position];
            int64_t graphics_needs_compute = NONE;
            for (uint32_t barrier_index = range.first; barrier_index < range.first + range.count; ++barrier_index)
            {
                const PlannedBarrier& barrier = compiled.barriers[barrier_index];
                // Compute の読みと同時に出せる遷移は、Compute が書いた分だけを待つ。ここで読みも待つと、同じリソースを
                // 読むだけの Graphics のパスが、Compute のパスと重ならない。
                if (overlaps_compute_read(barrier))
                {
                    graphics_needs_compute = std::max(graphics_needs_compute,
                                                      last_write_position(barrier.resource.index, QueueType::Compute));
                    continue;
                }
                graphics_needs_compute =
                    std::max(graphics_needs_compute, last_use_position(barrier.resource.index, QueueType::Compute));
                record_graphics_write(barrier.resource.index, position);
            }
            bool aliases = false;
            for (uint32_t resource_index = 0; resource_index < resources.size(); ++resource_index)
            {
                if (!resources[resource_index].is_imported && compiled.scratch_resource_live[resource_index] != 0 &&
                    compiled.scratch_resource_lifetimes[resource_index].first == position)
                {
                    aliases = true;
                    record_graphics_write(resource_index, position);
                }
            }
            if (aliases)
            {
                // エイリアスは、どのリソースとメモリを分けるかを見ないので、Compute のすべての仕事を待つ。
                graphics_needs_compute = std::max(graphics_needs_compute, last_work[queue_slot(QueueType::Compute)]);
            }
            const bool has_graphics_work = range.count != 0 || aliases;

            // このパスが待つ、別のキューの仕事の位置。読み書きを宣言しないパスは、前後の別のキューのパスと順番を守る。
            int64_t needs_other =
                std::max(last_undeclared[queue_slot(other)], undeclared ? last_work[queue_slot(other)] : NONE);
            // 読みは、別のキューの書きだけを待つ。両方のキューが同じリソースを読むだけなら、待たずに重ねる。
            for (const ResourceUse& use : pass.reads)
            {
                needs_other = std::max(needs_other, last_write_position(use.handle.index, other));
            }
            // 書きは、別のキューの読みも待つ。
            for (const ResourceUse& use : pass.writes)
            {
                needs_other = std::max(needs_other, last_use_position(use.handle.index, other));
            }

            if (queue == QueueType::Graphics)
            {
                add_wait(QueueType::Graphics, std::max(graphics_needs_compute, needs_other), position);
            }
            else
            {
                add_wait(QueueType::Graphics, graphics_needs_compute, position);
                // Graphics が出したこの位置のバリアとエイリアスを、Compute のパスより先に終える。
                add_wait(QueueType::Compute,
                         std::max(needs_other, has_graphics_work ? static_cast<int64_t>(position) : NONE), position);
            }

            for (const ResourceUse& use : pass.reads)
            {
                last_use[(use.handle.index * 2) + queue_slot(queue)] = position + 1;
            }
            for (const ResourceUse& use : pass.writes)
            {
                last_use[(use.handle.index * 2) + queue_slot(queue)] = position + 1;
                last_write[use.handle.index] = ((position + 1) * 2) + static_cast<uint32_t>(queue_slot(queue));
            }
            last_work[queue_slot(queue)] = position;
            if (has_graphics_work)
            {
                last_work[queue_slot(QueueType::Graphics)] = position;
            }
            if (undeclared)
            {
                last_undeclared[queue_slot(queue)] = position;
            }
        }

        // フレームの終わりの遷移の前に、Graphics が Compute のすべての仕事を待つ。
        add_wait(QueueType::Graphics, last_work[queue_slot(QueueType::Compute)],
                 static_cast<uint32_t>(compiled.pass_order.size()));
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
