#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Core/Result.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class GraphicsPipelineState;
    class RootSignature;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    class EditorMeshRenderer;
    struct TransparentDrawItem;
    struct UiDrawList;
    struct UiVertex;

    // クリック選択の ID バッファ。R32_UINT（0 は無し、1 からエンティティの番号）と
    // 深度に、RenderScene のメッシュ（RenderMeshItem::entity_index）と、アイコンの四角（ライト、カメラ、Volume。
    // IconRenderer と同じ位置と大きさ。IconRenderer::ICON_SIZE 画素）の番号を書く。深度で手前のものが残る。
    // World Space の UI の四角（UiDrawList::world_pick_items）の番号も書く。UI は、深度テストだけをして深度を書かない。
    // Scene View の絵と同じ順（Sort Order、遠い順、draw_order）で描くので、あとに描いた、見えている UI の番号が残る。
    // エディタで表示しているときだけ、Editor Overlay（Editor パスの 16）より前に使う。大きさは描く先に合わせる。
    // UI の並べ替えと切り取りに使う一覧は使い回し、定常状態ではヒープを確保しない。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。device、heap、frames より先に壊す。
    class IdBufferPass
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<IdBufferPass>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames);

        ~IdBufferPass();
        IdBufferPass(const IdBufferPass&) = delete;
        IdBufferPass& operator=(const IdBufferPass&) = delete;

        // ID バッファを width x height にそろえて 0 でクリアし、scene を描く（カメラが無いときは、クリアだけ）。
        // 今のフレーム（BeginFrame と EndFrame のあいだ）のコマンドリストに記録する。作れなければ false。
        // mesh_renderer は、メッシュの描画に使う（EditorMeshRenderer::RenderIds）。
        // draw_icons が false なら、アイコンの四角は描かない（Gizmos メニューの Icons がオフ）。
        // ui が nullptr なら、World Space の UI を描かない（UI を出さない表示では、後ろのメッシュを選ばせるため）。
        // 描く順は、メッシュ、UI、アイコン。UI は draw_icons が false でも描く。
        [[nodiscard]] bool Render(const RenderScene& scene, std::span<const GpuModel> models,
                                  EditorMeshRenderer& mesh_renderer, uint32_t width, uint32_t height,
                                  bool draw_icons = true, const UiDrawList* ui = nullptr);

        // 直近の Render が使った ID バッファ（R32_UINT）。まだ作っていないときは null。読み戻し（PickReadback）が読む。
        [[nodiscard]] RenderHardwareInterface::Texture* GetTexture() const noexcept
        {
            return this->id_texture.get();
        }

        // 直近の Render が使った深度（D32FloatS8X24Uint。Reverse-Z）。まだ作っていないときは null。面の位置の問い合わせ
        // （PickAt の depth）が読む。
        [[nodiscard]] RenderHardwareInterface::Texture* GetDepthTexture() const noexcept
        {
            return this->depth_texture.get();
        }

        // ワールドの位置を、アイコンの四角の中心（NDC の x、y と、深度 z）にする。視点の後ろ（または近づきすぎ）なら
        // false。IconRenderer::ProjectToScreen と同じ判定。
        [[nodiscard]] static bool ProjectToNdc(const RenderScene& scene, const Float3& world, uint32_t width,
                                               uint32_t height, Float3& ndc);

      private:
        struct PendingTexture
        {
            std::unique_ptr<RenderHardwareInterface::Texture> id;
            std::unique_ptr<RenderHardwareInterface::Texture> depth;
            uint64_t fence_value = 0;
        };

        IdBufferPass(RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
                     RenderHardwareInterface::FrameResources& frames);

        // GPU が使い終えた古いテクスチャを解放する。
        void Collect();
        [[nodiscard]] bool EnsureTextures(uint32_t width, uint32_t height);
        void DrawIcon(const RenderScene& scene, const Float3& position, uint32_t entity_index, uint32_t width,
                      uint32_t height);
        // scene.camera があること。
        void DrawWorldUi(const RenderScene& scene, const UiDrawList& ui, uint32_t width, uint32_t height);

        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> icon_pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> ui_pipeline;
        // 使い回す。
        std::vector<TransparentDrawItem> ui_draws;
        std::vector<UiVertex> ui_vertices;
        std::unique_ptr<RenderHardwareInterface::Texture> id_texture;
        std::unique_ptr<RenderHardwareInterface::Texture> depth_texture;
        std::vector<PendingTexture> pending_textures;
    };
}
