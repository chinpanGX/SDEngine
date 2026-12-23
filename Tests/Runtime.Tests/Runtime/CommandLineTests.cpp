#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "RenderPipeline/Debug/PostTaaDebugSettings.h"
#include "Runtime/CommandLine.h"
#include "Runtime/DebugWidgetArguments.h"

namespace
{
    SDEngine::Result<SDEngine::CommandLineOptions, std::string> Parse(std::vector<std::string_view> arguments)
    {
        return SDEngine::ParseCommandLine(arguments);
    }
}

// エディタがランタイムを起動する引数と、開発用の入口。
TEST_CASE("the arguments the editor passes at startup are read")
{
    const auto options = Parse({"--editor", "127.0.0.1:5123", "--session", "00ff", "--editor-pid", "4242",
                                "--connect-retry", "5", "--null-render", "--init-delay-ms", "1500"});
    REQUIRE(options.has_value());
    REQUIRE(options->editor_endpoint.has_value());
    CHECK(options->editor_endpoint->port == 5123);
    CHECK(options->session == "00ff");
    REQUIRE(options->editor_pid.has_value());
    CHECK(*options->editor_pid == 4242);
    CHECK(options->connect_retry_seconds == 5);
    CHECK(options->null_render);
    CHECK(options->init_delay_ms == 1500);
    CHECK_FALSE(options->no_exit_on_disconnect);
}

TEST_CASE("the developer entry keeps the runtime waiting")
{
    const auto options = Parse({"--editor", "127.0.0.1:7000", "--connect-retry", "60", "--no-exit-on-disconnect"});
    REQUIRE(options.has_value());
    CHECK(options->no_exit_on_disconnect);
    CHECK(options->connect_retry_seconds == 60);
    // トークンを渡さないときは、開発用の固定値。
    CHECK(options->session == "dev");
    CHECK_FALSE(options->null_render);
}

// ブレークポイントで止めてもエディタが固まらない単独の窓。
TEST_CASE("--no-embed draws in a standalone window even when an editor is connected")
{
    const auto options = Parse({"--editor", "127.0.0.1:7000", "--no-embed"});
    REQUIRE(options.has_value());
    CHECK(options->no_embed);
    CHECK_FALSE(Parse({"--editor", "127.0.0.1:7000"})->no_embed);
}

// 動作環境（OS のビルド番号、GPU、RaytracingTier）を出して終える（NFR-01、D-EDT-16）。
TEST_CASE("--print-environment prints the environment and exits")
{
    const auto options = Parse({"--print-environment"});
    REQUIRE(options.has_value());
    CHECK(options->print_environment);
    CHECK_FALSE(Parse({})->print_environment);
}

// テストだけの命令 InjectInput を受け付ける入口。
TEST_CASE("--test-mode turns on the test-only entry")
{
    CHECK(Parse({"--editor", "127.0.0.1:7000", "--test-mode"})->test_mode);
    CHECK_FALSE(Parse({"--editor", "127.0.0.1:7000"})->test_mode);
}

TEST_CASE("bad values of the startup arguments are refused")
{
    CHECK_FALSE(Parse({"--editor-pid", "abc"}).has_value());
    CHECK_FALSE(Parse({"--connect-retry", "-1"}).has_value());
    CHECK_FALSE(Parse({"--session"}).has_value());
    CHECK_FALSE(Parse({"--session", ""}).has_value());
    // GPU に描かないのは、エディタにつなぐときだけ。
    CHECK_FALSE(Parse({"--null-render"}).has_value());
}

// 起動時に GUID の表を作るプロジェクトの根。
TEST_CASE("--project-dir gives the project root for the GUID table")
{
    const auto options = Parse({"--project-dir", "C:/Work/Game"});
    REQUIRE(options.has_value());
    REQUIRE(options->project_dir.has_value());
    CHECK(options->project_dir->generic_string() == "C:/Work/Game");
    CHECK_FALSE(Parse({}).value().project_dir.has_value());
    CHECK_FALSE(Parse({"--project-dir"}).has_value());
}

// 故障の注入（テスト用）
TEST_CASE("--fault corrupt takes <guid>:<field>, and other forms are refused")
{
    const auto options = Parse({"--fault", "corrupt=000000000000000000000000000000a1:localPosition"});
    REQUIRE(options.has_value());
    CHECK(options->fault_corrupt == "000000000000000000000000000000a1:localPosition");
    CHECK_FALSE(Parse({"--fault", "corrupt=nope"}).has_value());
    CHECK_FALSE(Parse({"--fault", "drop-seq=3"}).has_value());
    CHECK_FALSE(Parse({"--fault"}).has_value());
}

// --animation-time と --play。
TEST_CASE("--animation-time and --play are read")
{
    const auto options = Parse({"--scene", "test_animation_pose", "--animation-time", "0.5", "--play"});
    REQUIRE(options.has_value());
    REQUIRE(options->animation_time.has_value());
    CHECK(*options->animation_time == doctest::Approx(0.5));
    CHECK(options->play);
    const auto none = Parse({"--scene", "test_animation_pose"});
    REQUIRE(none.has_value());
    CHECK_FALSE(none->animation_time.has_value());
    CHECK_FALSE(none->play);
    CHECK_FALSE(Parse({"--animation-time", "abc"}).has_value());
    CHECK_FALSE(Parse({"--animation-time"}).has_value());
}

// --fixed-delta と --capture-texture。
TEST_CASE("--fixed-delta and --capture-texture are read")
{
    const auto options =
        Parse({"--scene", "test_animation_pose", "--fixed-delta", "0.0166667", "--capture-texture", "MotionVectors"});
    REQUIRE(options.has_value());
    REQUIRE(options->fixed_delta.has_value());
    CHECK(*options->fixed_delta == doctest::Approx(0.0166667));
    REQUIRE(options->capture_texture.has_value());
    CHECK(*options->capture_texture == "MotionVectors");
    const auto none = Parse({"--scene", "test_animation_pose"});
    REQUIRE(none.has_value());
    CHECK_FALSE(none->fixed_delta.has_value());
    CHECK_FALSE(none->capture_texture.has_value());
    CHECK_FALSE(Parse({"--fixed-delta", "abc"}).has_value());
    CHECK_FALSE(Parse({"--fixed-delta"}).has_value());
    CHECK_FALSE(Parse({"--capture-texture", "NoSuchTexture"}).has_value());
    CHECK_FALSE(Parse({"--capture-texture"}).has_value());
}

// パスごとの GPU 時間を書き出す引数。
TEST_CASE("--pass-timings and --resolution are read")
{
    const auto options = Parse({"--scene", "test_sponza", "--resolution", "1920x1080", "--frames", "180",
                                "--pass-timings", "Build/pass_timings.json"});
    REQUIRE(options.has_value());
    REQUIRE(options->resolution.has_value());
    CHECK(options->resolution->width == 1920);
    CHECK(options->resolution->height == 1080);
    REQUIRE(options->pass_timings_path.has_value());
    CHECK(options->pass_timings_path->generic_string() == "Build/pass_timings.json");
    CHECK(options->frame_count == 180);
}

// FR-GI-02: パストレーサの引数。
TEST_CASE("--path-tracer-display is read")
{
    const auto options = Parse({"--scene", "test_cornell_box", "--path-tracer", "all", "--path-tracer-display"});
    REQUIRE(options.has_value());
    CHECK(options->path_tracer_display);
    const auto defaults = Parse({"--scene", "test_cornell_box", "--path-tracer", "all"});
    REQUIRE(defaults.has_value());
    CHECK_FALSE(defaults->path_tracer_display);
}

TEST_CASE("--path-tracer, --spp and --seed are read")
{
    const auto options =
        Parse({"--scene", "test_cornell_box", "--path-tracer", "indirect-diffuse", "--spp", "256", "--seed", "7"});
    REQUIRE(options.has_value());
    REQUIRE(options->path_tracer.has_value());
    CHECK(*options->path_tracer == "indirect-diffuse");
    CHECK(options->path_tracer_spp == 256);
    CHECK(options->path_tracer_seed == 7);

    const auto defaults = Parse({"--scene", "test_cornell_box", "--path-tracer", "all"});
    REQUIRE(defaults.has_value());
    REQUIRE(defaults->path_tracer.has_value());
    CHECK(*defaults->path_tracer == "all");
    CHECK(defaults->path_tracer_spp == 4096);
    CHECK(defaults->path_tracer_seed == 1);
}

TEST_CASE("--path-tracer rejects an unknown mode and --spp rejects 0 and non-numbers")
{
    CHECK_FALSE(Parse({"--scene", "test_cornell_box", "--path-tracer", "direct"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_cornell_box", "--path-tracer", "all", "--spp", "0"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_cornell_box", "--path-tracer", "all", "--spp", "many"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_cornell_box", "--path-tracer", "all", "--seed", "x"}).has_value());
}

TEST_CASE("--resolution rejects a value that is not <width>x<height>")
{
    CHECK_FALSE(Parse({"--scene", "test_sponza", "--resolution", "1920"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_sponza", "--resolution", "0x1080"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_sponza", "--resolution", "1920x"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_sponza", "--resolution", "axb"}).has_value());
}

// エディタが保存したシーンを単体で描く（--scene の ECS のテストシーンが、このファイルを読む）。
TEST_CASE("--scene-file is read with --scene, and needs it")
{
    const auto options = Parse({"--scene", "test_primitives", "--scene-file", "C:/temp/saved.scene"});
    REQUIRE(options.has_value());
    REQUIRE(options->scene_file.has_value());
    CHECK(options->scene_file->generic_string() == "C:/temp/saved.scene");
    CHECK_FALSE(Parse({"--scene-file", "C:/temp/saved.scene"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_primitives", "--scene-file"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_primitives"})->scene_file.has_value());
}

TEST_CASE("--pass-timings needs --scene")
{
    CHECK_FALSE(Parse({"--pass-timings", "out.json"}).has_value());
}

// --pix は PIX の DLL を読み込む。--pix-capture は、ヘッドレスで 2 フレーム目を撮る（テスト用）。
TEST_CASE("--pix is read, and --pix-capture needs --pix and --scene")
{
    const auto plain = Parse({"--scene", "test_triangle"});
    REQUIRE(plain.has_value());
    CHECK_FALSE(plain->pix);
    CHECK_FALSE(plain->pix_capture);

    const auto only_pix = Parse({"--pix"});
    REQUIRE(only_pix.has_value());
    CHECK(only_pix->pix);

    const auto capture = Parse({"--pix", "--scene", "test_triangle", "--frames", "2", "--pix-capture"});
    REQUIRE(capture.has_value());
    CHECK(capture->pix_capture);

    CHECK_FALSE(Parse({"--scene", "test_triangle", "--pix-capture"}).has_value());
    CHECK_FALSE(Parse({"--pix", "--pix-capture"}).has_value());
}

// 値の変更から Scene View に出るまでの遅れの測定。
TEST_CASE("--measure-latency takes the output file and needs an editor and a GPU")
{
    const auto options = Parse({"--editor", "127.0.0.1:7000", "--measure-latency", "latency.json"});
    REQUIRE(options.has_value());
    REQUIRE(options->measure_latency_path.has_value());
    CHECK(options->measure_latency_path->generic_string() == "latency.json");
    CHECK_FALSE(Parse({"--editor", "127.0.0.1:7000"})->measure_latency_path.has_value());

    CHECK_FALSE(Parse({"--editor", "127.0.0.1:7000", "--measure-latency"}).has_value());
    CHECK_FALSE(Parse({"--measure-latency", "latency.json"}).has_value());
    // --null-render は絵を描かないので、遅れを測れない。
    CHECK_FALSE(
        Parse({"--editor", "127.0.0.1:7000", "--null-render", "--measure-latency", "latency.json"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_triangle", "--measure-latency", "latency.json"}).has_value());
}

// --editor-overlay は、エディタ用の表示を描く。値（`,` 区切りの GUID）は選択アウトラインを描くエンティティ。
TEST_CASE("--editor-overlay draws the editor overlay and takes an optional list of selected entities")
{
    const auto plain = Parse({"--scene", "test_overlay", "--editor-overlay"});
    REQUIRE(plain.has_value());
    CHECK(plain->editor_overlay);
    CHECK(plain->overlay_selection.empty());

    const auto with_selection =
        Parse({"--scene", "test_primitives", "--editor-overlay",
               "a6000000000000000000000000000004,a6000000000000000000000000000005", "--frames", "1"});
    REQUIRE(with_selection.has_value());
    CHECK(with_selection->editor_overlay);
    REQUIRE(with_selection->overlay_selection.size() == 2);
    CHECK(with_selection->overlay_selection[0].ToString() == "a6000000000000000000000000000004");
    CHECK(with_selection->overlay_selection[1].ToString() == "a6000000000000000000000000000005");
    CHECK(with_selection->frame_count == 1);

    CHECK_FALSE(Parse({"--scene", "test_overlay"})->editor_overlay);
}

TEST_CASE("--editor-overlay needs --scene and a list of GUIDs")
{
    CHECK_FALSE(Parse({"--editor-overlay"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_overlay", "--editor-overlay", "not-a-guid"}).has_value());
    CHECK_FALSE(
        Parse({"--scene", "test_overlay", "--editor-overlay", "a6000000000000000000000000000004,zz"}).has_value());
}

// バリアの方式を選ぶ引数と、2 つの設定を比べる引数。
TEST_CASE("--barrier-mode defaults to enhanced and reads legacy and enhanced")
{
    using SDEngine::RenderHardwareInterface::BarrierMode;
    const auto by_default = Parse({"--scene", "test_sponza"});
    REQUIRE(by_default.has_value());
    CHECK(by_default->barrier_mode == BarrierMode::Enhanced);
    const auto legacy = Parse({"--scene", "test_sponza", "--barrier-mode", "legacy"});
    REQUIRE(legacy.has_value());
    CHECK(legacy->barrier_mode == BarrierMode::Legacy);
    CHECK_FALSE(Parse({"--scene", "test_sponza", "--barrier-mode", "fast"}).has_value());
}

TEST_CASE("--compare-variants reads the setting and two values and checks them")
{
    const auto options = Parse({"--scene", "test_sponza", "--compare-variants", "barrier-mode=legacy,enhanced"});
    REQUIRE(options.has_value());
    REQUIRE(options->compare_variants.has_value());
    CHECK(options->compare_variants->setting == "barrier-mode");
    CHECK(options->compare_variants->value_a == "legacy");
    CHECK(options->compare_variants->value_b == "enhanced");
    // 形が違う、知らない設定、知らない値、--scene なしは止める。
    CHECK_FALSE(Parse({"--scene", "test_sponza", "--compare-variants", "barrier-mode=legacy"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_sponza", "--compare-variants", "unknown=a,b"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_sponza", "--compare-variants", "barrier-mode=legacy,fast"}).has_value());
    CHECK_FALSE(Parse({"--compare-variants", "barrier-mode=legacy,enhanced"}).has_value());
}

// デモの通し再生の引数。
TEST_CASE("play with day length and fixed delta derives the frame count from time 0 to 1")
{
    const auto options =
        Parse({"--scene", "demo_outdoor", "--play", "--day-length", "60", "--fixed-delta", "0.0333333"});
    REQUIRE(options.has_value());
    REQUIRE(options->day_length.has_value());
    CHECK(*options->day_length == doctest::Approx(60.0));
    CHECK(options->frame_count == 1801);
    // --frames があれば、そちらを使う。
    const auto explicit_frames = Parse(
        {"--scene", "demo_outdoor", "--play", "--day-length", "60", "--fixed-delta", "0.0333333", "--frames", "5"});
    REQUIRE(explicit_frames.has_value());
    CHECK(explicit_frames->frame_count == 5);
    // 数でない値、0 以下の値は止める。
    CHECK_FALSE(Parse({"--scene", "demo_outdoor", "--play", "--day-length", "abc"}).has_value());
    CHECK_FALSE(Parse({"--scene", "demo_outdoor", "--play", "--day-length", "0"}).has_value());
}

TEST_CASE("frame stats without play is an argument error")
{
    CHECK_FALSE(Parse({"--scene", "demo_outdoor", "--frame-stats", "out.csv"}).has_value());
    const auto options = Parse({"--scene", "demo_outdoor", "--play", "--frame-stats", "out.csv"});
    REQUIRE(options.has_value());
    REQUIRE(options->frame_stats_path.has_value());
    CHECK(*options->frame_stats_path == std::filesystem::path("out.csv"));
}

TEST_CASE("day length rejects inf and frame counts beyond uint32")
{
    CHECK_FALSE(Parse({"--scene", "demo_outdoor", "--play", "--day-length", "inf"}).has_value());
    CHECK_FALSE(
        Parse({"--scene", "demo_outdoor", "--play", "--day-length", "1e300", "--fixed-delta", "0.001"}).has_value());
}

TEST_CASE("scene given as a scene file path opens that file")
{
    const auto options = Parse({"--scene", "Assets/Scenes/demo_outdoor.scene", "--play"});
    REQUIRE(options.has_value());
    REQUIRE(options->scene_file.has_value());
    CHECK(*options->scene_file == std::filesystem::path("Assets/Scenes/demo_outdoor.scene"));
    // テストシーンの名前は、ファイルにしない。
    const auto named = Parse({"--scene", "test_triangle"});
    REQUIRE(named.has_value());
    CHECK_FALSE(named->scene_file.has_value());
    // .scene のパスと --scene-file の両方は、どちらかを黙って選ばずに誤りにする。
    CHECK_FALSE(
        Parse({"--scene", "Assets/Scenes/demo_outdoor.scene", "--scene-file", "C:/temp/saved.scene"}).has_value());
}

// パネルの名前に / を含んでも（「Post / TAA」）、= の前の最後の / でウィジェットと分ける。
TEST_CASE("--debug-widget splits the panel and the widget at the last slash before the equals sign")
{
    const auto options = Parse({"--scene", "test_animation_pose", "--debug-widget", "Post / TAA/exposureHistogram=true",
                                "--debug-widget", "Post / TAA/freezeJitter=true"});
    REQUIRE(options.has_value());
    REQUIRE(options->debug_widgets.size() == 2);
    CHECK(options->debug_widgets[0].panel == "Post / TAA");
    CHECK(options->debug_widgets[0].widget == "exposureHistogram");
    CHECK(options->debug_widgets[0].value == "true");
    CHECK(options->debug_widgets[1].widget == "freezeJitter");
    // 解析は値を返すだけで、パネルへの適用は ApplyDebugWidgets が行う。
    REQUIRE(SDEngine::ApplyDebugWidgets(*options).has_value());
    CHECK(SDEngine::RenderPipeline::GetPostTaaDebugSettings().show_exposure_histogram);
    CHECK(SDEngine::RenderPipeline::GetPostTaaDebugSettings().freeze_jitter);
    SDEngine::RenderPipeline::GetPostTaaDebugSettings() = {};
    CHECK_FALSE(Parse({"--scene", "test_animation_pose", "--debug-widget", "noslash=1"}).has_value());
}

TEST_CASE("applying --debug-widget to an unknown panel or widget is an argument error")
{
    const auto options = Parse({"--scene", "test_animation_pose", "--debug-widget", "no such panel/x=1"});
    REQUIRE(options.has_value());
    const auto applied = SDEngine::ApplyDebugWidgets(*options);
    REQUIRE_FALSE(applied.has_value());
    CHECK(applied.error() == "--debug-widget のパネルが無い: no such panel");

    const auto unknown_widget = Parse({"--scene", "test_animation_pose", "--debug-widget", "Post / TAA/nosuch=1"});
    REQUIRE(unknown_widget.has_value());
    const auto refused = SDEngine::ApplyDebugWidgets(*unknown_widget);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == "--debug-widget の値を受け付けない: Post / TAA/nosuch=1");
}

TEST_CASE("--upscaler fixes the upscaler and accepts only taau, fsr, dlss and xess")
{
    using SDEngine::RenderPipeline::UpscalerKind;
    const auto none = Parse({"--scene", "test_taa"});
    REQUIRE(none.has_value());
    CHECK_FALSE(none->upscaler.has_value());
    const std::vector<std::pair<std::string_view, UpscalerKind>> names = {
        {"taau", UpscalerKind::TemporalAntiAliasingUpscale},
        {"fsr", UpscalerKind::Fsr},
        {"dlss", UpscalerKind::Dlss},
        {"xess", UpscalerKind::Xess}};
    for (const auto& [name, kind] : names)
    {
        const auto options = Parse({"--scene", "test_taa", "--upscaler", name});
        REQUIRE(options.has_value());
        REQUIRE(options->upscaler.has_value());
        CHECK(*options->upscaler == kind);
    }
    CHECK_FALSE(Parse({"--scene", "test_taa", "--upscaler", "taa"}).has_value());
    CHECK_FALSE(Parse({"--upscaler", "taau"}).has_value());
}

TEST_CASE("--render-scale reads a number and is a --compare-variants setting")
{
    const auto none = Parse({"--scene", "test_taa"});
    REQUIRE(none.has_value());
    CHECK_FALSE(none->render_scale.has_value());
    const auto options = Parse({"--scene", "test_taa", "--resolution", "1920x1080", "--render-scale", "0.6666667"});
    REQUIRE(options.has_value());
    REQUIRE(options->render_scale.has_value());
    CHECK(*options->render_scale == doctest::Approx(0.6666667f));
    CHECK_FALSE(Parse({"--scene", "test_taa", "--render-scale", "half"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_taa", "--render-scale", "0"}).has_value());
    CHECK_FALSE(Parse({"--render-scale", "0.5"}).has_value());

    const auto variants = Parse({"--scene", "test_taa", "--compare-variants", "render-scale=1,0.6666667"});
    REQUIRE(variants.has_value());
    REQUIRE(variants->compare_variants.has_value());
    CHECK(variants->compare_variants->setting == "render-scale");
    CHECK_FALSE(Parse({"--scene", "test_taa", "--compare-variants", "render-scale=1,x"}).has_value());
}

TEST_CASE("--variant-tolerance names the tolerance row and needs --compare-variants")
{
    const auto options = Parse({"--scene", "test_taa", "--compare-variants", "render-scale=1,0.6666667",
                                "--variant-tolerance", "upscaler_flip_mean"});
    REQUIRE(options.has_value());
    REQUIRE(options->variant_tolerance.has_value());
    CHECK(*options->variant_tolerance == "upscaler_flip_mean");
    CHECK_FALSE(Parse({"--scene", "test_taa", "--variant-tolerance", "upscaler_flip_mean"}).has_value());
}

TEST_CASE("CommandLine: --variant-repeat is 1 by default, at least 1, and needs --compare-variants")
{
    const auto plain = Parse({"--scene", "test_taa", "--compare-variants", "async-compute=off,on"});
    REQUIRE(plain.has_value());
    CHECK(plain->variant_repeat == 1);
    const auto repeated =
        Parse({"--scene", "test_taa", "--compare-variants", "async-compute=off,on", "--variant-repeat", "5"});
    REQUIRE(repeated.has_value());
    CHECK(repeated->variant_repeat == 5);
    for (const std::string_view bad : {"0", "-1", "x", "1.5"})
    {
        CAPTURE(bad);
        CHECK_FALSE(
            Parse({"--scene", "test_taa", "--compare-variants", "async-compute=off,on", "--variant-repeat", bad})
                .has_value());
    }
    CHECK_FALSE(Parse({"--scene", "test_taa", "--variant-repeat", "5"}).has_value());
}

// --count-allocations は、60 フレームを捨てて続く 600 フレームの確保を数える（NFR-11）。
TEST_CASE("--count-allocations counts the heap allocations of a headless run and draws 660 frames by default")
{
    const auto plain = Parse({"--scene", "test_primitives"});
    REQUIRE(plain.has_value());
    CHECK_FALSE(plain->count_allocations);

    const auto counted = Parse({"--scene", "test_primitives", "--count-allocations"});
    REQUIRE(counted.has_value());
    CHECK(counted->count_allocations);
    CHECK(counted->frame_count == 660);

    const auto longer = Parse({"--scene", "test_primitives", "--count-allocations", "--frames", "700"});
    REQUIRE(longer.has_value());
    CHECK(longer->frame_count == 700);
}

TEST_CASE("--count-allocations is refused without --scene, with too few frames or with --compare-variants")
{
    CHECK_FALSE(Parse({"--count-allocations"}).has_value());
    CHECK_FALSE(Parse({"--scene", "test_primitives", "--count-allocations", "--frames", "659"}).has_value());
    CHECK_FALSE(
        Parse({"--scene", "test_taa", "--count-allocations", "--compare-variants", "render-scale=1,0.5"}).has_value());
}

TEST_CASE("--volume-profile reads the path of the default profile to lay under the scene volumes")
{
    const auto plain = Parse({"--scene", "test_primitives"});
    REQUIRE(plain.has_value());
    CHECK_FALSE(plain->volume_profile.has_value());

    const auto replaced = Parse({"--scene", "test_primitives", "--volume-profile", "Tests/Scenes/a.volumeprofile"});
    REQUIRE(replaced.has_value());
    REQUIRE(replaced->volume_profile.has_value());
    CHECK(replaced->volume_profile->generic_string() == "Tests/Scenes/a.volumeprofile");

    CHECK_FALSE(Parse({"--scene", "test_primitives", "--volume-profile"}).has_value());
}

TEST_CASE("CommandLine: --async-compute を付けないときは off")
{
    const auto options = Parse({});
    REQUIRE(options.has_value());
    CHECK_FALSE(options->async_compute);
}

TEST_CASE("CommandLine: --async-compute on で on になる")
{
    const auto options = Parse({"--async-compute", "on"});
    REQUIRE(options.has_value());
    CHECK(options->async_compute);
}

TEST_CASE("CommandLine: --run-tests reads the project, the result file and the filter")
{
    for (const bool with_filter : {true, false})
    {
        CAPTURE(with_filter);
        std::vector<std::string_view> arguments = {"--run-tests", "edit", "--project-dir", "P", "--test-results", "R"};
        if (with_filter)
        {
            arguments.insert(arguments.end(), {"--test-filter", "Foo"});
        }
        const auto options = Parse(arguments);
        REQUIRE(options.has_value());
        CHECK(options->run_tests == SDEngine::ScriptTestMode::Edit);
        CHECK(options->project_dir == std::filesystem::path("P"));
        CHECK(options->test_results_path == std::filesystem::path("R"));
        CHECK(options->test_filter == (with_filter ? std::optional<std::string>("Foo") : std::nullopt));
    }
}

TEST_CASE("CommandLine: --run-tests play selects the PlayMode tests")
{
    const auto options = Parse({"--run-tests", "play", "--project-dir", "P", "--test-results", "R"});
    REQUIRE(options.has_value());
    CHECK(options->run_tests == SDEngine::ScriptTestMode::Play);
}

TEST_CASE("CommandLine: --run-tests refuses bad combinations")
{
    struct Case
    {
        std::vector<std::string_view> arguments;
        // 失敗の文に、すべて入る文字。
        std::vector<std::string_view> expected;
    };
    // 基本の列は --run-tests edit --project-dir P --test-results R。別の理由の失敗で合格しないよう、
    // 1 通りに誤りを 1 つだけ入れる。
    const std::vector<Case> cases = {
        {{"--run-tests", "edit", "--project-dir", "P"}, {"--run-tests", "--test-results"}},
        {{"--run-tests", "edit", "--test-results", "R"}, {"--run-tests", "--project-dir"}},
        {{"--run-tests", "abc", "--project-dir", "P", "--test-results", "R"}, {"--run-tests", "abc"}},
        {{"--run-tests", "edit", "--project-dir", "P", "--test-results", "R", "--test-filter", "["}, {"--test-filter"}},
        {{"--test-filter", "Foo"}, {"--run-tests", "--test-filter"}},
        {{"--test-results", "R"}, {"--run-tests", "--test-results"}},
        {{"--run-tests", "edit", "--project-dir", "P", "--test-results", "R", "--scene", "S"},
         {"--run-tests", "--scene"}},
        {{"--run-tests", "edit", "--project-dir", "P", "--test-results", "R", "--editor", "127.0.0.1:5000"},
         {"--run-tests", "--editor"}},
        // --visual-images も付けるのは、--visual-item との組の検査で失敗させないため。
        {{"--run-tests", "edit", "--project-dir", "P", "--test-results", "R", "--visual-item", "V", "--visual-images",
          "I"},
         {"--run-tests", "--visual-item"}},
        {{"--run-tests", "edit", "--project-dir", "P", "--test-results", "R", "--print-environment"},
         {"--run-tests", "--print-environment"}},
        {{"--run-tests", "edit", "--project-dir", "P", "--test-results", "R", "--emit-protocol", "D"},
         {"--run-tests", "--emit-protocol"}},
        {{"--run-tests", "edit", "--project-dir", "P", "--test-results", "R", "--emit-script-schema", "D"},
         {"--run-tests", "--emit-script-schema"}},
        {{"--run-tests", "edit", "--project-dir", "P", "--test-results", "R", "--dump-debug-overlay", "D"},
         {"--run-tests", "--dump-debug-overlay"}},
    };
    REQUIRE(Parse({"--run-tests", "edit", "--project-dir", "P", "--test-results", "R"}).has_value());
    for (size_t index = 0; index < cases.size(); ++index)
    {
        CAPTURE(index);
        SDEngine::Result<SDEngine::CommandLineOptions, std::string> options = SDEngine::CommandLineOptions{};
        REQUIRE_NOTHROW(options = Parse(cases[index].arguments));
        REQUIRE_FALSE(options.has_value());
        for (const std::string_view expected : cases[index].expected)
        {
            CAPTURE(options.error());
            CHECK(options.error().find(expected) != std::string::npos);
        }
    }
}
