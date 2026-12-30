#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/UI/GlyphAtlas.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/UI/UiGeometry.h"

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class GraphicsPipelineState;
    class RootSignature;
    class ShaderCompiler;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    struct Camera;

    // Scene View で、UI を板として 3D 空間に出すときの行列。UI の px (x, y) を、ワールドの
    // (x, ui_height − y, 0) に置いて、camera で width x height のビューに写す。
    // 遠い面は、camera の値を使わずに広げる。画面の大きさの板の全体が入る距離は、3D の描画の遠い面を
    // 超えるため。深度は見ないので、精度は要らない。
    [[nodiscard]] Matrix4x4 MakeUiBoardMatrix(const Camera& camera, uint32_t width, uint32_t height,
                                              uint32_t ui_height);

    class MaterialCache;

    // ゲーム内 UI を、トーンマップのあとのリニアの絵（Rgba16Float）に重ねる。
    // World Space の UI は、Transparent のパスの中で、Scene Color に露出を掛けずに描く。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。定常状態では、ヒープを確保しない。
    class UiRenderer
    {
      public:
        // 1 つのビューに描ける頂点の数。超えた要素から先は描かない（アップロードのリングを使い切らないため）。
        static constexpr uint32_t MAX_VERTEX_COUNT = 262144;
        // 1 つのビューの World Space の UI に使える頂点の数。超えた要素から先は描かない。
        static constexpr uint32_t MAX_WORLD_VERTEX_COUNT = 65536;

        // root は、呼ぶ側が持つ。この UiRenderer より長く生かす。
        [[nodiscard]] static Result<std::unique_ptr<UiRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, const RenderHardwareInterface::RootSignature& root,
            RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);
        ~UiRenderer();

        // list の Text（画面の UI と World Space の両方）が使う字を、アトラスに用意する。1 フレームに 1
        // 回、どのビューの AddPass よりも前に、 FrameResources::BeginFrame と EndFrame のあいだで呼ぶ。texts
        // が空でも呼ぶ（できた字を受け取るため）。 All は、字がそろうまで待つ（画像を撮るとき）。None
        // で間に合わなかった字は、そのフレームは描かない。 失敗したときは、文字だけが描かれない。ログは 1
        // 回だけ出す。TaskScheduler のあるスレッドで呼ぶ。
        [[nodiscard]] Result<void> PrepareGlyphs(const UiDrawList& list, GlyphWait wait);
        // 用意した字を全部捨てる。次の PrepareGlyphs で作り直す。
        void ClearGlyphs();

        // list を target（Rgba16Float、width x height）に重ねるパスを足す。登録のときに、画像を読み、頂点を
        // アップロードのリングへ写す。そのため、FrameResources::BeginFrame と EndFrame のあいだに呼ぶ。
        // 描くものが無ければ、パスを足さない。
        // pixel_to_clip は、list の px からクリップ空間への行列。nullptr なら、target の全面に重ねる。
        void AddPass(RenderGraph::RenderGraph& graph, const UiDrawList& list, MaterialCache& materials,
                     RenderGraph::TextureHandle target, uint32_t width, uint32_t height,
                     const Matrix4x4* pixel_to_clip = nullptr);

        // list.world_canvases の頂点をリングへ写し、Canvas ごとの描画の範囲を覚える。1 回の Render に 1 回、
        // FrameResources::BeginFrame と EndFrame のあいだに呼ぶ。
        // list.world_canvases[0] の番号を返す。i 番目の Canvas は、返した値 + i で HasWorldDraws と
        // DrawWorldCanvas に渡す（同じフレームに 2 つ以上のビューが描いても、番号が重ならないため）。
        [[nodiscard]] uint32_t PrepareWorldCanvases(const UiDrawList& list, MaterialCache& materials);
        // 描くものが無い Canvas は偽。
        [[nodiscard]] bool HasWorldDraws(uint32_t canvas) const noexcept;
        // Transparent のパスの中で、Canvas を 1 枚描く。ビューポートとディスクリプタヒープは呼ぶ側が決める。
        // frame_offset は、リングの中のフレームの定数の場所（ジッターの掛かった行列を読む）。
        // 深度は depth と比べ、書かない。呼んだあとは、PSO とルート定数が UI のものになっている。
        void DrawWorldCanvas(RenderHardwareInterface::CommandList& commands, uint32_t canvas, uint32_t frame_offset,
                             RenderHardwareInterface::Texture& scene_color,
                             RenderHardwareInterface::Texture& depth) const;

      private:
        // 同じ画像（文字は、同じアトラス）が続く要素を、1 回の描画にまとめたもの。
        struct Batch
        {
            uint32_t texture_index = 0;
            bool is_text = false;
            uint32_t first_vertex = 0;
            uint32_t vertex_count = 0;
        };

        // World Space の Canvas 1 枚の描画。
        struct WorldCanvasDraw
        {
            Matrix4x4 pixel_to_world;
            // world_batches の中の範囲。first_vertex は、ring_offset からの頂点の番号。
            uint32_t first_batch = 0;
            uint32_t batch_count = 0;
            uint32_t ring_offset = 0;
        };

        UiRenderer(RenderHardwareInterface::DescriptorHeap& heap, RenderHardwareInterface::FrameResources& frames,
                   const RenderHardwareInterface::RootSignature& root);
        // order の項目の頂点を this->vertices の終わりに、描画を target の終わりに足す。画面の UI と World Space
        // の UI で同じ処理を使う。first_batch より前の描画には、まとめない。
        // 頂点が max_vertex_count を超えたら、超えた項目から先を足さずに偽を返す。
        [[nodiscard]] bool AppendItems(std::span<const UiDrawItem> order, std::span<const UiImageItem> images,
                                       std::span<const UiTextItem> texts, MaterialCache& materials,
                                       std::vector<Batch>& target, uint32_t first_batch, uint32_t max_vertex_count);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        const RenderHardwareInterface::RootSignature& root;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> text_pipeline;
        // World Space 用。描く先が Scene Color で、深度を比べる。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> world_pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> world_text_pipeline;
        uint32_t ring_srv_index = 0;
        std::unique_ptr<GlyphAtlas> glyphs;
        bool glyph_error_logged = false;
        // 毎フレーム使い回す（容量を残す）。
        std::vector<UiVertex> vertices;
        // このフレームに登録したパスの描画。パスは、自分の範囲だけを読む。フレームが変わったら空にする。
        std::vector<Batch> batches;
        // AddPass ごとの行列。パスの関数に写すと関数がヒープを確保する大きさになるので、番号で引く。
        std::vector<Matrix4x4> pass_matrices;
        uint64_t batch_frame = 0;
        bool limit_warned = false;
        // このフレームに用意した World Space の描画。フレームが変わったら空にする。
        std::vector<Batch> world_batches;
        std::vector<WorldCanvasDraw> world_canvases;
        uint64_t world_frame = 0;
        bool world_limit_warned = false;
    };
}
