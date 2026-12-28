#include "Runtime/CommandLineArguments.h"

#include <cmath>
#include <format>
#include <limits>
#include <utility>

namespace SDEngine
{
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

        Result<void, std::string> CheckRequiredArguments(const ParseState& state)
        {
            const CommandLineOptions& options = state.options;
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
                return std::unexpected(
                    "--visual-item は撮った画像の判定だけを行う。--scene、--editor とは一緒に使えない");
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
            if (state.has_variant_repeat && !options.compare_variants)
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
            return {};
        }

        Result<void, std::string> ResolveFramesAndCheckModes(CommandLineOptions& options)
        {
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
            // 確保を数えるのは、最初の 60 フレームを捨てた続く 600 フレーム。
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
                return std::unexpected(
                    "--measure-latency は --editor と一緒に使い、--null-render と --scene とは使えない");
            }
            if (options.gltf_path && options.scene)
            {
                return std::unexpected("--gltf と --scene は一緒に使えない");
            }
            if (!options.debug_widgets.empty() && !options.scene)
            {
                return std::unexpected("--debug-widget は --scene と一緒に使う");
            }
            return {};
        }
    }

    bool ShouldOpenAudioDevice(const CommandLineOptions& options)
    {
        return !options.null_render && !options.capture_lockstep && !options.test_mode;
    }

    bool ShouldUsePersistentData(const CommandLineOptions& options)
    {
        return !options.null_render && !options.capture_lockstep && !options.test_mode && !options.scene &&
               !options.run_tests && !options.visual_item;
    }

    Result<void, std::string> CheckCombinations(ParseState& state)
    {
        // 誤りが 2 つ以上あるときは最初の文だけが出るので、順番を変えない。
        if (const auto valid = CheckRunTestsArguments(state.options); !valid)
        {
            return valid;
        }
        if (const auto valid = CheckRequiredArguments(state); !valid)
        {
            return valid;
        }
        return ResolveFramesAndCheckModes(state.options);
    }
}
