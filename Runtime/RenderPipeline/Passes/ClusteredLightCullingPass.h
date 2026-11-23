#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/ResourceState.h"
#include "RenderPipeline/ClusterGrid.h"
#include "RenderPipeline/LightingStats.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class CommandList;
    class ComputePipelineState;
    class DescriptorHeap;
    class Device;
    class ReadbackBuffer;
    class RootSignature;
}

namespace SDEngine::RenderPipeline
{
    // クラスタごとのライトリストを作るコンピュートに渡す定数（96 バイト）。アップロードのリングに、フレームごとに 1
    // つ書く。 Shaders/ClusterGrid.hlsli の ClusterConstants と同じ並び。
    struct ClusterConstants
    {
        // ワールドからビューへ（行ベクトル。v * view）。
        Matrix4x4 view;
        float tan_half_fov_y = 0.0f;
        float aspect = 1.0f;
        float near_plane = 0.1f;
        float far_plane = 1000.0f;
        uint32_t light_count = 0;
        uint32_t max_lights_per_cluster = MAX_LIGHTS_PER_CLUSTER;
        uint32_t screen_width = 0;
        uint32_t screen_height = 0;
    };
    static_assert(sizeof(ClusterConstants) == 96);

    // クラスタの出力のバッファ（ライトの数と番号、捨てた数）と、それを作るコンピュートの PSO。バッファは起動時に 1
    // 本だけ 作り、毎フレームの確保はしない。バッファは Render Graph の外の持ち物で、状態は Record が自分で遷移させる。
    // device、heap より先に壊す。
    class ClusteredLightCuller
    {
      public:
        // frame_count は、FrameResources のフレーム・イン・フライトの数（捨てた数の読み戻しの枠の数）。
        [[nodiscard]] static Result<std::unique_ptr<ClusteredLightCuller>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root, uint32_t frame_count);

        ~ClusteredLightCuller();
        ClusteredLightCuller(const ClusteredLightCuller&) = delete;
        ClusteredLightCuller& operator=(const ClusteredLightCuller&) = delete;

        // カウンタを 0 にして、ライトリストを作る。ring_index はアップロードのリング全体の SRV の番号、
        // constants_offset と lights_offset は、リングの中の ClusterConstants と PunctualLightGpu の並びの場所。
        // 終わると、バッファは、グラフィックスのシェーダから読む状態になる。slot は、捨てた数を読み戻す枠の番号
        // （0〜frame_count - 1。次に同じ枠を使うとき、GPU は前の使い方を終えている）。
        // 先に commands.SetDescriptorHeaps(heap) を呼ぶ。
        void Record(RenderHardwareInterface::CommandList& commands, const RenderHardwareInterface::RootSignature& root,
                    RenderHardwareInterface::DescriptorIndex ring_index, uint32_t constants_offset,
                    uint32_t lights_offset, uint32_t slot);

        // buffer のバイト列を readback へ写す（テスト用。buffer の先頭から readback の大きさだけ）。Record
        // のあとに呼び、 呼んだあとのバッファは、読む状態に戻る。
        void RecordCopyToReadback(RenderHardwareInterface::CommandList& commands,
                                  const RenderHardwareInterface::ReadbackBuffer& readback);

        // slot の枠が前に写した捨てた数を、stats に反映する。その枠の GPU の作業が終わっているときだけ呼ぶ。
        void CollectSlot(uint32_t slot);
        // 反映したあとの値。
        [[nodiscard]] const LightingStats& GetStats() const noexcept
        {
            return this->stats;
        }

        [[nodiscard]] RenderHardwareInterface::Buffer& GetBuffer() noexcept
        {
            return *this->buffer;
        }
        // バッファ全体を指すバイトアドレスバッファの SRV の番号。
        [[nodiscard]] RenderHardwareInterface::DescriptorIndex GetSrvIndex() const noexcept;

      private:
        ClusteredLightCuller();

        std::unique_ptr<RenderHardwareInterface::Buffer> buffer;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> clear_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> cull_pipeline;
        std::vector<std::unique_ptr<RenderHardwareInterface::ReadbackBuffer>> readbacks;
        std::vector<uint8_t> slot_written;
        RenderHardwareInterface::ResourceState state = RenderHardwareInterface::ResourceState::Common;
        LightingStats stats;
    };

    // パス 7: Clustered Light Culling（D-RND-01、D-RND-05）。GBuffer のあと、Deferred Lighting の前に呼ぶ。
    // 出力は Render Graph
    // の外のバッファ（data.cluster_culler）なので、グラフから見ると出力の無いパス（カリングしない）。
    // 依存は Render Graph の資源ではなく登録順で保つ: GBuffer のパスの後、Deferred Lighting
    // のパスの前に登録する（順序を入れ替えない）。
    void AddClusteredLightCullingPass(RenderGraph::RenderGraph& graph, DeferredPassData& data);
}
