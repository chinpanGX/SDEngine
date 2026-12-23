#include "Runtime/CommandLineArguments.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <iterator>

namespace SDEngine
{
    namespace
    {
        bool ParseNumber(std::string_view text, uint32_t& number)
        {
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
            return error == std::errc() && end == text.data() + text.size();
        }

        // 幅も高さも 1 以上にする（0 の描画先は作れないため）。
        std::optional<Resolution> ParseResolution(std::string_view text)
        {
            const auto separator = text.find('x');
            Resolution resolution;
            if (separator == std::string_view::npos || !ParseNumber(text.substr(0, separator), resolution.width) ||
                !ParseNumber(text.substr(separator + 1), resolution.height) || resolution.width == 0 ||
                resolution.height == 0)
            {
                return std::nullopt;
            }
            return resolution;
        }

        // `,` 区切りのちょうど 3 つの数（--camera-motion）。
        std::optional<std::array<float, 3>> ParseVector3(std::string_view text)
        {
            std::array<float, 3> values{};
            const uint32_t component_count = static_cast<uint32_t>(values.size());
            for (uint32_t component = 0; component < component_count; ++component)
            {
                const auto separator = text.find(',');
                const bool is_last = component + 1 == component_count;
                if (is_last != (separator == std::string_view::npos))
                {
                    return std::nullopt;
                }
                const std::string_view part = text.substr(0, separator);
                const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), values[component]);
                if (error != std::errc() || end != part.data() + part.size())
                {
                    return std::nullopt;
                }
                text = is_last ? std::string_view() : text.substr(separator + 1);
            }
            return values;
        }

        // --spp と --seed。spp が 0 だと、収束の判定が最初から真になり、何も描かないので、minimum で断る。
        Result<void, std::string> StorePathTracerNumber(std::string_view argument, std::string_view value,
                                                        uint32_t minimum, uint32_t& target)
        {
            uint32_t number = 0;
            if (!ParseNumber(value, number) || number < minimum)
            {
                return std::unexpected(std::format("{} の値が正しい数でない: {}", argument, value));
            }
            target = number;
            return {};
        }

        Result<void, std::string> ApplyScene(ParseState& state, std::string_view value)
        {
            state.options.scene = std::string(value);
            return {};
        }

        Result<void, std::string> ApplyFrames(ParseState& state, std::string_view value)
        {
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), state.options.frame_count);
            if (error != std::errc() || end != value.data() + value.size())
            {
                return std::unexpected(std::format("--frames の値が数でない: {}", value));
            }
            return {};
        }

        Result<void, std::string> ApplyCaptureTexture(ParseState& state, std::string_view value)
        {
            if (value != "MotionVectors")
            {
                return std::unexpected(std::format("--capture-texture の名前を知らない: {}", value));
            }
            state.options.capture_texture = std::string(value);
            return {};
        }

        Result<void, std::string> ApplyResolution(ParseState& state, std::string_view value)
        {
            const auto resolution = ParseResolution(value);
            if (!resolution)
            {
                return std::unexpected(std::format("--resolution の値が <幅>x<高さ> の形でない: {}", value));
            }
            state.options.resolution = *resolution;
            return {};
        }

        Result<void, std::string> ApplyAnimationTime(ParseState& state, std::string_view value)
        {
            double seconds = 0.0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), seconds);
            if (error != std::errc() || end != value.data() + value.size())
            {
                return std::unexpected(std::format("--animation-time の値が数でない: {}", value));
            }
            state.options.animation_time = seconds;
            return {};
        }

        Result<void, std::string> ApplyFixedDelta(ParseState& state, std::string_view value)
        {
            double seconds = 0.0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), seconds);
            if (error != std::errc() || end != value.data() + value.size())
            {
                return std::unexpected(std::format("--fixed-delta の値が数でない: {}", value));
            }
            state.options.fixed_delta = seconds;
            return {};
        }

        Result<void, std::string> ApplyDayLength(ParseState& state, std::string_view value)
        {
            double seconds = 0.0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), seconds);
            if (error != std::errc() || end != value.data() + value.size() || !(seconds > 0.0) ||
                !std::isfinite(seconds))
            {
                return std::unexpected(std::format("--day-length の値が正の数でない: {}", value));
            }
            state.options.day_length = seconds;
            return {};
        }

        Result<void, std::string> ApplyTimeOfDay(ParseState& state, std::string_view value)
        {
            double time = 0.0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), time);
            if (error != std::errc() || end != value.data() + value.size() || !std::isfinite(time) || time < 0.0 ||
                time > 1.0)
            {
                return std::unexpected(std::format("--time-of-day の値が 0〜1 の数でない: {}", value));
            }
            state.options.fixed_time_of_day = time;
            return {};
        }

        Result<void, std::string> ApplyCameraMotion(ParseState& state, std::string_view value)
        {
            const auto motion = ParseVector3(value);
            if (!motion)
            {
                return std::unexpected(std::format("--camera-motion は <x>,<y>,<z> の数で書く: {}", value));
            }
            state.options.camera_motion = *motion;
            return {};
        }

        Result<void, std::string> ApplyIndirectDiffuseFrames(ParseState& state, std::string_view value)
        {
            uint32_t frames = 0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), frames);
            if (error != std::errc() || end != value.data() + value.size() || frames == 0)
            {
                return std::unexpected(std::format("--indirect-diffuse-frames の値が 1 以上の整数でない: {}", value));
            }
            state.options.indirect_diffuse_frames = frames;
            return {};
        }

        Result<void, std::string> ApplyPathTracer(ParseState& state, std::string_view value)
        {
            if (value != "all" && value != "indirect-diffuse")
            {
                return std::unexpected(std::format("--path-tracer の値は all か indirect-diffuse: {}", value));
            }
            state.options.path_tracer = std::string(value);
            return {};
        }

        Result<void, std::string> ApplySpp(ParseState& state, std::string_view value)
        {
            return StorePathTracerNumber("--spp", value, 1, state.options.path_tracer_spp);
        }

        Result<void, std::string> ApplySeed(ParseState& state, std::string_view value)
        {
            return StorePathTracerNumber("--seed", value, 0, state.options.path_tracer_seed);
        }

        Result<void, std::string> ApplyEditorOverlay(ParseState& state, std::string_view value)
        {
            state.options.editor_overlay = true;
            // 値は省ける。あれば、`,` 区切りの GUID（選択アウトラインを描くエンティティ）。
            std::string_view rest = value;
            while (!rest.empty())
            {
                const auto separator = rest.find(',');
                const std::string_view text = rest.substr(0, separator);
                const auto guid = Guid::Parse(text);
                if (!guid)
                {
                    return std::unexpected(std::format("--editor-overlay の値が GUID の並びでない: {}", text));
                }
                state.options.overlay_selection.push_back(*guid);
                rest = separator == std::string_view::npos ? std::string_view() : rest.substr(separator + 1);
            }
            return {};
        }

        Result<void, std::string> ApplyDebugWidget(ParseState& state, std::string_view value)
        {
            // <パネル>/<ウィジェット>=<値>（何回でも）。パネルの名前は / を含むことがある（「Post / TAA」）ため、
            // = の前の最後の / で分ける。
            const auto equals = value.find('=');
            const auto slash = equals != std::string_view::npos ? value.rfind('/', equals) : std::string_view::npos;
            if (slash == std::string_view::npos)
            {
                return std::unexpected("--debug-widget は <パネル>/<ウィジェット>=<値> の形で書く");
            }
            state.options.debug_widgets.push_back({std::string(value.substr(0, slash)),
                                                   std::string(value.substr(slash + 1, equals - slash - 1)),
                                                   std::string(value.substr(equals + 1))});
            return {};
        }

        constexpr ValueArgument ARGUMENTS[] = {
            {"--scene", ApplyScene},
            {"--scene-file", StorePath<&CommandLineOptions::scene_file>},
            {"--frames", ApplyFrames},
            {"--capture", StorePath<&CommandLineOptions::capture_path>},
            {"--compare", StorePath<&CommandLineOptions::compare_path>},
            {"--capture-texture", ApplyCaptureTexture},
            {"--resolution", ApplyResolution},
            {"--animation-time", ApplyAnimationTime},
            {"--fixed-delta", ApplyFixedDelta},
            {"--day-length", ApplyDayLength},
            {"--time-of-day", ApplyTimeOfDay},
            {"--camera-motion", ApplyCameraMotion},
            {"--indirect-diffuse-frames", ApplyIndirectDiffuseFrames},
            {"--path-tracer", ApplyPathTracer},
            {"--spp", ApplySpp},
            {"--seed", ApplySeed},
            {"--render-pipeline-asset", StorePath<&CommandLineOptions::render_pipeline_asset>},
            {"--volume-profile", StorePath<&CommandLineOptions::volume_profile>},
            {"--pass-timings", StorePath<&CommandLineOptions::pass_timings_path>},
            {"--report-exposure", StorePath<&CommandLineOptions::report_exposure_path>},
            {"--frame-stats", StorePath<&CommandLineOptions::frame_stats_path>},
            {"--dump-render-graph", StorePath<&CommandLineOptions::dump_render_graph_path>},
            {"--editor-overlay", ApplyEditorOverlay, ValueRule::EmptyBeforeOption},
            {"--debug-widget", ApplyDebugWidget, ValueRule::EmptyAtEnd},
        };
    }

    const ValueArgument* FindSceneArgument(std::string_view name)
    {
        const auto* const found = std::ranges::find(ARGUMENTS, name, &ValueArgument::name);
        return found == std::end(ARGUMENTS) ? nullptr : found;
    }
}
