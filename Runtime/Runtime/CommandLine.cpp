#include "Runtime/CommandLine.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <regex>

#include <nlohmann/json.hpp>

#include "Core/DebugPanel.h"
#include "EditorLink/FaultInjector.h"

namespace SDEngine
{
    namespace
    {
        std::optional<std::string_view> TakeValue(std::span<const std::string_view> arguments, uint32_t& index)
        {
            if (index + 1 >= arguments.size())
            {
                return std::nullopt;
            }
            ++index;
            return arguments[index];
        }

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

    namespace
    {
        // --run-tests は、テストだけを実行して終える。ほかの実行の種類とは一緒に使えない。
        Result<void, std::string> CheckRunTestsArguments(const CommandLineOptions& options)
        {
            if (!options.run_tests)
            {
                if (options.test_results_path || options.test_filter)
                {
                    return std::unexpected("--test-results と --test-filter は --run-tests と一緒に使う");
                }
                return {};
            }
            if (!options.test_results_path)
            {
                return std::unexpected("--run-tests には --test-results が要る");
            }
            if (!options.project_dir)
            {
                return std::unexpected("--run-tests には --project-dir が要る");
            }
            const std::pair<bool, std::string_view> exclusives[] = {
                {options.scene.has_value(), "--scene"},
                {options.editor_endpoint.has_value(), "--editor"},
                {options.visual_item.has_value(), "--visual-item"},
                {options.print_environment, "--print-environment"},
                {!options.emit_protocol_directory.empty(), "--emit-protocol"},
                {options.emit_script_schema_path.has_value(), "--emit-script-schema"},
                {options.dump_debug_overlay_path.has_value(), "--dump-debug-overlay"},
            };
            for (const auto& [used, name] : exclusives)
            {
                if (used)
                {
                    return std::unexpected(std::format("--run-tests は {} と一緒に使えない", name));
                }
            }
            return {};
        }
    }

    Result<CommandLineOptions, std::string> ParseCommandLine(std::span<const std::string_view> arguments)
    {
        CommandLineOptions options;
        // 既定と同じ 1 を渡したときも、組み合わせの検査で見分けるために持つ。
        bool has_variant_repeat = false;
        for (uint32_t index = 0; index < arguments.size(); ++index)
        {
            const std::string_view argument = arguments[index];
            if (argument == "--debug-layer")
            {
                options.debug_layer = true;
            }
            else if (argument == "--gpu-validation")
            {
                options.gpu_validation = true;
            }
            else if (argument == "--capture-lockstep")
            {
                options.capture_lockstep = true;
            }
            else if (argument == "--path-tracer-display")
            {
                options.path_tracer_display = true;
            }
            else if (argument == "--pix")
            {
                options.pix = true;
            }
            else if (argument == "--pix-capture")
            {
                options.pix_capture = true;
            }
            else if (argument == "--null-render")
            {
                options.null_render = true;
            }
            else if (argument == "--no-embed")
            {
                options.no_embed = true;
            }
            else if (argument == "--print-environment")
            {
                options.print_environment = true;
            }
            else if (argument == "--test-mode")
            {
                options.test_mode = true;
            }
            else if (argument == "--debug-overlay")
            {
                options.debug_overlay = true;
            }
            else if (argument == "--count-allocations")
            {
                options.count_allocations = true;
            }
            else if (argument == "--editor-overlay")
            {
                options.editor_overlay = true;
                // 値は省ける。あれば、`,` 区切りの GUID（選択アウトラインを描くエンティティ）。
                if (index + 1 < arguments.size() && !arguments[index + 1].starts_with("--"))
                {
                    ++index;
                    std::string_view rest = arguments[index];
                    while (!rest.empty())
                    {
                        const auto separator = rest.find(',');
                        const std::string_view text = rest.substr(0, separator);
                        const auto guid = Guid::Parse(text);
                        if (!guid)
                        {
                            return std::unexpected(std::format("--editor-overlay の値が GUID の並びでない: {}", text));
                        }
                        options.overlay_selection.push_back(*guid);
                        rest = separator == std::string_view::npos ? std::string_view() : rest.substr(separator + 1);
                    }
                }
            }
            else if (argument == "--play")
            {
                options.play = true;
            }
            else if (argument == "--no-exit-on-disconnect")
            {
                options.no_exit_on_disconnect = true;
            }
            else if (argument == "--debug-widget")
            {
                // <パネル>/<ウィジェット>=<値>（何回でも）。適用は、検査のあとの最後。パネルの名前は / を
                // 含むことがある（「Post / TAA」）ため、= の前の最後の / で分ける。
                const auto value = TakeValue(arguments, index);
                const auto equals = value ? value->find('=') : std::string_view::npos;
                const auto slash =
                    equals != std::string_view::npos ? value->rfind('/', equals) : std::string_view::npos;
                if (!value || slash == std::string_view::npos || equals == std::string_view::npos || equals < slash)
                {
                    return std::unexpected("--debug-widget は <パネル>/<ウィジェット>=<値> の形で書く");
                }
                options.debug_widgets.push_back({std::string(value->substr(0, slash)),
                                                 std::string(value->substr(slash + 1, equals - slash - 1)),
                                                 std::string(value->substr(equals + 1))});
            }
            else if (argument == "--frames" || argument == "--scene" || argument == "--capture" ||
                     argument == "--compare" || argument == "--shader-dir" || argument == "--emit-protocol" ||
                     argument == "--emit-script-schema" || argument == "--editor" || argument == "--session" ||
                     argument == "--editor-pid" || argument == "--connect-retry" || argument == "--init-delay-ms" ||
                     argument == "--data-dir" || argument == "--gltf" || argument == "--project-dir" ||
                     argument == "--fault" || argument == "--pass-timings" || argument == "--resolution" ||
                     argument == "--scene-file" || argument == "--measure-latency" || argument == "--asset-root" ||
                     argument == "--draw-mode" || argument == "--debug-view" || argument == "--barrier-mode" ||
                     argument == "--compare-variants" || argument == "--animation-time" ||
                     argument == "--fixed-delta" || argument == "--capture-texture" || argument == "--path-tracer" ||
                     argument == "--spp" || argument == "--seed" || argument == "--report-exposure" ||
                     argument == "--day-length" || argument == "--frame-stats" || argument == "--camera-motion" ||
                     argument == "--render-scale" || argument == "--upscaler" || argument == "--visual-item" ||
                     argument == "--visual-images" || argument == "--variant-tolerance" ||
                     argument == "--variant-repeat" || argument == "--render-pipeline-asset" ||
                     argument == "--volume-profile" || argument == "--dump-debug-overlay" ||
                     argument == "--async-compute" || argument == "--dump-render-graph" ||
                     argument == "--surface-cache-trace" || argument == "--time-of-day" ||
                     argument == "--indirect-diffuse-frames" || argument == "--run-tests" ||
                     argument == "--test-results" || argument == "--test-filter")
            {
                const auto value = TakeValue(arguments, index);
                if (!value)
                {
                    return std::unexpected(std::format("{} に値が無い", argument));
                }
                if (argument == "--path-tracer")
                {
                    if (*value != "all" && *value != "indirect-diffuse")
                    {
                        return std::unexpected(std::format("--path-tracer の値は all か indirect-diffuse: {}", *value));
                    }
                    options.path_tracer = std::string(*value);
                }
                else if (argument == "--spp" || argument == "--seed")
                {
                    const bool is_spp = argument == "--spp";
                    uint32_t number = 0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), number);
                    // spp が 0 だと、収束の判定が最初から真になり、何も描かない。
                    if (error != std::errc() || end != value->data() + value->size() || (is_spp && number == 0))
                    {
                        return std::unexpected(std::format("{} の値が正しい数でない: {}", argument, *value));
                    }
                    (is_spp ? options.path_tracer_spp : options.path_tracer_seed) = number;
                }
                else if (argument == "--frames")
                {
                    const auto [end, error] =
                        std::from_chars(value->data(), value->data() + value->size(), options.frame_count);
                    if (error != std::errc() || end != value->data() + value->size())
                    {
                        return std::unexpected(std::format("--frames の値が数でない: {}", *value));
                    }
                }
                else if (argument == "--animation-time")
                {
                    double seconds = 0.0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), seconds);
                    if (error != std::errc() || end != value->data() + value->size())
                    {
                        return std::unexpected(std::format("--animation-time の値が数でない: {}", *value));
                    }
                    options.animation_time = seconds;
                }
                else if (argument == "--fixed-delta")
                {
                    double seconds = 0.0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), seconds);
                    if (error != std::errc() || end != value->data() + value->size())
                    {
                        return std::unexpected(std::format("--fixed-delta の値が数でない: {}", *value));
                    }
                    options.fixed_delta = seconds;
                }
                else if (argument == "--day-length")
                {
                    double seconds = 0.0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), seconds);
                    if (error != std::errc() || end != value->data() + value->size() || !(seconds > 0.0) ||
                        !std::isfinite(seconds))
                    {
                        return std::unexpected(std::format("--day-length の値が正の数でない: {}", *value));
                    }
                    options.day_length = seconds;
                }
                else if (argument == "--time-of-day")
                {
                    double time = 0.0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), time);
                    if (error != std::errc() || end != value->data() + value->size() || !std::isfinite(time) ||
                        time < 0.0 || time > 1.0)
                    {
                        return std::unexpected(std::format("--time-of-day の値が 0〜1 の数でない: {}", *value));
                    }
                    options.fixed_time_of_day = time;
                }
                else if (argument == "--indirect-diffuse-frames")
                {
                    uint32_t frames = 0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), frames);
                    if (error != std::errc() || end != value->data() + value->size() || frames == 0)
                    {
                        return std::unexpected(
                            std::format("--indirect-diffuse-frames の値が 1 以上の整数でない: {}", *value));
                    }
                    options.indirect_diffuse_frames = frames;
                }
                else if (argument == "--frame-stats")
                {
                    options.frame_stats_path = std::filesystem::path(*value);
                }
                else if (argument == "--camera-motion")
                {
                    const auto motion = ParseVector3(*value);
                    if (!motion)
                    {
                        return std::unexpected(std::format("--camera-motion は <x>,<y>,<z> の数で書く: {}", *value));
                    }
                    options.camera_motion = *motion;
                }
                else if (argument == "--capture-texture")
                {
                    if (*value != "MotionVectors")
                    {
                        return std::unexpected(std::format("--capture-texture の名前を知らない: {}", *value));
                    }
                    options.capture_texture = std::string(*value);
                }
                else if (argument == "--scene")
                {
                    options.scene = std::string(*value);
                }
                else if (argument == "--scene-file")
                {
                    options.scene_file = std::filesystem::path(*value);
                }
                else if (argument == "--shader-dir")
                {
                    options.shader_dir = std::filesystem::path(*value);
                }
                else if (argument == "--data-dir")
                {
                    options.data_dir = std::filesystem::path(*value);
                }
                else if (argument == "--asset-root")
                {
                    options.asset_roots.emplace_back(*value);
                }
                else if (argument == "--render-pipeline-asset")
                {
                    options.render_pipeline_asset = std::filesystem::path(*value);
                }
                else if (argument == "--volume-profile")
                {
                    options.volume_profile = std::filesystem::path(*value);
                }
                else if (argument == "--project-dir")
                {
                    options.project_dir = std::filesystem::path(*value);
                }
                else if (argument == "--fault")
                {
                    constexpr std::string_view CORRUPT_PREFIX = "corrupt=";
                    if (!value->starts_with(CORRUPT_PREFIX) ||
                        !EditorLink::FaultInjector::ParseCorrupt(value->substr(CORRUPT_PREFIX.size())))
                    {
                        return std::unexpected(
                            std::format("--fault の値が corrupt=<guid>:<field> の形でない: {}", *value));
                    }
                    options.fault_corrupt = std::string(value->substr(CORRUPT_PREFIX.size()));
                }
                else if (argument == "--measure-latency")
                {
                    options.measure_latency_path = std::filesystem::path(*value);
                }
                else if (argument == "--barrier-mode")
                {
                    if (const auto applied = ApplyVariantSetting(options, "barrier-mode", *value); !applied)
                    {
                        return std::unexpected(std::format("--barrier-mode: {}", applied.error()));
                    }
                }
                else if (argument == "--visual-item")
                {
                    options.visual_item = std::filesystem::path(*value);
                }
                else if (argument == "--visual-images")
                {
                    options.visual_images = std::filesystem::path(*value);
                }
                else if (argument == "--compare-variants")
                {
                    const size_t equal = value->find('=');
                    const size_t comma = value->find(',');
                    if (equal == std::string_view::npos || comma == std::string_view::npos || comma < equal ||
                        equal == 0 || comma == equal + 1 || comma + 1 >= value->size())
                    {
                        return std::unexpected(
                            std::format("--compare-variants の値が <設定>=<値A>,<値B> の形でない: {}", *value));
                    }
                    VariantComparisonRequest request{.setting = std::string(value->substr(0, equal)),
                                                     .value_a =
                                                         std::string(value->substr(equal + 1, comma - equal - 1)),
                                                     .value_b = std::string(value->substr(comma + 1))};
                    // 値を、起動の引数と同じ関数で確かめる（知らない設定や値は、描く前に止める）。
                    CommandLineOptions probe;
                    for (const std::string& variant : {request.value_a, request.value_b})
                    {
                        if (const auto applied = ApplyVariantSetting(probe, request.setting, variant); !applied)
                        {
                            return std::unexpected(std::format("--compare-variants: {}", applied.error()));
                        }
                    }
                    options.compare_variants = std::move(request);
                }
                else if (argument == "--render-scale")
                {
                    if (const auto applied = ApplyVariantSetting(options, "render-scale", *value); !applied)
                    {
                        return std::unexpected(std::format("--render-scale: {}", applied.error()));
                    }
                }
                else if (argument == "--upscaler")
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
                    const auto found = std::ranges::find(NAMES, *value, &UpscalerName::name);
                    if (found == NAMES.end())
                    {
                        return std::unexpected(
                            std::format("--upscaler の値が taau、fsr、dlss、xess のどれでもない: {}", *value));
                    }
                    options.upscaler = found->kind;
                }
                else if (argument == "--variant-tolerance")
                {
                    options.variant_tolerance = std::string(*value);
                }
                else if (argument == "--variant-repeat")
                {
                    uint32_t number = 0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), number);
                    if (error != std::errc() || end != value->data() + value->size() || number < 1)
                    {
                        return std::unexpected(std::format("--variant-repeat の値が 1 以上の整数でない: {}", *value));
                    }
                    options.variant_repeat = number;
                    has_variant_repeat = true;
                }
                else if (argument == "--pass-timings")
                {
                    options.pass_timings_path = std::filesystem::path(*value);
                }
                else if (argument == "--surface-cache-trace")
                {
                    if (const auto applied = ApplyVariantSetting(options, "surface-cache-trace", *value); !applied)
                    {
                        return std::unexpected(std::format("--surface-cache-trace: {}", applied.error()));
                    }
                }
                else if (argument == "--async-compute")
                {
                    if (const auto applied = ApplyVariantSetting(options, "async-compute", *value); !applied)
                    {
                        return std::unexpected(std::format("--async-compute: {}", applied.error()));
                    }
                }
                else if (argument == "--dump-render-graph")
                {
                    options.dump_render_graph_path = std::filesystem::path(*value);
                }
                else if (argument == "--report-exposure")
                {
                    options.report_exposure_path = std::filesystem::path(*value);
                }
                else if (argument == "--draw-mode")
                {
                    if (*value == "shaded")
                    {
                        options.draw_mode = RenderPipeline::DrawMode::Shaded;
                    }
                    else if (*value == "wireframe")
                    {
                        options.draw_mode = RenderPipeline::DrawMode::Wireframe;
                    }
                    else if (*value == "shaded-wireframe")
                    {
                        options.draw_mode = RenderPipeline::DrawMode::ShadedWireframe;
                    }
                    else
                    {
                        return std::unexpected(std::format(
                            "--draw-mode の値が shaded、wireframe、shaded-wireframe のどれでもない: {}", *value));
                    }
                }
                else if (argument == "--debug-view")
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
                    const auto found = std::ranges::find(NAMES, *value, &DebugViewName::name);
                    if (found == NAMES.end())
                    {
                        return std::unexpected(std::format(
                            "--debug-view の値が none、albedo、normal、smoothness、metallic、ambient-occlusion、"
                            "lighting-only、shadow-cascades、motion-vectors、taa-history-rejection のどれでもない: {}",
                            *value));
                    }
                    options.debug_view_mode = found->mode;
                }
                else if (argument == "--resolution")
                {
                    const auto resolution = ParseResolution(*value);
                    if (!resolution)
                    {
                        return std::unexpected(std::format("--resolution の値が <幅>x<高さ> の形でない: {}", *value));
                    }
                    options.resolution = *resolution;
                }
                else if (argument == "--gltf")
                {
                    options.gltf_path = std::filesystem::path(*value);
                }
                else if (argument == "--capture")
                {
                    options.capture_path = std::filesystem::path(*value);
                }
                else if (argument == "--compare")
                {
                    options.compare_path = std::filesystem::path(*value);
                }
                else if (argument == "--emit-protocol")
                {
                    options.emit_protocol_directory = std::string(*value);
                }
                else if (argument == "--emit-script-schema")
                {
                    options.emit_script_schema_path = std::filesystem::path(*value);
                }
                else if (argument == "--dump-debug-overlay")
                {
                    options.dump_debug_overlay_path = std::filesystem::path(*value);
                }
                else if (argument == "--run-tests")
                {
                    if (*value != "edit" && *value != "play")
                    {
                        return std::unexpected(std::format("--run-tests の値は edit か play: {}", *value));
                    }
                    options.run_tests = *value == "play" ? ScriptTestMode::Play : ScriptTestMode::Edit;
                }
                else if (argument == "--test-results")
                {
                    options.test_results_path = std::filesystem::path(*value);
                }
                else if (argument == "--test-filter")
                {
                    // 実行のときに組み立てに失敗すると、引数の誤りだと分かりにくい。ここで確かめる。
                    try
                    {
                        const std::regex filter{std::string(*value)};
                    }
                    catch (const std::regex_error&)
                    {
                        return std::unexpected(std::format("--test-filter の値が正規表現でない: {}", *value));
                    }
                    options.test_filter = std::string(*value);
                }
                else if (argument == "--session")
                {
                    if (value->empty())
                    {
                        return std::unexpected("--session の値が空");
                    }
                    options.session = std::string(*value);
                }
                else if (argument == "--editor-pid" || argument == "--connect-retry" || argument == "--init-delay-ms")
                {
                    uint32_t number = 0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), number);
                    if (error != std::errc() || end != value->data() + value->size())
                    {
                        return std::unexpected(std::format("{} の値が数でない: {}", argument, *value));
                    }
                    if (argument == "--editor-pid")
                    {
                        options.editor_pid = number;
                    }
                    else if (argument == "--connect-retry")
                    {
                        options.connect_retry_seconds = number;
                    }
                    else
                    {
                        options.init_delay_ms = number;
                    }
                }
                else
                {
                    options.editor_endpoint = EditorLink::ParseEndpoint(*value);
                    if (!options.editor_endpoint)
                    {
                        return std::unexpected(std::format("--editor の値が 127.0.0.1:<port> の形でない: {}", *value));
                    }
                }
            }
            else
            {
                return std::unexpected(std::format("知らない引数: {}", argument));
            }
        }

        if (const auto valid = CheckRunTestsArguments(options); !valid)
        {
            return std::unexpected(valid.error());
        }
        if ((options.capture_path || options.compare_path) && !options.scene)
        {
            return std::unexpected("--capture と --compare は --scene と一緒に使う");
        }
        if ((options.pass_timings_path || options.resolution) && !options.scene)
        {
            return std::unexpected("--pass-timings と --resolution は --scene と一緒に使う");
        }
        if (options.dump_render_graph_path && !options.scene)
        {
            return std::unexpected("--dump-render-graph は --scene と一緒に使う");
        }
        if (options.report_exposure_path && !options.scene)
        {
            return std::unexpected("--report-exposure は --scene と一緒に使う");
        }
        if ((options.draw_mode != RenderPipeline::DrawMode::Shaded ||
             options.debug_view_mode != RenderPipeline::DebugViewMode::None) &&
            !options.scene)
        {
            return std::unexpected("--draw-mode と --debug-view は --scene と一緒に使う");
        }
        if (options.visual_item.has_value() != options.visual_images.has_value())
        {
            return std::unexpected("--visual-item と --visual-images は一緒に使う");
        }
        if (options.visual_item && (options.scene || options.editor_endpoint))
        {
            return std::unexpected("--visual-item は撮った画像の判定だけを行う。--scene、--editor とは一緒に使えない");
        }
        if (options.compare_variants && !options.scene)
        {
            return std::unexpected("--compare-variants は --scene と一緒に使う");
        }
        if ((options.render_scale || options.upscaler) && !options.scene)
        {
            return std::unexpected("--render-scale と --upscaler は --scene と一緒に使う");
        }
        if (options.variant_tolerance && !options.compare_variants)
        {
            return std::unexpected("--variant-tolerance は --compare-variants と一緒に使う");
        }
        if (has_variant_repeat && !options.compare_variants)
        {
            return std::unexpected("--variant-repeat は --compare-variants と一緒に使う");
        }
        if (options.compare_variants && (options.capture_path || options.compare_path))
        {
            return std::unexpected("--compare-variants は --capture と --compare とは一緒に使えない");
        }
        if (options.day_length && !options.scene)
        {
            return std::unexpected("--day-length は --scene と一緒に使う");
        }
        if (options.fixed_time_of_day && !options.scene)
        {
            return std::unexpected("--time-of-day は --scene と一緒に使う");
        }
        if (options.indirect_diffuse_frames > 0 && !(options.scene && options.capture_path))
        {
            return std::unexpected("--indirect-diffuse-frames は --scene と --capture と一緒に使う");
        }
        if (options.frame_stats_path && !(options.scene && options.play))
        {
            return std::unexpected("--frame-stats は --scene と --play と一緒に使う");
        }
        // 通し再生は、--frames が無ければ時刻 0 から 1 までを描く（最初と最後のフレームを含む）。
        if (options.play && options.day_length && options.fixed_delta && options.frame_count == 0)
        {
            if (!(*options.fixed_delta > 0.0))
            {
                return std::unexpected("--day-length からフレーム数を決めるには、--fixed-delta が正の数であること");
            }
            // uint32_t に収まらないフレーム数は、変換が未定義になるので引数の誤りにする。
            const double frames = std::round(*options.day_length / *options.fixed_delta);
            if (!std::isfinite(frames) || frames >= static_cast<double>(std::numeric_limits<uint32_t>::max()))
            {
                return std::unexpected("--day-length と --fixed-delta から決めたフレーム数が大きすぎる");
            }
            options.frame_count = static_cast<uint32_t>(frames) + 1;
        }
        // 確保を数えるのは、最初の 60 フレームを捨てた続く 600 フレーム（NFR-11）。
        if (options.count_allocations)
        {
            if (!options.scene)
            {
                return std::unexpected("--count-allocations は --scene と一緒に使う");
            }
            if (options.compare_variants)
            {
                return std::unexpected("--count-allocations は --compare-variants と一緒に使えない");
            }
            if (options.frame_count == 0)
            {
                options.frame_count = 660;
            }
            else if (options.frame_count < 660)
            {
                return std::unexpected("--count-allocations には 660 フレーム以上が要る");
            }
        }
        // --scene に .scene のパスを渡したら、テストシーンでなく、そのファイルを開く（デモのシーン）。
        if (options.scene && options.scene->ends_with(".scene"))
        {
            // どちらのファイルを開くかを黙って選ばない。
            if (options.scene_file)
            {
                return std::unexpected("--scene に .scene のパスを渡したときは、--scene-file を使わない");
            }
            options.scene_file = std::filesystem::path(*options.scene);
        }
        if (options.scene_file && !options.scene)
        {
            return std::unexpected("--scene-file は --scene と一緒に使う");
        }
        if (options.pix_capture && !(options.pix && options.scene))
        {
            return std::unexpected("--pix-capture は --pix と --scene と一緒に使う");
        }
        if (options.editor_overlay && !options.scene)
        {
            return std::unexpected("--editor-overlay は --scene と一緒に使う");
        }
        if (options.capture_path && options.compare_path)
        {
            return std::unexpected("--capture と --compare は一緒に使えない");
        }
        if (options.null_render && !options.editor_endpoint)
        {
            return std::unexpected("--null-render は --editor と一緒に使う");
        }
        if (options.measure_latency_path && (!options.editor_endpoint || options.null_render || options.scene))
        {
            return std::unexpected("--measure-latency は --editor と一緒に使い、--null-render と --scene とは使えない");
        }
        if (options.gltf_path && options.scene)
        {
            return std::unexpected("--gltf と --scene は一緒に使えない");
        }
        if (!options.debug_widgets.empty())
        {
            if (!options.scene)
            {
                return std::unexpected("--debug-widget は --scene と一緒に使う");
            }
            // main.cpp を変えずに済ませるため、ここで適用する（エディタの DebugSetWidget と同じ SetWidget）。パネルの
            // 状態はプロセスの中で 1 つ（ToonDebugSettings のようなグローバル）に書くものだけ。
            // shortcut: パースが副作用を持つ。引数の値を持つパネルが増えたら main.cpp から適用する形に直す。
            DebugPanels panels;
            for (const CommandLineOptions::DebugWidgetArgument& widget : options.debug_widgets)
            {
                IDebugPanel* panel = panels.Find(widget.panel);
                if (panel == nullptr)
                {
                    return std::unexpected(std::format("--debug-widget のパネルが無い: {}", widget.panel));
                }
                nlohmann::json json = nlohmann::json::parse(widget.value, nullptr, false);
                if (json.is_discarded())
                {
                    json = widget.value;
                }
                if (!panel->SetWidget(widget.widget, json))
                {
                    return std::unexpected(std::format("--debug-widget の値を受け付けない: {}/{}={}", widget.panel,
                                                       widget.widget, widget.value));
                }
            }
        }
        return options;
    }
}
