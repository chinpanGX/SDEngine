#pragma once

#include <memory>
#include <span>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderPipeline/LightingStats.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/Skinning/SkinningPass.h"
#include "RenderPipeline/PunctualLights.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/Toon/ToonDrawList.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
}

namespace SDEngine::RenderPipeline
{
    class VolumeStack;
    struct PostProcessViewState;
}

namespace SDEngine::RenderPipeline
{
    // Deferred 描画（URP の UniversalRenderer 相当。FR-RND-01）。RenderScene を、パス表（D-RND-01）の順に、今あるパス
    // （1 Depth Prepass、2 GBuffer、8 Deferred Lighting、仮の出力）の Render Graph のパスにして登録する。まだ無いパスは
    // 登録しない。パスは RenderScene だけを読み、ECS を見ない。
    //
    // 物体とマテリアルの定数は、アップロードのリング（D-ENG-09、D-ENG-68）に、Render のたびに書く。ヒープは、定常状態で
    // 確保しない（NFR-11）。呼ぶのは、コマンドを記録するスレッド 1 本だけ。heap にサンプラ（CreateDefaultSamplers）を
    // 作ってから使う。device、heap、frames より先に壊す。
    class DeferredRenderer
    {
      public:
        // output_format は、Render に渡す出力の形式（Rgba8Unorm か Rgba8UnormSrgb）。
        [[nodiscard]] static Result<std::unique_ptr<DeferredRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, RenderHardwareInterface::Format output_format,
            const ShadowSettings& shadow_settings = {});

        ~DeferredRenderer();

        // 影の設定を入れ替える（Render Pipeline Asset の編集の同期。FR-INS-09）。CSM の解像度か分割の数が変わるときは、
        // GPU の完了を待って、カスケードの影のテクスチャを作り直す。距離などの値は、次の Render から効く。
        // Render のあいだ（BeginFrame と EndFrame の間）には呼ばない。
        [[nodiscard]] Result<void> SetShadowSettings(RenderHardwareInterface::Device& device,
                                                     const ShadowSettings& shadow_settings);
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
                    const VolumeStack* volume_stack = nullptr);

        // 直近の Render が登録したパスのリソース（同じグラフに、読み戻しなどのパスを足すとき）。Render のあと、Reset
        // の前だけ 有効。カメラが無くて GBuffer などを登録しなかったときの値は無効なハンドル。
        [[nodiscard]] RenderGraph::TextureHandle GetSceneColor() const noexcept;

        // 直近の Render が写した、上限を超えて捨てたライトの数（FR-RND-03）を読み戻して返す。GPU
        // の完了を待ったあとに呼ぶ （待たずに呼ぶと、前のフレームの値になる）。Render
        // をまだ呼んでいないときは、is_valid が false。
        [[nodiscard]] LightingStats CollectLightingStats();
        [[nodiscard]] const GBufferTargets& GetGBufferTargets() const noexcept;
        // デバッグ表示（DebugViewMode が None 以外）のとき、線形の値の描画先。それ以外は無効なハンドル。
        [[nodiscard]] RenderGraph::TextureHandle GetDebugView() const noexcept;

      private:
        DeferredRenderer(RenderHardwareInterface::DescriptorHeap& heap,
                         RenderHardwareInterface::FrameResources& frames);

        // scene のメッシュを、描く項目にして data.draws に入れ、物体の定数とフレームの定数をリングへ書く。
        void PrepareDraws(const RenderScene& scene, const RenderView& view, std::span<const GpuModel> models,
                          MaterialCache& materials);
        // 影（FR-RND-04）の定数とタイルをリングへ書き、アトラスを割り当てる。punctual_lights
        // は書き込み済みのライトの並び。
        void PrepareShadows(const RenderScene& scene, const RenderView& view, float aspect,
                            std::span<PunctualLightGpu> punctual_lights);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        DeferredPassData data;
        std::unique_ptr<PostProcessViewState> post_state;
        std::unique_ptr<VolumeStack> default_volume;
        std::unique_ptr<SkinningPass> skinning;
        ToonDrawList toon_list;
        // 捨てた数の読み戻しの枠を回す（FR-RND-03）。
        uint32_t frame_count = 2;
        uint32_t render_counter = 0;
    };
}
