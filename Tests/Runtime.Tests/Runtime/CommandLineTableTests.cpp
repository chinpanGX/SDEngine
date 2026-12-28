#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Runtime/CommandLine.h"

namespace
{
    using Arguments = std::vector<std::string_view>;
    using Options = SDEngine::CommandLineOptions;
    using SDEngine::RenderPipeline::DebugViewMode;
    using SDEngine::RenderPipeline::DrawMode;

    struct ValueCase
    {
        Arguments arguments;
        bool (*matches)(const Options& options);
    };

    struct ErrorCase
    {
        Arguments arguments;
        std::string_view message;
    };

    void CheckValues(const std::vector<ValueCase>& cases)
    {
        for (const ValueCase& value_case : cases)
        {
            CAPTURE(value_case.arguments.front());
            CAPTURE(value_case.arguments.back());
            const auto options = SDEngine::ParseCommandLine(value_case.arguments);
            REQUIRE_MESSAGE(options.has_value(), (options ? std::string() : options.error()));
            CHECK(value_case.matches(*options));
            // 既定値のままでも通る行だと、値を入れ忘れた解析を見つけられない。
            CHECK_FALSE(value_case.matches(Options{}));
        }
    }

    void CheckErrors(const std::vector<ErrorCase>& cases)
    {
        for (const ErrorCase& error_case : cases)
        {
            CAPTURE(error_case.message);
            const auto options = SDEngine::ParseCommandLine(error_case.arguments);
            REQUIRE_FALSE(options.has_value());
            CHECK(options.error() == error_case.message);
        }
    }
}

TEST_CASE("CommandLine table: every flag sets its own field")
{
    CheckValues({
        {{"--debug-layer"}, [](const Options& o) { return o.debug_layer; }},
        {{"--gpu-validation"}, [](const Options& o) { return o.gpu_validation; }},
        {{"--capture-lockstep"}, [](const Options& o) { return o.capture_lockstep; }},
        {{"--path-tracer-display"}, [](const Options& o) { return o.path_tracer_display; }},
        {{"--pix"}, [](const Options& o) { return o.pix && !o.pix_capture; }},
        {{"--pix-capture", "--pix", "--scene", "s"}, [](const Options& o) { return o.pix_capture; }},
        {{"--null-render", "--editor", "127.0.0.1:5000"}, [](const Options& o) { return o.null_render; }},
        {{"--no-embed"}, [](const Options& o) { return o.no_embed; }},
        {{"--print-environment"}, [](const Options& o) { return o.print_environment; }},
        {{"--test-mode"}, [](const Options& o) { return o.test_mode; }},
        {{"--debug-overlay"}, [](const Options& o) { return o.debug_overlay; }},
        {{"--count-allocations", "--scene", "s"}, [](const Options& o) { return o.count_allocations; }},
        {{"--play"}, [](const Options& o) { return o.play; }},
        {{"--no-exit-on-disconnect"}, [](const Options& o) { return o.no_exit_on_disconnect; }},
    });
}

TEST_CASE("CommandLine table: every scene and render argument stores its value")
{
    CheckValues({
        {{"--scene", "s"}, [](const Options& o) { return o.scene == "s"; }},
        {{"--scene-file", "f", "--scene", "s"}, [](const Options& o) { return o.scene_file == "f"; }},
        {{"--frames", "7"}, [](const Options& o) { return o.frame_count == 7; }},
        {{"--capture", "a", "--scene", "s"}, [](const Options& o) { return o.capture_path == "a"; }},
        {{"--compare", "a", "--scene", "s"}, [](const Options& o) { return o.compare_path == "a"; }},
        {{"--capture-texture", "MotionVectors"}, [](const Options& o) { return o.capture_texture == "MotionVectors"; }},
        {{"--resolution", "3x2", "--scene", "s"},
         [](const Options& o) { return o.resolution && o.resolution->width == 3 && o.resolution->height == 2; }},
        {{"--animation-time", "0.5"}, [](const Options& o) { return o.animation_time == 0.5; }},
        {{"--fixed-delta", "0.25"}, [](const Options& o) { return o.fixed_delta == 0.25; }},
        {{"--day-length", "8", "--scene", "s"}, [](const Options& o) { return o.day_length == 8.0; }},
        {{"--time-of-day", "0.75", "--scene", "s"}, [](const Options& o) { return o.fixed_time_of_day == 0.75; }},
        {{"--camera-motion", "1,-2,0.5"},
         [](const Options& o) { return o.camera_motion == std::array<float, 3>{1.0f, -2.0f, 0.5f}; }},
        {{"--indirect-diffuse-frames", "4", "--scene", "s", "--capture", "a"},
         [](const Options& o) { return o.indirect_diffuse_frames == 4; }},
        {{"--path-tracer", "all"}, [](const Options& o) { return o.path_tracer == "all"; }},
        {{"--path-tracer", "indirect-diffuse"}, [](const Options& o) { return o.path_tracer == "indirect-diffuse"; }},
        {{"--spp", "16"}, [](const Options& o) { return o.path_tracer_spp == 16 && o.path_tracer_seed == 1; }},
        {{"--seed", "9"}, [](const Options& o) { return o.path_tracer_seed == 9 && o.path_tracer_spp == 4096; }},
        {{"--draw-mode", "wireframe", "--scene", "s"},
         [](const Options& o) { return o.draw_mode == DrawMode::Wireframe; }},
        {{"--draw-mode", "shaded-wireframe", "--scene", "s"},
         [](const Options& o) { return o.draw_mode == DrawMode::ShadedWireframe; }},
        {{"--debug-view", "albedo", "--scene", "s"},
         [](const Options& o) { return o.debug_view_mode == DebugViewMode::Albedo; }},
        {{"--debug-view", "normal", "--scene", "s"},
         [](const Options& o) { return o.debug_view_mode == DebugViewMode::Normal; }},
        {{"--debug-view", "smoothness", "--scene", "s"},
         [](const Options& o) { return o.debug_view_mode == DebugViewMode::Smoothness; }},
        {{"--debug-view", "metallic", "--scene", "s"},
         [](const Options& o) { return o.debug_view_mode == DebugViewMode::Metallic; }},
        {{"--debug-view", "ambient-occlusion", "--scene", "s"},
         [](const Options& o) { return o.debug_view_mode == DebugViewMode::AmbientOcclusion; }},
        {{"--debug-view", "lighting-only", "--scene", "s"},
         [](const Options& o) { return o.debug_view_mode == DebugViewMode::LightingOnly; }},
        {{"--debug-view", "shadow-cascades", "--scene", "s"},
         [](const Options& o) { return o.debug_view_mode == DebugViewMode::ShadowCascades; }},
        {{"--debug-view", "motion-vectors", "--scene", "s"},
         [](const Options& o) { return o.debug_view_mode == DebugViewMode::MotionVectors; }},
        {{"--debug-view", "taa-history-rejection", "--scene", "s"},
         [](const Options& o) { return o.debug_view_mode == DebugViewMode::TaaHistoryRejection; }},
        {{"--upscaler", "fsr", "--scene", "s"},
         [](const Options& o) { return o.upscaler == SDEngine::RenderPipeline::UpscalerKind::Fsr; }},
        {{"--render-pipeline-asset", "a"}, [](const Options& o) { return o.render_pipeline_asset == "a"; }},
        {{"--volume-profile", "a"}, [](const Options& o) { return o.volume_profile == "a"; }},
        {{"--pass-timings", "a", "--scene", "s"}, [](const Options& o) { return o.pass_timings_path == "a"; }},
        {{"--report-exposure", "a", "--scene", "s"}, [](const Options& o) { return o.report_exposure_path == "a"; }},
        {{"--frame-stats", "a", "--scene", "s", "--play"}, [](const Options& o) { return o.frame_stats_path == "a"; }},
        {{"--dump-render-graph", "a", "--scene", "s"},
         [](const Options& o) { return o.dump_render_graph_path == "a"; }},
        // 値を省いた形。次の引数は、値として食わない。
        {{"--editor-overlay", "--scene", "s"},
         [](const Options& o) { return o.editor_overlay && o.overlay_selection.empty() && o.scene == "s"; }},
        {{"--scene", "s", "--editor-overlay"}, [](const Options& o) { return o.editor_overlay; }},
    });
}

TEST_CASE("CommandLine table: every comparison argument stores its value")
{
    CheckValues({
        {{"--barrier-mode", "legacy"},
         [](const Options& o) { return o.barrier_mode == SDEngine::RenderHardwareInterface::BarrierMode::Legacy; }},
        {{"--async-compute", "on"}, [](const Options& o) { return o.async_compute; }},
        {{"--surface-cache-trace", "ser"},
         [](const Options& o) {
             return o.surface_cache_trace == SDEngine::RenderPipeline::SurfaceCacheTraceMode::ShaderExecutionReordering;
         }},
        {{"--render-scale", "0.5", "--scene", "s"}, [](const Options& o) { return o.render_scale == 0.5f; }},
        {{"--compare-variants", "async-compute=off,on", "--scene", "s"},
         [](const Options& o) {
             return o.compare_variants && o.compare_variants->setting == "async-compute" &&
                    o.compare_variants->value_a == "off" && o.compare_variants->value_b == "on" && !o.async_compute;
         }},
        {{"--variant-tolerance", "row", "--compare-variants", "async-compute=off,on", "--scene", "s"},
         [](const Options& o) { return o.variant_tolerance == "row"; }},
        {{"--variant-repeat", "3", "--compare-variants", "async-compute=off,on", "--scene", "s"},
         [](const Options& o) { return o.variant_repeat == 3; }},
        {{"--visual-item", "a", "--visual-images", "b"},
         [](const Options& o) { return o.visual_item == "a" && o.visual_images == "b"; }},
    });
}

TEST_CASE("CommandLine table: every process argument stores its value")
{
    CheckValues({
        {{"--shader-dir", "a"}, [](const Options& o) { return o.shader_dir == "a"; }},
        {{"--data-dir", "a"}, [](const Options& o) { return o.data_dir == "a"; }},
        {{"--project-dir", "a"}, [](const Options& o) { return o.project_dir == "a"; }},
        {{"--asset-root", "a", "--asset-root", "b"},
         [](const Options& o) { return o.asset_roots == std::vector<std::filesystem::path>{"a", "b"}; }},
        {{"--gltf", "a"}, [](const Options& o) { return o.gltf_path == "a"; }},
        {{"--fault", "corrupt=0123456789abcdef0123456789abcdef:Transform.position"},
         [](const Options& o) { return o.fault_corrupt == "0123456789abcdef0123456789abcdef:Transform.position"; }},
        {{"--measure-latency", "a", "--editor", "127.0.0.1:5000"},
         [](const Options& o) { return o.measure_latency_path == "a"; }},
        {{"--emit-protocol", "a"}, [](const Options& o) { return o.emit_protocol_directory == "a"; }},
        {{"--emit-script-schema", "a"}, [](const Options& o) { return o.emit_script_schema_path == "a"; }},
        {{"--dump-debug-overlay", "a"}, [](const Options& o) { return o.dump_debug_overlay_path == "a"; }},
        {{"--editor", "127.0.0.1:5000"},
         [](const Options& o) { return o.editor_endpoint && o.editor_endpoint->port == 5000; }},
        {{"--session", "00ff"}, [](const Options& o) { return o.session == "00ff"; }},
        {{"--editor-pid", "2"},
         [](const Options& o) { return o.editor_pid == 2u && o.connect_retry_seconds == 0 && o.init_delay_ms == 0; }},
        {{"--connect-retry", "3"},
         [](const Options& o) { return o.connect_retry_seconds == 3 && !o.editor_pid && o.init_delay_ms == 0; }},
        {{"--init-delay-ms", "4"},
         [](const Options& o) { return o.init_delay_ms == 4 && !o.editor_pid && o.connect_retry_seconds == 0; }},
        {{"--run-tests", "play", "--project-dir", "p", "--test-results", "r", "--test-filter", "Foo"},
         [](const Options& o) {
             return o.run_tests == SDEngine::ScriptTestMode::Play && o.test_results_path == "r" &&
                    o.test_filter == "Foo";
         }},
        {{"--persistent-data-dir", "a"}, [](const Options& o) { return o.persistent_data_dir == "a"; }},
    });
}

TEST_CASE("CommandLine table: a missing value names the argument")
{
    const Arguments names = {
        "--scene",
        "--scene-file",
        "--frames",
        "--capture",
        "--compare",
        "--capture-texture",
        "--resolution",
        "--animation-time",
        "--fixed-delta",
        "--day-length",
        "--time-of-day",
        "--camera-motion",
        "--path-tracer",
        "--spp",
        "--indirect-diffuse-frames",
        "--seed",
        "--draw-mode",
        "--debug-view",
        "--upscaler",
        "--volume-profile",
        "--render-pipeline-asset",
        "--pass-timings",
        "--report-exposure",
        "--frame-stats",
        "--barrier-mode",
        "--async-compute",
        "--dump-render-graph",
        "--render-scale",
        "--compare-variants",
        "--surface-cache-trace",
        "--variant-repeat",
        "--visual-item",
        "--variant-tolerance",
        "--shader-dir",
        "--data-dir",
        "--visual-images",
        "--project-dir",
        "--asset-root",
        "--gltf",
        "--fault",
        "--measure-latency",
        "--emit-protocol",
        "--editor",
        "--session",
        "--emit-script-schema",
        "--editor-pid",
        "--connect-retry",
        "--dump-debug-overlay",
        "--init-delay-ms",
        "--run-tests",
        "--test-results",
        "--test-filter",
        "--persistent-data-dir",
    };
    for (const std::string_view name : names)
    {
        CAPTURE(name);
        const auto options = SDEngine::ParseCommandLine(Arguments{name});
        REQUIRE_FALSE(options.has_value());
        CHECK(options.error() == std::string(name) + " に値が無い");
    }
    CheckErrors({
        {{"--no-such-argument"}, "知らない引数: --no-such-argument"},
        {{"--scene", "s", "--debug-widget"}, "--debug-widget は <パネル>/<ウィジェット>=<値> の形で書く"},
        // -- で始まる次の引数も、--debug-widget の値として読む。
        {{"--debug-widget", "--scene", "s"}, "--debug-widget は <パネル>/<ウィジェット>=<値> の形で書く"},
    });
}

TEST_CASE("CommandLine table: the message of every bad value is exact")
{
    CheckErrors({
        {{"--frames", "x"}, "--frames の値が数でない: x"},
        {{"--capture-texture", "x"}, "--capture-texture の名前を知らない: x"},
        {{"--resolution", "x"}, "--resolution の値が <幅>x<高さ> の形でない: x"},
        {{"--animation-time", "x"}, "--animation-time の値が数でない: x"},
        {{"--fixed-delta", "x"}, "--fixed-delta の値が数でない: x"},
        {{"--day-length", "0"}, "--day-length の値が正の数でない: 0"},
        {{"--time-of-day", "1.5"}, "--time-of-day の値が 0〜1 の数でない: 1.5"},
        {{"--camera-motion", "1,2"}, "--camera-motion は <x>,<y>,<z> の数で書く: 1,2"},
        {{"--indirect-diffuse-frames", "0"}, "--indirect-diffuse-frames の値が 1 以上の整数でない: 0"},
        {{"--path-tracer", "x"}, "--path-tracer の値は all か indirect-diffuse: x"},
        {{"--spp", "0"}, "--spp の値が正しい数でない: 0"},
        {{"--seed", "x"}, "--seed の値が正しい数でない: x"},
        {{"--draw-mode", "x"}, "--draw-mode の値が shaded、wireframe、shaded-wireframe のどれでもない: x"},
        {{"--debug-view", "x"},
         "--debug-view の値が none、albedo、normal、smoothness、metallic、ambient-occlusion、"
         "lighting-only、shadow-cascades、motion-vectors、taa-history-rejection のどれでもない: x"},
        {{"--upscaler", "x"}, "--upscaler の値が taau、fsr、dlss、xess のどれでもない: x"},
        {{"--editor-overlay", "x"}, "--editor-overlay の値が GUID の並びでない: x"},
        {{"--barrier-mode", "x"}, "--barrier-mode: barrier-mode の値が legacy か enhanced でない: x"},
        {{"--async-compute", "x"}, "--async-compute: async-compute の値が on か off でない: x"},
        {{"--surface-cache-trace", "x"},
         "--surface-cache-trace: surface-cache-trace の値が ray-query か ser でない: x"},
        {{"--render-scale", "0"}, "--render-scale: render-scale の値が 0 より大きく 1 以下の数でない: 0"},
        {{"--compare-variants", "x"}, "--compare-variants の値が <設定>=<値A>,<値B> の形でない: x"},
        {{"--compare-variants", "x=1,2"}, "--compare-variants: 知らない設定: x"},
        {{"--variant-repeat", "0"}, "--variant-repeat の値が 1 以上の整数でない: 0"},
        {{"--fault", "x"}, "--fault の値が corrupt=<guid>:<field> の形でない: x"},
        {{"--session", ""}, "--session の値が空"},
        {{"--editor-pid", "x"}, "--editor-pid の値が数でない: x"},
        {{"--connect-retry", "x"}, "--connect-retry の値が数でない: x"},
        {{"--init-delay-ms", "x"}, "--init-delay-ms の値が数でない: x"},
        {{"--editor", "x"}, "--editor の値が 127.0.0.1:<port> の形でない: x"},
        {{"--run-tests", "x"}, "--run-tests の値は edit か play: x"},
        {{"--test-filter", "["}, "--test-filter の値が正規表現でない: ["},
    });
}

// 要る引数の無い誤りを、検査の順に並べる。前から 1 つずつ外しながら、いつも先頭の誤りの文が返ることを確かめる。
TEST_CASE("CommandLine table: combination checks report the first error in order")
{
    const std::vector<ErrorCase> steps = {
        {{"--test-results", "r"}, "--test-results と --test-filter は --run-tests と一緒に使う"},
        {{"--capture", "a"}, "--capture と --compare は --scene と一緒に使う"},
        {{"--pass-timings", "a"}, "--pass-timings と --resolution は --scene と一緒に使う"},
        {{"--dump-render-graph", "a"}, "--dump-render-graph は --scene と一緒に使う"},
        {{"--report-exposure", "a"}, "--report-exposure は --scene と一緒に使う"},
        {{"--draw-mode", "wireframe"}, "--draw-mode と --debug-view は --scene と一緒に使う"},
        {{"--visual-item", "a"}, "--visual-item と --visual-images は一緒に使う"},
        {{"--compare-variants", "async-compute=off,on"}, "--compare-variants は --scene と一緒に使う"},
        {{"--render-scale", "0.5"}, "--render-scale と --upscaler は --scene と一緒に使う"},
        {{"--variant-tolerance", "row"}, "--variant-tolerance は --compare-variants と一緒に使う"},
        {{"--variant-repeat", "1"}, "--variant-repeat は --compare-variants と一緒に使う"},
        {{"--day-length", "1"}, "--day-length は --scene と一緒に使う"},
        {{"--time-of-day", "0.5"}, "--time-of-day は --scene と一緒に使う"},
        {{"--indirect-diffuse-frames", "2"}, "--indirect-diffuse-frames は --scene と --capture と一緒に使う"},
        {{"--frame-stats", "a"}, "--frame-stats は --scene と --play と一緒に使う"},
        {{"--count-allocations"}, "--count-allocations は --scene と一緒に使う"},
        {{"--scene-file", "a"}, "--scene-file は --scene と一緒に使う"},
        {{"--pix-capture"}, "--pix-capture は --pix と --scene と一緒に使う"},
        {{"--editor-overlay"}, "--editor-overlay は --scene と一緒に使う"},
        {{"--null-render"}, "--null-render は --editor と一緒に使う"},
        {{"--measure-latency", "a"},
         "--measure-latency は --editor と一緒に使い、--null-render と --scene とは使えない"},
        {{"--debug-widget", "a/b=1"}, "--debug-widget は --scene と一緒に使う"},
    };
    for (size_t first = 0; first < steps.size(); ++first)
    {
        Arguments arguments;
        for (size_t index = first; index < steps.size(); ++index)
        {
            arguments.insert(arguments.end(), steps[index].arguments.begin(), steps[index].arguments.end());
        }
        CheckErrors({{arguments, steps[first].message}});
    }
    // 値の誤りは、組み合わせの検査より先に返る。
    CheckErrors({{{"--capture", "a", "--frames", "x"}, "--frames の値が数でない: x"}});
}

TEST_CASE("CommandLine table: the message of every conflicting combination is exact")
{
    CheckErrors({
        {{"--run-tests", "edit"}, "--run-tests には --test-results が要る"},
        {{"--run-tests", "edit", "--test-results", "r"}, "--run-tests には --project-dir が要る"},
        {{"--run-tests", "edit", "--test-results", "r", "--project-dir", "p", "--scene", "s"},
         "--run-tests は --scene と一緒に使えない"},
        {{"--visual-item", "a", "--visual-images", "b", "--scene", "s"},
         "--visual-item は撮った画像の判定だけを行う。--scene、--editor とは一緒に使えない"},
        {{"--compare-variants", "async-compute=off,on", "--scene", "s", "--capture", "a"},
         "--compare-variants は --capture と --compare とは一緒に使えない"},
        {{"--scene", "s", "--play", "--day-length", "1", "--fixed-delta", "0"},
         "--day-length からフレーム数を決めるには、--fixed-delta が正の数であること"},
        {{"--scene", "s", "--play", "--day-length", "1e10", "--fixed-delta", "1"},
         "--day-length と --fixed-delta から決めたフレーム数が大きすぎる"},
        {{"--scene", "s", "--count-allocations", "--compare-variants", "async-compute=off,on"},
         "--count-allocations は --compare-variants と一緒に使えない"},
        {{"--scene", "s", "--count-allocations", "--frames", "659"}, "--count-allocations には 660 フレーム以上が要る"},
        // 後ろの検査（--capture と --compare）の誤りも入れて、順番も確かめる。
        {{"--scene", "a.scene", "--scene-file", "b", "--capture", "a", "--compare", "b"},
         "--scene に .scene のパスを渡したときは、--scene-file を使わない"},
        {{"--scene", "s", "--capture", "a", "--compare", "b", "--gltf", "g"},
         "--capture と --compare は一緒に使えない"},
        {{"--scene", "s", "--gltf", "g"}, "--gltf と --scene は一緒に使えない"},
    });
}
