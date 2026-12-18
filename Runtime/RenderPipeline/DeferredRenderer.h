#pragma once

#include <array>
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
#include "RenderPipeline/Passes/BlasUpdatePass.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/Skinning/SkinningPass.h"
#include "RenderPipeline/PunctualLights.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/Toon/ToonDrawList.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeStack.h"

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
    class RaytracingScene;
    class SurfaceCacheResolver;
    class SurfaceCacheStatistics;
    class SurfaceCacheDebugViewPass;
    struct ViewRenderState;
    struct PostProcessViewState;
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

        // 追加のビュー（Game View）の状態を作る。Render の view_state に渡す。渡さない（nullptr）Render は、
        // Create が作った最初のビュー（Scene View、ヘッドレス）の状態を使う。ビューを作るときに 1 回だけ呼ぶ。
        // view_output_format は、そのビューの Render に渡す出力の形式（Final の PSO と符号化が、これで決まる。
        // HDR Output の Game View は Rgb10A2Unorm か Rgba16Float）。形式が変わったら作り直す。
        [[nodiscard]] Result<std::unique_ptr<ViewRenderState>> CreateViewRenderState(
            RenderHardwareInterface::Format view_output_format);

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
        // 空の環境光の SH9（float4 が 9 個。先頭が L0）。ヘッドレスの記録の読み戻し用。
        [[nodiscard]] RenderHardwareInterface::Buffer& GetAmbientSh9() noexcept;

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
        // SCGI のキャッシュの更新（シーンの更新、サンプルの収集、キャッシュの 4 パス）を足す。キャッシュの 4 パスは
        // compute のキューで動くので、結果を読む AddSurfaceCacheResolve とのあいだに graphics のパスを足すと、2 つの
        // キューの仕事が重なる。SCGI のオーバーライドが Enabled でないとき、DXR 1.1 が無いとき、作れなかったときは
        // 値なし（このときは AddSurfaceCacheResolve を呼ばない）。
        [[nodiscard]] std::optional<SurfaceCacheGraphResources> AddSurfaceCacheUpdate(
            RenderGraph::RenderGraph& graph, const RenderScene& scene, const RenderView& view,
            std::span<const GpuModel> models, MaterialCache& materials, const VolumeStack& stack);
        // AddSurfaceCacheUpdate の結果を読むパス（統計の読み戻しと Resolve 系）を足し、フル解像度の放射照度を返す。
        // resources は、同じフレームの AddSurfaceCacheUpdate が返したもの。足せなかったときは無効なハンドル。
        [[nodiscard]] RenderGraph::TextureHandle AddSurfaceCacheResolve(RenderGraph::RenderGraph& graph,
                                                                        const SurfaceCacheGraphResources& resources,
                                                                        const VolumeStack& stack);

        // CaptureReflectionProbes が使うリソース（作るのは最初の撮影）。
        struct CaptureState;
        std::unique_ptr<CaptureState> capture;
        RenderHardwareInterface::Device* capture_device = nullptr;
        // いまの PSO の拡散項（FR-RND-09）。
        DiffuseModel diffuse_model = DiffuseModel::Lambert;
        DeferredLightingMode lighting_mode = DeferredLightingMode::Full;
        SurfaceCacheTraceMode surface_cache_trace_mode = SurfaceCacheTraceMode::RayQuery;
        RenderHardwareInterface::Format output_format = RenderHardwareInterface::Format::Rgba8Unorm;

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        DeferredPassData data;
        std::unique_ptr<PostProcessViewState> post_state;
        // 今の Render が使うビューの状態（post_state か、渡された view_state のもの）。
        PostProcessViewState* active_post = nullptr;
        std::unique_ptr<VolumeStack> default_volume;
        std::unique_ptr<SkinningPass> skinning;
        ToonDrawList toon_list;
        // シーンの Volume をカメラの位置でブレンドする（空気遠近を掛けるかの判定に使う）。
        VolumeManager scene_volume_manager;
        std::function<const VolumeProfile*()> default_profile_provider;
        VolumeStack scene_volume_stack;
        // 捨てた数の読み戻しの枠を回す。
        uint32_t frame_count = 2;
        uint32_t render_counter = 0;
        // SCGI（FR-GI-04）。最初に SCGI が有効になった Render で作る。
        // shortcut: ビューが複数あっても 1 組を共有するので、Temporal の履歴がビューの間で混ざる。
        // Scene View と Game View で SCGI を同時に使うようになったら、ViewRenderState に持たせる。
        std::unique_ptr<RaytracingScene> scgi_raytracing;
        // スキニングしたメッシュの BLAS を、変形後の頂点に合わせる（ポーズが変わったフレームだけ登録される）。
        BlasUpdatePass scgi_blas_update;
        std::unique_ptr<SurfaceCache> scgi_cache;
        std::unique_ptr<SurfaceCacheResolver> scgi_resolver;
        // GI パネル（FR-DBG-11）の Hash Occupancy と、Cell Index などの表示。SCGI と同じときに作る。
        std::unique_ptr<SurfaceCacheStatistics> scgi_statistics;
        std::unique_ptr<SurfaceCacheDebugViewPass> scgi_debug_view;
        // SurfaceCacheSceneUpdate パスが実行時に読む入力（キャプチャの上限が 64B なので this から読む）。
        SurfaceCacheFrameInputs scgi_frame;
        uint32_t scgi_sample_count = 0;
        // 作るのに失敗したら、毎フレームの作り直しとログを止める。
        bool scgi_unavailable = false;
        // Render Pipeline Asset で無効にした Renderer Feature の名前（SetRendererFeatures）。
        std::vector<std::string> disabled_render_features;
    };
}
