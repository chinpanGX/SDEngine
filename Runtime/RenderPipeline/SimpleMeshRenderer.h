#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/ModelUploader.h"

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
    // 簡易ライティングの光。色と強さは単位なしの係数で、露出は掛けない（Deferred 描画の骨格 FR-RND-01
    // までの仮のもの）。
    struct SimpleLighting
    {
        // 光へ向かう向き（面から光源へ）。正規化して渡す。
        Float3 to_light = {0, 1, 0};
        Float3 light_color = {1, 1, 1};
        Float3 ambient = {0.1f, 0.1f, 0.1f};
    };

    // GpuModel を、カメラ、Directional ライト 1 灯、環境光で描く（FR-RHI-06）。
    // 頂点とマテリアルは bindless の番号をルート定数で渡す（D-ENG-03）。フレームごとの定数（視点と投影の行列、光）は、
    // フレームごとのバッファ（アップロード用のヒープ。D-ENG-09）に書く。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。heap にサンプラ（CreateDefaultSamplers）を作ってから使う。
    // device、heap、frames より先に壊す。
    class SimpleMeshRenderer
    {
      public:
        // 1 フレームに Render を呼べる回数の上限。
        static constexpr uint32_t MAX_RENDERS_PER_FRAME = 4;

        // color_format は描画先の形式。深度は D32_FLOAT_S8X24_UINT（D-RND-10）。
        [[nodiscard]] static Result<std::unique_ptr<SimpleMeshRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, RenderHardwareInterface::Format color_format);

        ~SimpleMeshRenderer();
        SimpleMeshRenderer(const SimpleMeshRenderer&) = delete;
        SimpleMeshRenderer& operator=(const SimpleMeshRenderer&) = delete;

        // 今のフレーム（BeginFrame と EndFrame のあいだ）のコマンドリストに記録する。深度をクリアして model を描く。
        // target のクリアは呼び出し側。target と depth の大きさは同じにする。
        void Render(const GpuModel& model, const Camera& camera, const SimpleLighting& lighting,
                    RenderHardwareInterface::Texture& target, RenderHardwareInterface::Texture& depth);

      private:
        SimpleMeshRenderer(RenderHardwareInterface::DescriptorHeap& heap,
                           RenderHardwareInterface::FrameResources& frames);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> double_sided_pipeline;
        // フレームの数 x MAX_RENDERS_PER_FRAME 個。
        std::vector<std::unique_ptr<RenderHardwareInterface::Buffer>> frame_constants;
        uint64_t last_fence_value = 0;
        uint32_t frame_slot = 0;
        uint32_t renders_in_frame = 0;
    };
}
