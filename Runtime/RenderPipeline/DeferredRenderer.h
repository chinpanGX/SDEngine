#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Result.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderPipeline/LightingStats.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/Skinning/SkinningPass.h"
#include "RenderPipeline/PunctualLights.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/UI/GlyphAtlas.h"
#include "RenderPipeline/Toon/ToonDrawList.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// Shaders/MToonShading.h の型（HLSL と共有するので、名前空間に入っていない）。
struct MToonLight;

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class CommandList;
    class DescriptorHeap;
    class Device;
    class FrameResources;
}

namespace SDEngine::RenderPipeline
{
    class VolumeStack;
    class DeferredSurfaceCache;
    struct ViewRenderState;
    struct PostProcessViewState;
    class UiRenderer;
    class ParticleRenderer;
    class ExposureState;
}

namespace SDEngine::RenderPipeline
{
    // Deferred 描画（URP の UniversalRenderer 相当）。RenderScene を、パス表の順に、今あるパス
    // （1 Depth Prepass、2 GBuffer、8 Deferred Lighting、仮の出力）の Render Graph のパスにして登録する。まだ無いパスは
    // 登録しない。パスは RenderScene だけを読み、ECS を見ない。
    //
    // 物体とマテリアルの定数は、アップロードのリングに、Render のたびに書く。ヒープは、定常状態で
    // 確保しない。呼ぶのは、コマンドを記録するスレッド 1 本だけ。heap にサンプラ（CreateDefaultSamplers）を
    // 作ってから使う。device、heap、frames より先に壊す。
    class DeferredRenderer
    {
      public:
        // output_format は、Render に渡す出力の形式（Rgba8Unorm か Rgba8UnormSrgb。HDR Output の単独ウィンドウは
        // Rgb10A2Unorm か Rgba16Float）。
        [[nodiscard]] static Result<std::unique_ptr<DeferredRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, RenderHardwareInterface::Format output_format,
            const ShadowSettings& shadow_settings = {});

        ~DeferredRenderer();

        // 影の設定を入れ替える（Render Pipeline Asset の編集の同期）。CSM の解像度か分割の数が変わるときは、
        // GPU の完了を待って、カスケードの影のテクスチャを作り直す。距離などの値は、次の Render から効く。
        // Render のあいだ（BeginFrame と EndFrame の間）には呼ばない。
        [[nodiscard]] Result<void> SetShadowSettings(RenderHardwareInterface::Device& device,
                                                     const ShadowSettings& shadow_settings);

        // 直接光の拡散項を変える（FR-RND-09）。変わったときだけ、GPU の完了を待って Deferred Lighting と Transparent
        // の PSO を作り直す（Burley は DIFFUSE_MODEL_BURLEY を定義してコンパイルする）。Render のあいだには呼ばない。
        [[nodiscard]] Result<void> SetDiffuseModel(RenderHardwareInterface::Device& device, DiffuseModel diffuse_model);
        // トゥーン（MToon）の画素に SSAO と SSR を掛けるか（Render Pipeline Asset の設定）。次の Render から効く。
        void SetToonScreenSpaceReceive(bool receive_ssao, bool receive_ssr) noexcept;
        // Render Pipeline Asset の Renderer Features（D-EDT-41）。enabled が false の Feature はパスを足さない。
        // 並びに無い Feature は、いままでどおり足す。次の Render から効く。
        void SetRendererFeatures(std::span<const Asset::RendererFeatureDesc> features);
        // Deferred Lighting が出す項（FR-GI-04。GI だけの画像は IndirectDiffuseOnly）。次の Render から効く。
        void SetLightingMode(DeferredLightingMode mode) noexcept;
        // SCGI の Trace の版（RayQuery か SER）。SCGI のキャッシュを作る前に呼ぶ。作ったあとの呼び出しは効かない。
        void SetSurfaceCacheTraceMode(SurfaceCacheTraceMode mode) noexcept;
        // Render Pipeline Asset の Default Profile の引き先（D-PH-63）。Render のたびに呼び、返す Profile をシーンの
        // Volume のブレンドの下に敷く。関数が無いか nullptr を返すときは Default Profile 無し。返す Profile は、
        // この renderer より長く残す。
        void SetDefaultVolumeProfileProvider(std::function<const VolumeProfile*()> provider);
        DeferredRenderer(const DeferredRenderer&) = delete;
        DeferredRenderer& operator=(const DeferredRenderer&) = delete;

        // graph にパスを登録する。FrameResources::BeginFrame と EndFrame のあいだ、graph.Reset のあとに呼ぶ（物体の
        // 定数をリングへ書き、マテリアルのテクスチャを送る）。output は、graph に取り込んだ出力（形式は Create の
        // output_format、大きさは view と同じ）。出力へ書くのは仮の出力のパス。深度（view.depth）は取り込んで、
        // 登録のあとも書き込みの状態で残る。
        //
        // scene の model は models の番号。マテリアルは、RenderMaterialRef::asset（.mat）があれば materials
        // で引き、無けれ ばモデルのマテリアル（glTF のベースカラー）。引けないものと、半透明（Surface Type が
        // Transparent）は描かない。 カメラが無いときは、深度のクリアだけをする。
        void Render(RenderGraph::RenderGraph& graph, const RenderScene& scene, const RenderView& view,
                    std::span<const GpuModel> models, MaterialCache& materials, RenderGraph::TextureHandle output,
                    const VolumeStack* volume_stack = nullptr, ViewRenderState* view_state = nullptr);

        // カメラの無いビューに、黒い背景と view.ui だけを描く。view の width、height（アップスケール中は
        // output_width、output_height）が描く大きさ。view.depth と view.camera は使わない。view.temporal_history が
        // あれば、履歴を捨てる（カメラが戻ったフレームで、古い履歴を使わないため）。volume_stack は HDR 出力の
        // 基準白の出どころで、nullptr なら Render と同じ既定の Volume を使う。呼ぶ場所の決まりは Render と同じ。
        void RenderUiOnly(RenderGraph::RenderGraph& graph, const RenderView& view, MaterialCache& materials,
                          RenderGraph::TextureHandle output, const VolumeStack* volume_stack = nullptr,
                          ViewRenderState* view_state = nullptr);

        // view.ui の Text が使う字を用意する。1 フレームに 1 回、どのビューの Render と RenderUiOnly よりも前に、
        // FrameResources::BeginFrame と EndFrame のあいだで呼ぶ。UI が無いフレームでも呼ぶ。
        // All は、字がそろうまで待つ（画像を撮るとき）。失敗しても、文字が描かれないだけで続けられる。
        [[nodiscard]] Result<void> PrepareUiGlyphs(const UiDrawList& list, GlyphWait wait);
        // 用意した字を全部捨てる。次の PrepareUiGlyphs で作り直す。
        void ClearUiGlyphs();

        // 追加のビュー（Game View）の状態を作る。Render の view_state に渡す。渡さない（nullptr）Render は、
        // Create が作った最初のビュー（Scene View、ヘッドレス）の状態を使う。ビューを作るときに 1 回だけ呼ぶ。
        // view_output_format は、そのビューの Render に渡す出力の形式（Final の PSO と符号化が、これで決まる。
        // HDR Output の Game View は Rgb10A2Unorm か Rgba16Float）。形式が変わったら作り直す。
        [[nodiscard]] Result<std::unique_ptr<ViewRenderState>> CreateViewRenderState(
            RenderHardwareInterface::Format view_output_format);

        // フレームをまたぐ描画の状態（自動露出、SCGI、Reflection Probe、環境キューブ、スキニングの前の頂点）を
        // 捨てる。シーンを切り替えたフレームに、どの描画よりも前に呼ぶ。view_state は追加のビューの状態で、
        // その露出も戻す。無ければ nullptr。ビューごとの TemporalHistory は、持ち主が Discard を呼ぶ。
        void DiscardHistory(ViewRenderState* view_state);

        // Reflection Probeを撮り直す。置いた、動かした、数が変わった、大気のパラメータが変わったときだけ、
        // 各プローブの位置から 6 面のカメラで場面（不透明と空）を描き、キューブに写してプリフィルタする。要らないときは
        // 何もしない。面ごとに自分のグラフを作って commands に積む。メインの graph.Reset と Render の前、
        // FrameResources::BeginFrame と EndFrame のあいだに呼ぶ。
        // 失敗（リソースを作れない、面を描けない）は Result で返す。
        [[nodiscard]] Result<void> CaptureReflectionProbes(RenderHardwareInterface::CommandList& commands,
                                                           const RenderScene& scene, std::span<const GpuModel> models,
                                                           MaterialCache& materials);
        // 直近の撮影のパスの GPU 時間。名前ごとの合計。撮影の GPU の完了を待ったあとに呼ぶ。
        // 撮っていないときは空。
        [[nodiscard]] std::vector<RenderGraph::PassTiming> CollectCaptureTimings();

        // Reflection Probe の 6 面のキューブ（テストの読み戻し用）。
        [[nodiscard]] RenderHardwareInterface::Buffer& GetReflectionProbeCube() noexcept;
        // 空気遠近の 3D LUT（テストの読み戻し用）。中身は、直近に空気遠近のパスを実行したビューのもの。
        [[nodiscard]] RenderHardwareInterface::Buffer& GetAerialPerspectiveLut() noexcept;

        // 直近の Render が登録したパスのリソース（同じグラフに、読み戻しなどのパスを足すとき）。Render のあと、Reset
        // の前だけ 有効。カメラが無くて GBuffer などを登録しなかったときの値は無効なハンドル。
        [[nodiscard]] RenderGraph::TextureHandle GetSceneColor() const noexcept;
        // 直近の Render の、トーンマップのあとで出力のエンコードの前の線形の色（Final が読むもの）。有効な期間は
        // GetSceneColor と同じ。後処理を飛ばしたときは無効なハンドル。
        [[nodiscard]] RenderGraph::TextureHandle GetFinalInput() const noexcept;

        // 直近の Render が写した、上限を超えて捨てたライトの数を読み戻して返す。GPU
        // の完了を待ったあとに呼ぶ （待たずに呼ぶと、前のフレームの値になる）。Render
        // をまだ呼んでいないときは、is_valid が false。
        [[nodiscard]] LightingStats CollectLightingStats();
        [[nodiscard]] const GBufferTargets& GetGBufferTargets() const noexcept;
        // デバッグ表示（DebugViewMode が None 以外）のとき、線形の値の描画先。それ以外は無効なハンドル。
        [[nodiscard]] RenderGraph::TextureHandle GetDebugView() const noexcept;
        // 画面空間の AO（R32_FLOAT。1 が遮蔽なし）と SSR（RGB が反射の色、A が確からしさ）。作らなかったフレームは
        // 無効なハンドル。
        [[nodiscard]] RenderGraph::TextureHandle GetAmbientOcclusion() const noexcept;
        [[nodiscard]] RenderGraph::TextureHandle GetScreenSpaceReflection() const noexcept;
        // 露出のバッファと計算。Render を呼ぶまでは null。テストが露出の値を読み戻すのに使う。
        [[nodiscard]] ExposureState* GetExposureState() const noexcept;

      private:
        DeferredRenderer(RenderHardwareInterface::DescriptorHeap& heap,
                         RenderHardwareInterface::FrameResources& frames);

        // SetRendererFeatures で無効にした Feature か。
        [[nodiscard]] bool IsRenderFeatureDisabled(std::string_view name) const noexcept;

        // scene のメッシュを、描く項目にして data.draws に入れ、物体の定数とフレームの定数をリングへ書く。
        // keep_ssr_history が true なら、TAA でなくても SSR のために履歴を作って残す。
        void PrepareDraws(const RenderScene& scene, const RenderView& view, std::span<const GpuModel> models,
                          MaterialCache& materials, bool keep_ssr_history);
        // 大気のパラメータ（空と環境光の入力）。scene の太陽から作る。
        [[nodiscard]] static std::array<float, 32> ComputeAtmosphereParams(const RenderScene& scene);
        // Directional Light の色に掛ける、カメラ位置の大気の透過率。
        // 太陽が無いときと一様な環境の ときは 1。地平線の下では 0（光も影も出さない）。
        [[nodiscard]] static Float3 SunTransmittance(const RenderScene& scene);
        // 影の定数とタイルをリングへ書き、アトラスを割り当てる。punctual_lights
        // は書き込み済みのライトの並び。
        void PrepareShadows(const RenderScene& scene, const RenderView& view, float aspect,
                            std::span<PunctualLightGpu> punctual_lights);
        // フレームの定数と物体の定数を書く、リングの 1 回分の場所。
        struct ObjectConstantsRing
        {
            std::byte* base = nullptr; // 先頭は FrameConstants。そのあとに ObjectConstants が並ぶ
            uint32_t base_offset = 0;  // リングの中の base の場所
            uint32_t capacity = 0;     // ObjectConstants の数
            uint32_t count = 0;        // 書いた数。Lit と MToon が続けて進める
        };
        // フレームの定数（カメラ、ジッタ、履歴、太陽、環境）を ring の先頭に書く。MToon に渡す光を返す。
        [[nodiscard]] MToonLight WriteFrameConstants(const RenderScene& scene, const RenderView& view, float aspect,
                                                     bool keep_ssr_history, const ObjectConstantsRing& ring);
        // Lit の描画項目を data に入れ、物体の定数を ring に書く。
        void AppendLitDraws(const RenderScene& scene, const RenderView& view, std::span<const GpuModel> models,
                            MaterialCache& materials, ObjectConstantsRing& ring);
        // MToon の描画項目を data に入れ、物体の定数を ring に書く。light は WriteFrameConstants が返した光。
        // view の World Space の Canvas を、transparent_draws に足す。view.draw_world_ui が偽なら足さない。
        void AppendWorldUi(const RenderView& view, MaterialCache& materials);
        void AppendToonDraws(const RenderScene& scene, const RenderView& view, std::span<const GpuModel> models,
                             const MToonLight& light, ObjectConstantsRing& ring);
        // クラスタの定数と Point、Spot のライトをリングへ書く。書いたライトの並びを返す（PrepareShadows に渡す）。
        [[nodiscard]] std::span<PunctualLightGpu> WriteClusterConstants(const RenderScene& scene,
                                                                        const RenderView& view);
        // 通常の経路（デバッグ表示でない）の、GTAO から Transparent までのパスを足す。stack は、Render に渡された
        // Volume か、既定の Volume。
        void AddLitPasses(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth, const RenderScene& scene,
                          const RenderView& view, std::span<const GpuModel> models, MaterialCache& materials,
                          const VolumeStack& stack, bool keep_ssr_history);
        // 後処理と、出力を上書きする確認表示のパスを足す。AddLitPasses のあと、後処理を飛ばさないビューだけで呼ぶ。
        void AddPostPasses(RenderGraph::RenderGraph& graph, const RenderScene& scene, const RenderView& view,
                           MaterialCache& materials, const VolumeStack& stack, RenderGraph::TextureHandle output);

        // CaptureReflectionProbes が使うリソース（作るのは最初の撮影）。
        struct CaptureState;
        std::unique_ptr<CaptureState> capture;
        RenderHardwareInterface::Device* capture_device = nullptr;
        // いまの PSO の拡散項（FR-RND-09）。
        DiffuseModel diffuse_model = DiffuseModel::Lambert;
        DeferredLightingMode lighting_mode = DeferredLightingMode::Full;
        RenderHardwareInterface::Format output_format = RenderHardwareInterface::Format::Rgba8Unorm;

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        DeferredPassData data;
        std::unique_ptr<PostProcessViewState> post_state;
        // 今の Render が使うビューの状態（post_state か、渡された view_state のもの）。
        PostProcessViewState* active_post = nullptr;
        std::unique_ptr<VolumeStack> default_volume;
        std::unique_ptr<SkinningPass> skinning;
        // ゲーム内 UI を重ねる。data.root を参照するので、data より後に宣言して先に壊す。
        std::unique_ptr<UiRenderer> ui_renderer;
        // 粒を半透明の並びに足す。data.root を参照するので、data より後に宣言して先に壊す。
        std::unique_ptr<ParticleRenderer> particle_renderer;
        ToonDrawList toon_list;
        // シーンの Volume をカメラの位置でブレンドする（空気遠近を掛けるかの判定に使う）。
        VolumeManager scene_volume_manager;
        std::function<const VolumeProfile*()> default_profile_provider;
        VolumeStack scene_volume_stack;
        // 捨てた数の読み戻しの枠を回す。
        uint32_t frame_count = 2;
        uint32_t render_counter = 0;
        // SCGI の状態とパスの登録。Create が作る（GPU の資源は、最初に SCGI が有効になった Render で作る）。
        // data と skinning を参照するので、それらより後に宣言して先に壊す。
        std::unique_ptr<DeferredSurfaceCache> surface_cache;
        // Render Pipeline Asset で無効にした Renderer Feature の名前（SetRendererFeatures）。
        std::vector<std::string> disabled_render_features;
    };
}
