#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Guid.h"
#include "Core/Result.h"
#include "EditorLink/EditorSession.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"
#include "RenderPipeline/Upscale/UpscalerKind.h"
#include "RenderHardwareInterface/BarrierMode.h"
#include "Runtime/ScriptTestRunner.h"

namespace SDEngine
{
    struct Resolution
    {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // --compare-variants <設定>=<値A>,<値B>。同じシーンを 2 つの設定で順に描いて比べる。<設定>
    // は、同じ名前の 起動の引数（--barrier-mode など）と同じ関数（ApplyVariantSetting）で当てる。
    struct VariantComparisonRequest
    {
        std::string setting;
        std::string value_a;
        std::string value_b;
    };

    struct CommandLineOptions
    {
        // 0 は、ウィンドウが閉じられるまで描き続ける。--scene のときは 1 フレームとして扱う。
        uint32_t frame_count = 0;
        bool debug_layer = false;
        // GPU-Based Validation は遅いので、付けたときだけ有効にする。
        bool gpu_validation = false;
        // --editor のとき、CaptureFrame の依頼があるあいだだけ描き、1 フレームの経過時間を固定する。画像テストが、
        // 描くフレームの数を時間でなく依頼で決めて、毎回同じ絵を撮るためのもの。
        bool capture_lockstep = false;
        // D3D12 のデバイスを作る前に PIX の GPU キャプチャ用の DLL を読み込む。PIX が無ければ、
        // 警告を出して通常どおり動く。
        bool pix = false;
        // --scene のとき、2 フレーム目を PIX でキャプチャし、Build/Captures/ に .wpix を書く（--pix
        // と一緒に使う。--frames は 2 以上。テスト用）。
        bool pix_capture = false;
        // 窓を作らず、このテストシーンを描画先のテクスチャに描く。
        std::optional<std::string> scene;
        // --scene の ECS のテストシーンが読むシーンのファイル（YAML）。無ければ Tests/Scenes/<名前>.scene。
        // エディタが保存したシーンを、単体で描くために使う。
        std::optional<std::filesystem::path> scene_file;
        std::optional<std::filesystem::path> capture_path;
        std::optional<std::filesystem::path> compare_path;
        // シェーダを読み、見張るフォルダ。無ければ、元のフォルダ Runtime/Shaders/、それも無ければ exe
        // の隣の Shaders/。
        std::optional<std::filesystem::path> shader_dir;
        // Tests/Data/ の場所（テストシーンが Sponza などを読む）。無ければ exe の場所から上へたどって探す。
        std::optional<std::filesystem::path> data_dir;
        // プロジェクトの根（Assets/ のあるフォルダ）。起動時に、Assets/ の .meta を読んで GUID
        // の表を作る。 無ければ、exe の場所から上へたどって見つけた、SDEngine.slnx のあるフォルダの下の
        // Samples/Demo。それも無ければ、表は作らない。
        std::optional<std::filesystem::path> project_dir;
        // GUID の表に足す走査のフォルダ（--asset-root。何回でも付けられる）。project_dir（無ければ
        // Tests/Data） からの相対か、その下の絶対パス。既定の Assets/ に足す。
        std::vector<std::filesystem::path> asset_roots;
        // 使う Render Pipeline Asset（--render-pipeline-asset）。相対なら、窓はプロジェクトの根から、
        // ヘッドレスはリポジトリの根（--project-dir があればそこ）から。無ければ、
        // 今のとおりプロジェクトの Assets/Settings から選ぶ（テストシーンは既定値）。
        std::optional<std::filesystem::path> render_pipeline_asset;
        // シーンの Volume の下に敷く Default Profile を、この Volume Profile に替える（--volume-profile）。相対なら
        // リポジトリの根から。シーンのファイルを変えずに、効果を足した状態を測るのに使う。--scene のときだけ効く。
        std::optional<std::filesystem::path> volume_profile;
        // 窓に描くとき、三角形の代わりに、この glTF を簡易ライティングで描く。
        std::optional<std::filesystem::path> gltf_path;
        // --scene の描画先の大きさ（<幅>x<高さ>）。無ければ、テストシーンごとの既定の大きさ。
        std::optional<Resolution> resolution;
        // --scene の描画モードとデバッグ表示（--draw-mode shaded / wireframe / shaded-wireframe、--debug-view
        // none / albedo / normal）。無ければ Shaded と None。
        RenderPipeline::DrawMode draw_mode = RenderPipeline::DrawMode::Shaded;
        RenderPipeline::DebugViewMode debug_view_mode = RenderPipeline::DebugViewMode::None;
        // --debug-widget <パネル>/<ウィジェット>=<値>（何回でも。--scene と一緒）。解析では適用しない。
        // ApplyDebugWidgets を呼ぶと、パネルに適用する。
        struct DebugWidgetArgument
        {
            std::string panel;
            std::string widget;
            std::string value;
        };
        std::vector<DebugWidgetArgument> debug_widgets;
        // --scene のとき、最初の 120 フレームを捨てた残りのフレームの、パスごとの GPU 時間の平均と判定を、この JSON
        // に書く。
        std::optional<std::filesystem::path> pass_timings_path;
        // --scene のとき、最後のフレームの自動露出の EV、Scene Color から CPU で数えたヒストグラムの度数、
        // Exposure の設定を、この JSON に書く。
        std::optional<std::filesystem::path> report_exposure_path;
        // リソースバリアの方式（--barrier-mode <legacy|enhanced>）。既定は enhanced。GPU が Enhanced Barriers
        // に対応しないときは、起動のときにログを書いて legacy にする。
        RenderHardwareInterface::BarrierMode barrier_mode = RenderHardwareInterface::BarrierMode::Enhanced;
        // 非同期コンピュート（--async-compute <on|off>）。既定は off。off なら compute のパスも graphics で描く。
        // on は今のところ off より遅い。on の性能の判定が通るまで、既定にしない。
        bool async_compute = false;
        // SCGI の Trace の版（--surface-cache-trace <ray-query|ser>）。既定は ray-query。ser を使えない環境では
        // 終了コード 5（SKIP）で終える。
        RenderPipeline::SurfaceCacheTraceMode surface_cache_trace = RenderPipeline::SurfaceCacheTraceMode::RayQuery;
        // --scene のとき、最後のフレームの RenderGraph（パスとキュー）を、この JSON に書く。
        std::optional<std::filesystem::path> dump_render_graph_path;
        // --scene のとき、同じシーンを 2 つの設定で描いて画像を比べる。--pass-timings があれば、設定ごとの
        // GPU フレーム時間も測る。
        std::optional<VariantComparisonRequest> compare_variants;
        // --scene のとき、ビジュアルテストの 1 つの項目（項目の JSON）を実行する。組の画像を撮り、VRT
        // と応答の検査をする。
        std::optional<std::filesystem::path> visual_item;
        // --visual-item が判定する、撮った画像のフォルダ。
        std::optional<std::filesystem::path> visual_images;
        // --compare-variants の判定に使う tolerances.json の行の名前（--variant-tolerance）。無ければ画像テストの行
        // （image_test.mean_absolute_error と max_error）。
        std::optional<std::string> variant_tolerance;
        // --variant-repeat <回数>（1 以上）。--compare-variants の 2 つの設定を、交互にこの回数ずつ描く。1 回の
        // フレーム時間はばらつくので、回ごとの値の中央値で比べるために使う。
        uint32_t variant_repeat = 1;
        // --render-scale <値>（0 より大きく 1 以下）。出力の大きさに掛けた内部解像度で描き、アップスケーラで出力の
        // 大きさに戻す。無ければ Render Pipeline Asset の Render Scale。--scene のときだけ効く。
        std::optional<float> render_scale;
        // --upscaler <taau|fsr|dlss|xess>。優先順位を無視してこの方式に固定する。使えなければ終了コード 5（SKIP）。
        std::optional<RenderPipeline::UpscalerKind> upscaler;
        // 空でないときは、protocol.json と schema.json をこのフォルダに書いて終わる（D3D12 もウィンドウも作らない）。
        std::string emit_protocol_directory;
        // 値があるときは、プロジェクトのスクリプトの DLL が登録した型だけの schema.json をこのファイルに書いて終わる
        // （D3D12 もウィンドウも作らない）。
        std::optional<std::filesystem::path> emit_script_schema_path;
        // 値があるときは、デバッグパネルの定義とオーバーレイの要素の一覧をこのファイルに書いて終わる
        // （D3D12 もウィンドウも作らない）。
        std::optional<std::filesystem::path> dump_debug_overlay_path;
        // ゲーム画面のデバッグのオーバーレイを、起動したときから出す。
        bool debug_overlay = false;
        // 値があるときは、D3D12 の初期化の前に、この 127.0.0.1:<port> のエディタにつなぐ。
        std::optional<EditorLink::Endpoint> editor_endpoint;
        // GPU に描かない（D3D12 のデバイスもウィンドウも作らない。統合テスト用）。--editor と一緒に使う。
        bool null_render = false;
        // エディタが起動のときに渡す乱数のトークン（128 bit の 16 進 32 桁）。Hello
        // で返す。開発用の入口（--no-spawn）では エディタも "dev" を使うので、無いときは "dev"。
        std::string session = "dev";
        // エディタのプロセス ID。このプロセスが終わったら、ランタイムも終わる（孤児の対策）。
        std::optional<uint32_t> editor_pid;
        // つなげなかったとき、最長この秒数のあいだ 100 ミリ秒おきに再試行する。0 は再試行しない。
        uint32_t connect_retry_seconds = 0;
        // --null-render のとき、RuntimeReady を送る前に待つミリ秒（テスト用。エディタの Connecting の表示を、UI
        // 自動化が 取りこぼさないようにする）。
        uint32_t init_delay_ms = 0;
        // 付けると、切断でも HelloReject でも終わらずに待つ（開発用）。
        bool no_exit_on_disconnect = false;
        // エディタにつないでも、エディタの入れ物に埋め込まず、単独の窓に描く（ブレークポイントで止めても
        // エディタが固まらない）。
        bool no_embed = false;
        // 動作環境（OS のビルド番号、GPU の名前、ドライバの版、RaytracingTier）を 1 行ずつ出して終える
        // （NFR-01、D-EDT-16。RunTests.bat の環境の節が読む）。
        bool print_environment = false;
        // 値の変更（SetFields）から Scene View の絵に出るまでの遅れを測り、100 組の N0、N1 をこの JSON に書く。
        // --editor と一緒に使う（GPU で描く。--null-render と --scene とは使えない）。
        std::optional<std::filesystem::path> measure_latency_path;
        // テスト用の入口を有効にする。テストだけの命令 InjectInput を受け付け、Scene View
        // のカメラは、フレームの時間では動かさず、InjectInput の Advance でだけ進める。
        bool test_mode = false;
        // エディタ用の表示（Editor Overlay と ImGui。グリッド、アイコン、選択アウトライン）も描く。--scene
        // と 一緒に使う。値（`,` 区切りの GUID）があれば、そのエンティティに選択アウトラインを描く。
        bool editor_overlay = false;
        // --count-allocations。61〜660 フレーム目のヒープ確保を数え、0
        // でなければ呼び出し元を出して失敗にする（NFR-11）。
        bool count_allocations = false;
        std::vector<Guid> overlay_selection;
        // `--fault corrupt=<guid>:<field>`（テスト用。故障の注入）。値は `<guid>:<field>` の部分。
        std::optional<std::string> fault_corrupt;
        // --scene のとき、描画の前に、全 Animator のクリップをこの秒の姿勢に 1 回当てる（テスト用）。
        std::optional<double> animation_time;
        // 1 フレームの経過時間を固定する（秒。テスト用）。--scene のときだけ効く。
        std::optional<double> fixed_delta;
        // --camera-motion <x>,<y>,<z>。2 フレーム目から毎フレーム、描くカメラの位置に足す量（m。テスト用）。
        // --scene のときだけ効く。
        std::optional<std::array<float, 3>> camera_motion;
        // 書き出す画像を、出力の代わりにこのリソースにする（今は "MotionVectors" だけ）。
        std::optional<std::string> capture_texture;
        // `--path-tracer <all|indirect-diffuse>`（FR-GI-02。テスト用）。--scene の画像をパストレーサで作る。
        std::optional<std::string> path_tracer;
        // `--spp`: パストレーサの目標のサンプル数。`--seed`: 乱数の種。--path-tracer のときだけ効く。
        uint32_t path_tracer_spp = 4096;
        uint32_t path_tracer_seed = 1;
        // true なら、パストレーサの PNG を Game View の既定の表示に合わせる（--path-tracer-display）。
        bool path_tracer_display = false;
        // --scene のとき、Play 状態にして始める（Animator などの Play 中だけ動くシステムを動かす）。
        bool play = false;
        // --scene のとき、シーンの全 TimeOfDay の Day Length をこの秒にする（通し再生用）。--play と --fixed-delta
        // があり --frames が無ければ、時刻 0 から 1 までのフレーム数 round(day_length / fixed_delta) + 1 を描く。
        std::optional<double> day_length;
        // --time-of-day <0〜1>: シーンの Time Of Day の時刻をこの値に固定する（再生しても進まない。FR-DEMO-02）。
        // --scene と一緒に使う。
        std::optional<double> fixed_time_of_day;
        // --indirect-diffuse-frames <N>: 間接拡散だけで描き（SCGI の比較用）、最後の N フレームの露出前の線形の色を
        // <capture の名前>_fNN.pfm に書く。最後のフレームは <capture>.pfm にも書く（FR-DEMO-02）。
        uint32_t indirect_diffuse_frames = 0;
        // --play のとき、毎フレームの NaN と Inf の数、平均輝度、ボーンの回転の変化をこの CSV
        // に書き、全フレームを判定する。
        std::optional<std::filesystem::path> frame_stats_path;
        // --run-tests <種類>。値があるときだけ、スクリプトのテストを実行する（D3D12 もウィンドウも作らない）。
        std::optional<ScriptTestMode> run_tests;
        // --test-results <パス>。テストの結果を書くファイル。--run-tests と一緒に使う。
        std::optional<std::filesystem::path> test_results_path;
        // --test-filter <正規表現>。--run-tests と一緒に使う。無ければ、すべてのテスト。
        std::optional<std::string> test_filter;
        // --persistent-data-dir <フォルダ>。値があれば、どの種類の起動でも保存のフォルダに使い、終わっても消さない。
        std::optional<std::filesystem::path> persistent_data_dir;
    };

    // 設定の名前（起動の引数の名前から "--" を除いたもの。今は
    // "barrier-mode"、"render-scale"、"async-compute"）と値から、options に当てる。知らない設定や値は
    // 理由（日本語）を返す。起動の引数と --compare-variants が同じ関数を使う。
    [[nodiscard]] Result<void, std::string> ApplyVariantSetting(CommandLineOptions& options, std::string_view setting,
                                                                std::string_view value);

    // 音の装置を使う実行か。自動の検査（--null-render、--capture-lockstep、--test-mode）では、音を出さない。
    [[nodiscard]] bool ShouldOpenAudioDevice(const CommandLineOptions& options);

    // 本物の保存のフォルダを使う起動か。自動テストとヘッドレスの起動では偽。
    // --persistent-data-dir は見ない。
    [[nodiscard]] bool ShouldUsePersistentData(const CommandLineOptions& options);

    // arguments は、プログラム名を除いた引数。失敗の理由（日本語）を返す。
    [[nodiscard]] Result<CommandLineOptions, std::string> ParseCommandLine(std::span<const std::string_view> arguments);
}
