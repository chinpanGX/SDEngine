#include "pch.h"

#include "RenderGraph/RenderGraphSnapshotJson.h"

namespace SDEngine::RenderGraph
{
    nlohmann::json ToJson(const RenderGraphSnapshot& snapshot)
    {
        nlohmann::json passes = nlohmann::json::array();
        for (const PassInfo& pass : snapshot.passes)
        {
            passes.push_back({{"name", pass.name},
                              {"order", pass.order},
                              {"queue", std::string(ToString(pass.queue))},
                              {"culled", pass.culled}});
        }
        nlohmann::json resources = nlohmann::json::array();
        for (const ResourceInfo& resource : snapshot.resources)
        {
            resources.push_back(
                {{"name", resource.name}, {"firstPass", resource.first_pass}, {"lastPass", resource.last_pass}});
        }
        nlohmann::json accesses = nlohmann::json::array();
        for (const AccessInfo& access : snapshot.accesses)
        {
            accesses.push_back(
                {{"pass", access.pass}, {"resource", access.resource}, {"kind", std::string(ToString(access.kind))}});
        }
        const bool is_enhanced = snapshot.barrier_mode == RenderHardwareInterface::BarrierMode::Enhanced;
        return {{"passes", std::move(passes)},
                {"resources", std::move(resources)},
                {"accesses", std::move(accesses)},
                {"barrierMode", is_enhanced ? "enhanced" : "legacy"},
                {"barrierCount", snapshot.barrier_count}};
    }
}
