#pragma once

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
#include "RenderHardwareInterface/BarrierMode.h"

namespace SDEngine
{
    struct Resolution
    {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // --compare-variants <設定>=<値A>,<値B>（FR-RG-07）。同じシーンを 2 つの設定で順に描いて比べる。<設定>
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
        // D-EDT-16。GPU-Based Validation は遅いので、付けたときだけ有効にする。
        bool gpu_validation = false;
        // D-EDT-16。D3D12 のデバイスを作る前に PIX の GPU キャプチャ用の DLL を読み込む（FR-DBG-08）。PIX が無ければ、
        // 警告を出して通常どおり動く。
        bool pix = false;
        // --scene のとき、2 フレーム目を PIX でキャプチャし、Build/Captures/ に .wpix を書く（--pix
        // と一緒に使う。--frames は 2 以上。テスト用）。
        bool pix_capture = false;
        // 窓を作らず、このテストシーンを描画先のテクスチャに描く（D-TST-08）。
        std::optional<std::string> scene;
        // --scene の ECS のテストシーンが読むシーンのファイル（YAML）。無ければ Tests/Scenes/<名前>.scene。
        // エディタが保存したシーンを、単体で描くために使う（FR-EDT-09）。
        std::optional<std::filesystem::path> scene_file;
        std::optional<std::filesystem::path> capture_path;
        std::optional<std::filesystem::path> compare_path;
        // シェーダを読み、見張るフォルダ（D-ENG-57）。無ければ、元のフォルダ Runtime/Shaders/、それも無ければ exe
        // の隣の Shaders/。
        std::optional<std::filesystem::path> shader_dir;
        // Tests/Data/ の場所（テストシーンが Sponza などを読む）。無ければ exe の場所から上へたどって探す。
        std::optional<std::filesystem::path> data_dir;
        // プロジェクトの根（Assets/ のあるフォルダ）。起動時に、Assets/ の .meta を読んで GUID
        // の表を作る（FR-PRJ-05）。 無ければ、exe の場所から上へたどって SDEngine.slnx
        // のあるフォルダ。それも無ければ、表は作らない。
        std::optional<std::filesystem::path> project_dir;
        // GUID の表に足す走査のフォルダ（--asset-root。何回でも付けられる。FR-RND-01）。project_dir（無ければ
        // Tests/Data） からの相対か、その下の絶対パス。既定の Assets/ に足す。
        std::vector<std::filesystem::path> asset_roots;
        // 窓に描くとき、三角形の代わりに、この glTF を簡易ライティングで描く（FR-RHI-06）。
        std::optional<std::filesystem::path> gltf_path;
        // --scene の描画先の大きさ（<幅>x<高さ>）。無ければ、テストシーンごとの既定の大きさ（FR-DBG-03）。
        std::optional<Resolution> resolution;
        // --scene の描画モードとデバッグ表示（FR-SV-08。--draw-mode shaded / wireframe / shaded-wireframe、--debug-view
        // none / albedo / normal）。無ければ Shaded と None。
        RenderPipeline::DrawMode draw_mode = RenderPipeline::DrawMode::Shaded;
        RenderPipeline::DebugViewMode debug_view_mode = RenderPipeline::DebugViewMode::None;
        // --debug-widget <パネル>/<ウィジェット>=<値>（FR-DBG-09。何回でも。--scene と一緒）。解釈のときに適用する。
        struct DebugWidgetArgument
        {
            std::string panel;
            std::string widget;
            std::string value;
        };
        std::vector<DebugWidgetArgument> debug_widgets;
        // --scene のとき、最後の 60 フレームのパスごとの GPU 時間の平均と判定を、この JSON に書く（FR-DBG-03）。
        std::optional<std::filesystem::path> pass_timings_path;
        // --scene のとき、最後のフレームの自動露出の EV、Scene Color から CPU で数えたヒストグラムの度数、
        // Exposure の設定を、この JSON に書く（FR-TOD-05）。
        std::optional<std::filesystem::path> report_exposure_path;
        // リソースバリアの方式（--barrier-mode <legacy|enhanced>。FR-RG-07）。既定は enhanced。GPU が Enhanced Barriers
        // に対応しないときは、起動のときにログを書いて legacy にする。
        RenderHardwareInterface::BarrierMode barrier_mode = RenderHardwareInterface::BarrierMode::Enhanced;
        // --scene のとき、同じシーンを 2 つの設定で描いて画像を比べる（FR-RG-07）。--pass-timings があれば、設定ごとの
        // GPU フレーム時間も測る。
        std::optional<VariantComparisonRequest> compare_variants;
        // 空でないときは、protocol.json と schema.json をこのフォルダに書いて終わる（D3D12 もウィンドウも作らない）。
        std::string emit_protocol_directory;
        // 値があるときは、デバッグパネルの定義とオーバーレイの要素の一覧をこのファイルに書いて終わる
        // （FR-DBG-12。D3D12 もウィンドウも作らない）。
        std::optional<std::filesystem::path> dump_debug_overlay_path;
        // ゲーム画面のデバッグのオーバーレイを、起動したときから出す（FR-DBG-12）。
        bool debug_overlay = false;
        // 値があるときは、D3D12 の初期化の前に、この 127.0.0.1:<port> のエディタにつなぐ（Q-EDT-13）。
        std::optional<EditorLink::Endpoint> editor_endpoint;
        // GPU に描かない（D3D12 のデバイスもウィンドウも作らない。統合テスト用。D-TST-10）。--editor と一緒に使う。
        bool null_render = false;
        // エディタが起動のときに渡す乱数のトークン（128 bit の 16 進 32 桁）。Hello
        // で返す。開発用の入口（--no-spawn）では エディタも "dev" を使うので、無いときは "dev"（X-03）。
        std::string session = "dev";
        // エディタのプロセス ID。このプロセスが終わったら、ランタイムも終わる（孤児の対策。21_通信と同期 3.4 節）。
        std::optional<uint32_t> editor_pid;
        // つなげなかったとき、最長この秒数のあいだ 100 ミリ秒おきに再試行する。0 は再試行しない。
        uint32_t connect_retry_seconds = 0;
        // --null-render のとき、RuntimeReady を送る前に待つミリ秒（テスト用。エディタの Connecting の表示を、UI
        // 自動化が 取りこぼさないようにする）。
        uint32_t init_delay_ms = 0;
        // 付けると、切断でも HelloReject でも終わらずに待つ（開発用。D-ENV-03、X-03）。
        bool no_exit_on_disconnect = false;
        // エディタにつないでも、エディタの入れ物に埋め込まず、単独の窓に描く（FR-SV-01。ブレークポイントで止めても
        // エディタが固まらない。3.4 節の (4)）。
        bool no_embed = false;
        // 値の変更（SetFields）から Scene View の絵に出るまでの遅れを測り、100 組の N0、N1 をこの JSON に書く
        // （NFR-10。D-EDT-16）。--editor と一緒に使う（GPU で描く。--null-render と --scene とは使えない）。
        std::optional<std::filesystem::path> measure_latency_path;
        // テスト用の入口を有効にする（FR-SV-03）。テストだけの命令 InjectInput を受け付け、Scene View
        // のカメラは、フレームの時間では動かさず、InjectInput の Advance でだけ進める。
        bool test_mode = false;
        // エディタ用の表示（Editor Overlay と ImGui。グリッド、アイコン、選択アウトライン）も描く（FR-SV-02）。--scene
        // と 一緒に使う。値（`,` 区切りの GUID）があれば、そのエンティティに選択アウトラインを描く。
        bool editor_overlay = false;
        std::vector<Guid> overlay_selection;
        // `--fault corrupt=<guid>:<field>`（テスト用。故障の注入。FR-EDT-14）。値は `<guid>:<field>` の部分。
        std::optional<std::string> fault_corrupt;
        // --scene のとき、描画の前に、全 Animator のクリップをこの秒の姿勢に 1 回当てる（FR-ANIM-02。テスト用）。
        std::optional<double> animation_time;
        // 1 フレームの経過時間を固定する（秒。FR-ANIM-03。テスト用）。--scene のときだけ効く。
        std::optional<double> fixed_delta;
        // 書き出す画像を、出力の代わりにこのリソースにする（FR-ANIM-03。今は "MotionVectors" だけ）。
        std::optional<std::string> capture_texture;
        // --scene のとき、Play 状態にして始める（Animator などの Play 中だけ動くシステムを動かす）。
        bool play = false;
    };

    // 設定の名前（起動の引数の名前から "--" を除いたもの。今は "barrier-mode"）と値から、options
    // に当てる。知らない設定や値は 理由（日本語）を返す。起動の引数と --compare-variants が同じ関数を使う。
    [[nodiscard]] Result<void, std::string> ApplyVariantSetting(CommandLineOptions& options, std::string_view setting,
                                                                std::string_view value);

    // arguments は、プログラム名を除いた引数。失敗の理由（日本語）を返す。
    [[nodiscard]] Result<CommandLineOptions, std::string> ParseCommandLine(std::span<const std::string_view> arguments);
}
