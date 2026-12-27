#include "pch.h"
#include "Scene/SystemSchedule.h"

#include <ranges>
#include <set>
#include <tuple>

#include "Core/StringHash.h"

namespace SDEngine::Scene
{
    namespace
    {
        ScheduleError MakeError(ScheduleError::Kind kind, std::string system, std::string target, std::string message)
        {
            return ScheduleError{kind, std::move(system), std::move(target), std::move(message)};
        }

        // 全段階の表を見て、名前の重複と、指定先の有無と段階の食い違いを調べる。
        std::optional<ScheduleError> Validate(std::span<const SystemDesc> systems)
        {
            std::unordered_map<std::string, FrameTiming, StringHash, std::equal_to<>> timings;
            for (const SystemDesc& desc : systems)
            {
                if (!timings.emplace(desc.name, desc.timing).second)
                {
                    return MakeError(ScheduleError::Kind::DuplicateName, desc.name, "",
                                     std::format("システム名 {} が 2 回登録されている", desc.name));
                }
            }
            for (const SystemDesc& desc : systems)
            {
                for (const auto* targets : {&desc.before, &desc.after})
                {
                    for (const std::string& target : *targets)
                    {
                        const auto found = timings.find(target);
                        if (found == timings.end())
                        {
                            return MakeError(
                                ScheduleError::Kind::MissingTarget, desc.name, target,
                                std::format("システム {} が指定した {} が登録されていない", desc.name, target));
                        }
                        if (found->second != desc.timing)
                        {
                            return MakeError(
                                ScheduleError::Kind::TargetInOtherStage, desc.name, target,
                                std::format("システム {} が、別の段階の {} を指定している", desc.name, target));
                        }
                    }
                }
            }
            return std::nullopt;
        }

        // 1 つの段階を、前後の指定で並べる。順番が決まらない候補は、名前の辞書順で先に取る。
        // runs_first のシステムは、ほかの候補より先に取る。runs_last
        // のシステムは、ほかに取れるものが無くなってから取る。
        Result<std::vector<SystemDesc>, ScheduleError> SortStage(std::vector<const SystemDesc*> nodes)
        {
            std::ranges::sort(nodes, {}, [](const SystemDesc* desc) {
                return std::tuple(!desc->runs_first, desc->runs_last, std::string_view(desc->name));
            });
            std::unordered_map<std::string, uint32_t, StringHash, std::equal_to<>> indices;
            for (const auto& [index, desc] : std::views::enumerate(nodes))
            {
                indices.emplace(desc->name, static_cast<uint32_t>(index));
            }

            const uint32_t count = static_cast<uint32_t>(nodes.size());
            std::vector<std::vector<uint32_t>> successors(count);
            std::vector<std::vector<uint32_t>> predecessors(count);
            std::vector<uint32_t> in_degree(count, 0);
            const auto add_edge = [&](uint32_t from, uint32_t to) {
                successors[from].push_back(to);
                predecessors[to].push_back(from);
                ++in_degree[to];
            };
            for (const auto& [index, desc] : std::views::enumerate(nodes))
            {
                const uint32_t self = static_cast<uint32_t>(index);
                for (const std::string& target : desc->after)
                {
                    add_edge(indices.find(target)->second, self);
                }
                for (const std::string& target : desc->before)
                {
                    add_edge(self, indices.find(target)->second);
                }
            }

            // 添字は (runs_first でない, runs_last, 名前) の順なので、添字の最小が先に取る候補。
            std::set<uint32_t> ready;
            for (uint32_t index = 0; index < count; ++index)
            {
                if (in_degree[index] == 0)
                {
                    ready.insert(index);
                }
            }
            std::vector<SystemDesc> sorted;
            sorted.reserve(count);
            while (!ready.empty())
            {
                const uint32_t index = *ready.begin();
                ready.erase(ready.begin());
                sorted.push_back(*nodes[index]);
                for (const uint32_t next : successors[index])
                {
                    if (--in_degree[next] == 0)
                    {
                        ready.insert(next);
                    }
                }
            }

            if (sorted.size() != count)
            {
                // 取り出せなかった（入る辺が残った）ものが、循環とそれに引きずられたもの。
                std::string members;
                std::optional<uint32_t> first;
                for (uint32_t index = 0; index < count; ++index)
                {
                    if (in_degree[index] != 0)
                    {
                        first = first.value_or(index);
                        members += members.empty() ? nodes[index]->name : ", " + nodes[index]->name;
                    }
                }
                std::string target;
                for (const uint32_t predecessor : predecessors[*first])
                {
                    if (in_degree[predecessor] != 0)
                    {
                        target = nodes[predecessor]->name;
                        break;
                    }
                }
                return std::unexpected(MakeError(ScheduleError::Kind::Cycle, nodes[*first]->name, target,
                                                 std::format("前後の指定が循環している: {}", members)));
            }
            return sorted;
        }
    }

    std::span<const SystemDesc> SystemSchedule::GetSystems(FrameTiming timing) const
    {
        return this->stages[static_cast<uint32_t>(timing)];
    }

    std::vector<std::string> SystemSchedule::GetOrder(FrameTiming timing) const
    {
        std::vector<std::string> names;
        for (const SystemDesc& desc : this->GetSystems(timing))
        {
            names.push_back(desc.name);
        }
        return names;
    }

    Result<SystemSchedule, ScheduleError> BuildSchedule(std::span<const SystemDesc> systems)
    {
        if (auto error = Validate(systems))
        {
            return std::unexpected(std::move(*error));
        }

        SystemSchedule schedule;
        for (uint32_t stage = 0; stage < FRAME_TIMING_COUNT; ++stage)
        {
            std::vector<const SystemDesc*> nodes;
            for (const SystemDesc& desc : systems)
            {
                if (static_cast<uint32_t>(desc.timing) == stage)
                {
                    nodes.push_back(&desc);
                }
            }
            auto sorted = SortStage(std::move(nodes));
            if (!sorted)
            {
                return std::unexpected(std::move(sorted.error()));
            }
            schedule.stages[stage] = std::move(*sorted);
        }
        return schedule;
    }
}
