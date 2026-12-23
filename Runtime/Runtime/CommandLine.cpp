#include "Runtime/CommandLine.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>
#include <utility>

#include "Runtime/CommandLineArguments.h"

namespace SDEngine
{
    namespace
    {
        struct FlagArgument
        {
            std::string_view name;
            bool CommandLineOptions::* member;
        };

        constexpr FlagArgument FLAGS[] = {
            {"--debug-layer", &CommandLineOptions::debug_layer},
            {"--gpu-validation", &CommandLineOptions::gpu_validation},
            {"--capture-lockstep", &CommandLineOptions::capture_lockstep},
            {"--path-tracer-display", &CommandLineOptions::path_tracer_display},
            {"--pix", &CommandLineOptions::pix},
            {"--pix-capture", &CommandLineOptions::pix_capture},
            {"--null-render", &CommandLineOptions::null_render},
            {"--no-embed", &CommandLineOptions::no_embed},
            {"--print-environment", &CommandLineOptions::print_environment},
            {"--test-mode", &CommandLineOptions::test_mode},
            {"--debug-overlay", &CommandLineOptions::debug_overlay},
            {"--count-allocations", &CommandLineOptions::count_allocations},
            {"--play", &CommandLineOptions::play},
            {"--no-exit-on-disconnect", &CommandLineOptions::no_exit_on_disconnect},
        };
    }

    Result<void, std::string> ApplyVariantSetting(CommandLineOptions& options, std::string_view setting,
                                                  std::string_view value)
    {
        if (setting == "barrier-mode")
        {
            if (value == "legacy")
            {
                options.barrier_mode = RenderHardwareInterface::BarrierMode::Legacy;
                return {};
            }
            if (value == "enhanced")
            {
                options.barrier_mode = RenderHardwareInterface::BarrierMode::Enhanced;
                return {};
            }
            return std::unexpected(std::format("barrier-mode の値が legacy か enhanced でない: {}", value));
        }
        if (setting == "async-compute")
        {
            if (value == "on" || value == "off")
            {
                options.async_compute = value == "on";
                return {};
            }
            return std::unexpected(std::format("async-compute の値が on か off でない: {}", value));
        }
        if (setting == "surface-cache-trace")
        {
            if (value == "ray-query")
            {
                options.surface_cache_trace = RenderPipeline::SurfaceCacheTraceMode::RayQuery;
                return {};
            }
            if (value == "ser")
            {
                options.surface_cache_trace = RenderPipeline::SurfaceCacheTraceMode::ShaderExecutionReordering;
                return {};
            }
            return std::unexpected(std::format("surface-cache-trace の値が ray-query か ser でない: {}", value));
        }
        if (setting == "render-scale")
        {
            float scale = 0.0f;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), scale);
            // 0 より大きく 1 以下（NaN は比較が偽になるので弾かれる）。
            if (error != std::errc() || end != value.data() + value.size() || !(scale > 0.0f && scale <= 1.0f))
            {
                return std::unexpected(std::format("render-scale の値が 0 より大きく 1 以下の数でない: {}", value));
            }
            options.render_scale = scale;
            return {};
        }
        return std::unexpected(std::format("知らない設定: {}", setting));
    }

    Result<CommandLineOptions, std::string> ParseCommandLine(std::span<const std::string_view> arguments)
    {
        ParseState state;
        for (uint32_t index = 0; index < arguments.size(); ++index)
        {
            const std::string_view argument = arguments[index];
            if (const auto* const flag = std::ranges::find(FLAGS, argument, &FlagArgument::name);
                flag != std::end(FLAGS))
            {
                state.options.*(flag->member) = true;
                continue;
            }
            const ValueArgument* entry = FindSceneArgument(argument);
            if (entry == nullptr)
            {
                entry = FindRenderSettingArgument(argument);
            }
            if (entry == nullptr)
            {
                entry = FindProcessArgument(argument);
            }
            if (entry == nullptr)
            {
                return std::unexpected(std::format("知らない引数: {}", argument));
            }
            const bool has_value = index + 1 < arguments.size() && !(entry->rule == ValueRule::EmptyBeforeOption &&
                                                                     arguments[index + 1].starts_with("--"));
            if (!has_value && entry->rule == ValueRule::Required)
            {
                return std::unexpected(std::format("{} に値が無い", argument));
            }
            const std::string_view value = has_value ? arguments[++index] : std::string_view();
            if (const auto applied = entry->apply(state, value); !applied)
            {
                return std::unexpected(applied.error());
            }
        }
        if (const auto valid = CheckCombinations(state); !valid)
        {
            return std::unexpected(valid.error());
        }
        return std::move(state.options);
    }
}
