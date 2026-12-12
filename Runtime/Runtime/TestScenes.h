#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Guid.h"
#include "Core/Result.h"
#include "RenderGraph/PassTimingAverager.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"
#include "RenderPipeline/Upscale/UpscalerKind.h"
#include "RenderHardwareInterface/BarrierMode.h"

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class PixCapture;
}

namespace SDEngine
{
    struct DemoRunStats;

    struct TestSceneImage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        // 上の行から詰めた RGBA8。
        std::vector<uint8_t> pixels;
        // 上の行から詰めた線形の RGB（float 3 つ）。パストレーサの画像だけが入れる（PFM に書く）。
        std::vector<float> linear_rgb;
        // --indirect-diffuse-frames: 最後の N フレームの露出前の線形の RGB（float 3 つ）。古い順。
        std::vector<std::vector<float>> linear_frames;
    };

    // テストシーンが、描くのに要るデータ（Sponza など）が無いときに返すエラー。Runtime.exe は理由付きの SKIP
    // の終了コード 5 で終える。
    constexpr HRESULT TEST_SCENE_DATA_MISSING = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x5D01);

    // Tests/Data/ の場所を差し替える（--data-dir）。差し替えなければ、exe の場所から上へたどって SDEngine.slnx を探し、
    // その直下の Tests/Data/ を使う。
    void SetTestDataDirectory(std::filesystem::path directory);

    // パスごとの GPU 時間を測る指定と、その結果。Render Graph のパスで描くテストシーンだけが測る。
    struct PassTimingCapture
    {
        // 最初に捨てるフレームの数と、そのあと平均するフレームの数。
        uint32_t discard_frames = 120;
        uint32_t window_frames = 60;
        // 結果。passes は、カリングされたパスを含む。
        RenderGraph::PassTimingResult result;
        // Reflection Probe の撮影のパスの GPU 時間（名前ごとの合計。撮ったときだけ。平均の対象ではない）。
        std::vector<RenderGraph::PassTiming> capture_passes;
        uint32_t sample_count = 0;
        // 平均したフレームでの、Graphics と Compute のパスが同時に動いた時間の平均（µs）と、キューの時計を
        // 突き合わせられたか（できなければ重なりは 0）。
        double queue_overlap_us = 0.0;
        bool clock_calibrated = false;
        // 描いた大きさ。
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // 描いたときのバリアの方式と本数。Render Graph のパスで描かないテストシーンは書かない。
    struct BarrierReport
    {
        RenderHardwareInterface::BarrierMode mode = RenderHardwareInterface::BarrierMode::Legacy;
        uint32_t count = 0;
        bool is_valid = false;
    };
    // 最後のフレームの自動露出の報告（--report-exposure）。露出の状態が無いシーンは書かない。
    struct ExposureReport
    {
        // ExposureState から読み戻した EV（最後のフレームの適応のあと）。
        float ev = 0.0f;
        // 最後のフレームの Scene Color から CPU で数えたヒストグラムの度数（GPU と同じ式）。
        std::vector<uint32_t> histogram;
        // ヒストグラムの EV の範囲。
        float histogram_ev_min = 0.0f;
        float histogram_ev_max = 0.0f;
        // 最後のフレームの Exposure の設定（mode は ExposureMode の値）。
        int32_t mode = 0;
        float limit_min = 0.0f;
        float limit_max = 0.0f;
        float low_percent = 0.0f;
        float high_percent = 0.0f;
        float compensation = 0.0f;
        bool is_valid = false;
    };

    struct TestSceneRequest
    {
        uint32_t frame_count = 1;
        // 0 は、テストシーンごとの既定の大きさ（--resolution）。
        uint32_t width = 0;
        uint32_t height = 0;
        // ECS のテストシーンが読むシーンのファイル。無ければ Tests/Scenes/<名前>.scene（--scene-file）。
        std::optional<std::filesystem::path> scene_file;
        // 無いときは測らない。
        PassTimingCapture* pass_timings = nullptr;
        // 無いときはキャプチャしない。pix_capture_frame のフレームの前後で OnFrameBegin と OnFrameEnd
        // を呼ぶ。
        RenderHardwareInterface::PixCapture* pix_capture = nullptr;
        // キャプチャするフレーム（0 から数える）。
        uint32_t pix_capture_frame = 0;
        // リソースバリアの方式。Render Graph のパスで描くテストシーンだけが当てる。使えない GPU では Legacy
        // にする。
        RenderHardwareInterface::BarrierMode barrier_mode = RenderHardwareInterface::BarrierMode::Legacy;
        // 描いたあとの、Render Graph の方式と最後のフレームで出したバリアの本数の置き場（無ければ書かない）。
        BarrierReport* barrier_report = nullptr;
        // Async Compute（--async-compute）。Render Graph のパスで描くテストシーンだけが当てる。
        bool async_compute = true;
        // SCGI の Trace の版（--surface-cache-trace）。Deferred 描画のテストシーンだけが当てる。
        RenderPipeline::SurfaceCacheTraceMode surface_cache_trace = RenderPipeline::SurfaceCacheTraceMode::RayQuery;
        // 最後のフレームの Render Graph の JSON の置き場（--dump-render-graph）。無ければ書かない。
        std::string* render_graph_dump = nullptr;
        // true なら、エディタ用の表示（Editor Overlay と ImGui）も描く。ECS のシーンのテストシーンだけ。
        bool editor_overlay = false;
        // 描画モードとデバッグ表示（--draw-mode、--debug-view）。ECS のシーンのテストシーンだけ。
        RenderPipeline::DrawMode draw_mode = RenderPipeline::DrawMode::Shaded;
        RenderPipeline::DebugViewMode debug_view_mode = RenderPipeline::DebugViewMode::None;
        // 選択アウトラインを描くエンティティの GUID。editor_overlay のときだけ使う。空なら、テストシーンごとの既定。
        std::vector<Guid> selection;
        // プロジェクトの根（--project-dir）。あれば、ECS のシーンのテストシーンは、Tests/Data とリポジトリの代わりに
        // ここを根にして <根>/Assets と asset_roots を走査し、相対のパスもここから引く。
        std::optional<std::filesystem::path> project_dir;
        // GUID の表に足す走査のフォルダ（--asset-root）。project_dir があればその中、無ければ Tests/Data の下の
        // ものだけが効く（それ以外は警告して無視）。
        std::vector<std::filesystem::path> asset_roots;
        // 使う Render Pipeline Asset（--render-pipeline-asset）。相対ならリポジトリの根（project_dir があればそこ）
        // から。無ければ、project_dir があるときだけ <根>/Assets/Settings から選び、それも無ければ既定値。
        // 影の設定と拡散項だけを当てる（FR-RND-09）。ECS のシーンのテストシーンだけ。
        std::optional<std::filesystem::path> render_pipeline_asset;
        // シーンの Volume の下に敷く Default Profile を、この Volume Profile に替える（--volume-profile）。相対なら
        // リポジトリの根から。ECS のシーンのテストシーンだけ。
        std::optional<std::filesystem::path> volume_profile;
        // 描画の前に、全 Animator をこの秒の姿勢にする（--animation-time）。値があれば、play が無い限り
        // 時間を進めない。
        std::optional<double> animation_time;
        // true なら、Play 状態でシステムを回す（--play）。
        bool play = false;
        // 値があれば、1 フレームの経過時間をこの秒に固定する（--fixed-delta）。
        std::optional<double> fixed_delta;
        // 値があれば、2 フレーム目から毎フレームの始めに、描くカメラの位置にこの量（m。x, y, z）を足す
        // （--camera-motion）。ECS のシーンのテストシーンだけ。
        std::optional<std::array<float, 3>> camera_motion;
        // true なら、書き出す画像を Motion Vectors にする（--capture-texture MotionVectors）。
        // R = 0.5 + 32 * x、G = 0.5 + 32 * y、B = 0（0〜1 に丸める。x と y は UV の単位）。
        bool capture_motion_vectors = false;
        // 値があれば、画像をパストレーサで作る（--path-tracer。"all" か "indirect-diffuse"）。
        // frame_count を見ず、path_tracer_spp まで回す。
        std::optional<std::string> path_tracer;
        uint32_t path_tracer_spp = 4096;
        uint32_t path_tracer_seed = 1;
        // true なら、パストレーサの PNG を、カメラの物理露出を掛けて sRGB にする（--path-tracer-display）。
        // Game View の既定の表示（Exposure が Physical Camera、Tonemapping が None）と比べられる画像になる。
        bool path_tracer_display = false;
        // 最後のフレームの自動露出の報告の置き場（--report-exposure）。無ければ読み戻さない。
        ExposureReport* exposure_report = nullptr;
        // 内部解像度の倍率（--render-scale、--compare-variants render-scale）。無ければ Render Pipeline Asset の値。
        std::optional<float> render_scale;
        // 固定するアップスケーラ（--upscaler）。無ければ優先順位の並びで選ぶ。
        std::optional<RenderPipeline::UpscalerKind> upscaler;
        // 0 より大きければ、全 Time Of Day の 1 日の長さ（秒）をこの値に置き換える（--day-length）。
        float day_length = 0.0f;
        // 全 Time Of Day の時刻をこの値に固定する（--time-of-day。FR-DEMO-02）。
        std::optional<float> fixed_time_of_day;
        // 0 より大きければ、間接拡散だけで描き、最後の N フレームの線形の色を linear_frames に入れる
        // （--indirect-diffuse-frames。FR-DEMO-02）。
        uint32_t indirect_diffuse_frames = 0;
        // 通し再生のフレームごとの記録の置き場（--frame-stats）。無ければ数えない。ECS のシーンのテストシーンだけ。
        DemoRunStats* demo_run_stats = nullptr;
        // true なら、ALLOCATION_COUNT_DISCARD_FRAMES 個のフレームを捨て、続く ALLOCATION_COUNTED_FRAMES 個の
        // フレームのヒープ確保を数える（--count-allocations。NFR-11）。
        bool count_allocations = false;
    };

    // ヒープ確保を数えるときに、初めに捨てるフレームの数と、数えるフレームの数（NFR-11）。
    constexpr uint32_t ALLOCATION_COUNT_DISCARD_FRAMES = 60;
    constexpr uint32_t ALLOCATION_COUNTED_FRAMES = 600;

    // request.frame_count 回描き、最後のフレームを読み戻して返す。失敗の理由はログに書いてから返す。
    using RenderTestSceneFunction = Result<TestSceneImage> (*)(RenderHardwareInterface::Device& device,
                                                               const TestSceneRequest& request);

    // C++ で組み立てたテストシーンの表。シーンのファイルができたら、
    // Tests/Scenes/<名前>.scene を読む形に置き換える。名前が .scene で終われば、
    // TestSceneRequest::scene_file を開く関数を返す（デモのシーン）。
    [[nodiscard]] std::optional<RenderTestSceneFunction> FindTestScene(std::string_view name);

    // Tests/Data/（--data-dir の差し替えを含む）。tolerances.json はこの 1 つ上にある。
    [[nodiscard]] std::filesystem::path GetTestDataDirectory();
}
