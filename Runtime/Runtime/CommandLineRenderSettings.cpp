#include "Runtime/CommandLineArguments.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <iterator>

namespace SDEngine
{
    namespace
    {
        Result<void, std::string> ApplyDrawMode(ParseState& state, std::string_view value)
        {
            if (value == "shaded")
            {
                state.options.draw_mode = RenderPipeline::DrawMode::Shaded;
            }
            else if (value == "wireframe")
            {
                state.options.draw_mode = RenderPipeline::DrawMode::Wireframe;
            }
            else if (value == "shaded-wireframe")
            {
                state.options.draw_mode = RenderPipeline::DrawMode::ShadedWireframe;
            }
            else
            {
                return std::unexpected(
                    std::format("--draw-mode の値が shaded、wireframe、shaded-wireframe のどれでもない: {}", value));
            }
            return {};
        }

        Result<void, std::string> ApplyDebugView(ParseState& state, std::string_view value)
        {
            struct DebugViewName
            {
                std::string_view name;
                RenderPipeline::DebugViewMode mode;
            };
            static constexpr std::array<DebugViewName, 10> NAMES = {{
                {"none", RenderPipeline::DebugViewMode::None},
                {"albedo", RenderPipeline::DebugViewMode::Albedo},
                {"normal", RenderPipeline::DebugViewMode::Normal},
                {"smoothness", RenderPipeline::DebugViewMode::Smoothness},
                {"metallic", RenderPipeline::DebugViewMode::Metallic},
                {"ambient-occlusion", RenderPipeline::DebugViewMode::AmbientOcclusion},
                {"lighting-only", RenderPipeline::DebugViewMode::LightingOnly},
                {"shadow-cascades", RenderPipeline::DebugViewMode::ShadowCascades},
                {"motion-vectors", RenderPipeline::DebugViewMode::MotionVectors},
                {"taa-history-rejection", RenderPipeline::DebugViewMode::TaaHistoryRejection},
            }};
            const auto found = std::ranges::find(NAMES, value, &DebugViewName::name);
            if (found == NAMES.end())
            {
                return std::unexpected(std::format(
                    "--debug-view の値が none、albedo、normal、smoothness、metallic、ambient-occlusion、"
                    "lighting-only、shadow-cascades、motion-vectors、taa-history-rejection のどれでもない: {}",
                    value));
            }
            state.options.debug_view_mode = found->mode;
            return {};
        }

        Result<void, std::string> ApplyUpscaler(ParseState& state, std::string_view value)
        {
            struct UpscalerName
            {
                std::string_view name;
                RenderPipeline::UpscalerKind kind;
            };
            static constexpr std::array<UpscalerName, 4> NAMES = {{
                {"taau", RenderPipeline::UpscalerKind::TemporalAntiAliasingUpscale},
                {"fsr", RenderPipeline::UpscalerKind::Fsr},
                {"dlss", RenderPipeline::UpscalerKind::Dlss},
                {"xess", RenderPipeline::UpscalerKind::Xess},
            }};
            const auto found = std::ranges::find(NAMES, value, &UpscalerName::name);
            if (found == NAMES.end())
            {
                return std::unexpected(
                    std::format("--upscaler の値が taau、fsr、dlss、xess のどれでもない: {}", value));
            }
            state.options.upscaler = found->kind;
            return {};
        }

        Result<void, std::string> ApplyRenderScale(ParseState& state, std::string_view value)
        {
            if (const auto applied = ApplyVariantSetting(state.options, "render-scale", value); !applied)
            {
                return std::unexpected(std::format("--render-scale: {}", applied.error()));
            }
            return {};
        }

        Result<void, std::string> ApplyBarrierMode(ParseState& state, std::string_view value)
        {
            if (const auto applied = ApplyVariantSetting(state.options, "barrier-mode", value); !applied)
            {
                return std::unexpected(std::format("--barrier-mode: {}", applied.error()));
            }
            return {};
        }

        Result<void, std::string> ApplyAsyncCompute(ParseState& state, std::string_view value)
        {
            if (const auto applied = ApplyVariantSetting(state.options, "async-compute", value); !applied)
            {
                return std::unexpected(std::format("--async-compute: {}", applied.error()));
            }
            return {};
        }

        Result<void, std::string> ApplySurfaceCacheTrace(ParseState& state, std::string_view value)
        {
            if (const auto applied = ApplyVariantSetting(state.options, "surface-cache-trace", value); !applied)
            {
                return std::unexpected(std::format("--surface-cache-trace: {}", applied.error()));
            }
            return {};
        }

        Result<void, std::string> ApplyCompareVariants(ParseState& state, std::string_view value)
        {
            const size_t equal = value.find('=');
            const size_t comma = value.find(',');
            if (equal == std::string_view::npos || comma == std::string_view::npos || comma < equal || equal == 0 ||
                comma == equal + 1 || comma + 1 >= value.size())
            {
                return std::unexpected(
                    std::format("--compare-variants の値が <設定>=<値A>,<値B> の形でない: {}", value));
            }
            VariantComparisonRequest request{.setting = std::string(value.substr(0, equal)),
                                             .value_a = std::string(value.substr(equal + 1, comma - equal - 1)),
                                             .value_b = std::string(value.substr(comma + 1))};
            // 値を、起動の引数と同じ関数で確かめる（知らない設定や値は、描く前に止める）。
            CommandLineOptions probe;
            for (const std::string& variant : {request.value_a, request.value_b})
            {
                if (const auto applied = ApplyVariantSetting(probe, request.setting, variant); !applied)
                {
                    return std::unexpected(std::format("--compare-variants: {}", applied.error()));
                }
            }
            state.options.compare_variants = std::move(request);
            return {};
        }

        Result<void, std::string> ApplyVariantTolerance(ParseState& state, std::string_view value)
        {
            state.options.variant_tolerance = std::string(value);
            return {};
        }

        Result<void, std::string> ApplyVariantRepeat(ParseState& state, std::string_view value)
        {
            uint32_t number = 0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (error != std::errc() || end != value.data() + value.size() || number < 1)
            {
                return std::unexpected(std::format("--variant-repeat の値が 1 以上の整数でない: {}", value));
            }
            state.options.variant_repeat = number;
            state.has_variant_repeat = true;
            return {};
        }

        constexpr ValueArgument ARGUMENTS[] = {
            {"--draw-mode", ApplyDrawMode},
            {"--debug-view", ApplyDebugView},
            {"--upscaler", ApplyUpscaler},
            {"--render-scale", ApplyRenderScale},
            {"--barrier-mode", ApplyBarrierMode},
            {"--async-compute", ApplyAsyncCompute},
            {"--surface-cache-trace", ApplySurfaceCacheTrace},
            {"--compare-variants", ApplyCompareVariants},
            {"--variant-tolerance", ApplyVariantTolerance},
            {"--variant-repeat", ApplyVariantRepeat},
            {"--visual-item", StorePath<&CommandLineOptions::visual_item>},
            {"--visual-images", StorePath<&CommandLineOptions::visual_images>},
        };
    }

    const ValueArgument* FindRenderSettingArgument(std::string_view name)
    {
        const auto* const found = std::ranges::find(ARGUMENTS, name, &ValueArgument::name);
        return found == std::end(ARGUMENTS) ? nullptr : found;
    }
}
