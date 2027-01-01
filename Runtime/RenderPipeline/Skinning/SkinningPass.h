#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Asset/ModelData.h"
#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/ResourceState.h"
#include "RenderPipeline/Skinning/SkinnedVertexHistory.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class RootSignature;
}

namespace SDEngine::RenderPipeline
{
    struct GpuModel;
    struct RenderScene;

    // スキニングの CPU の基準実装（double で計算する。GPU との比較用）。
    // 位置 = Σ ウェイト × (バインド姿勢の位置 × ボーンの行列)。bones は、GPU に渡す行列（逆バインド行列 ×
    // ボーンのワールド行列 × メッシュのワールド行列の逆）。範囲の外の JOINTS は無視する（GPU と同じ）。
    [[nodiscard]] std::vector<Float3> SkinVerticesOnCpu(std::span<const Asset::Vertex> vertices,
                                                        std::span<const Asset::SkinVertex> skin,
                                                        std::span<const Matrix4x4> bones);

    // スキニングのコンピュートのパス。スキンのあるメッシュ項目（RenderMeshItem::bone_count > 0）ごとに、
    // 変形後の頂点のバッファ（Asset::Vertex の並び）を持ち、骨の行列が前のフレームから変わったときだけ変形し直す。
    // 変わらないフレームは、パスを登録しない。描画（Depth Prepass、GBuffer、影、Toon）は、変形後の SRV
    // を頂点として読む。 変形後のバッファは、項目の番号とプリミティブの番号で引く。
    class SkinningPass
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<SkinningPass>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, const RenderHardwareInterface::RootSignature& root);
        ~SkinningPass();
        SkinningPass(const SkinningPass&) = delete;
        SkinningPass& operator=(const SkinningPass&) = delete;

        // 変形の対象を決め、骨の行列をリングへ書く。Render Graph にパスを登録する前に、毎フレーム 1 回呼ぶ。
        // Device は frames を通して使う。BeginFrame と EndFrame のあいだ。
        void Prepare(const RenderScene& scene, std::span<const GpuModel> models);

        // 変形後の頂点の SRV。item_index は scene.meshes の番号。無いとき（スキンの無い項目）は false。
        [[nodiscard]] bool FindDeformed(uint32_t item_index, uint32_t primitive_index,
                                        RenderHardwareInterface::DescriptorIndex& srv) const;

        // 前フレームの変形後の頂点の SRV（モーションベクトル用）。変形しなかったフレームは FindDeformed
        // と同じ。
        [[nodiscard]] bool FindPreviousDeformed(uint32_t item_index, uint32_t primitive_index,
                                                RenderHardwareInterface::DescriptorIndex& srv) const;

        // 変形後の頂点のバッファ（テストの読み戻し用）。無いときは null。
        [[nodiscard]] RenderHardwareInterface::Buffer* GetDeformedBuffer(uint32_t item_index,
                                                                         uint32_t primitive_index) const;
        [[nodiscard]] RenderHardwareInterface::Buffer* GetPreviousDeformedBuffer(uint32_t item_index,
                                                                                 uint32_t primitive_index) const;

        // 今のフレームの Prepare が変形するプリミティブの数。0 ならパスを登録しない。
        [[nodiscard]] uint32_t GetDispatchCount() const noexcept;

        // 項目（scene.meshes の番号）のポーズの版の番号。変形し直すたびに、ほかの項目とも重ならない新しい値になる
        // （最初の変形を含む）。まだ変形していなければ 0。スキニングした BLAS が、前に refit したときの番号と比べる。
        [[nodiscard]] uint64_t GetPoseVersion(uint32_t item_index) const noexcept;

        // 前のフレームの頂点と骨の行列を使わないようにする。シーンを切り替えたときに、Prepare の前に呼ぶ。次の
        // Prepare は全部の項目を変形し直し、前の頂点は今と同じになる（モーションベクトルが 0）。
        void DiscardHistory() noexcept;

        // 今のフレームの変形のパスを登録する（GetDispatchCount が 0 のときは何もしない）。
        void AddPass(RenderGraph::RenderGraph& graph);

      private:
        struct Deformed
        {
            // 変形後の頂点バッファ 2 本（今、前）。まだ作っていなければ null。
            std::unique_ptr<SkinnedVertexHistory> history;
            // 元のプリミティブの GpuPrimitive::upload_id。違えば、載せ直した別の中身なので作り直す。
            uint64_t upload_id = 0;
        };
        struct Instance
        {
            uint32_t model = UINT32_MAX;
            uint32_t mesh = UINT32_MAX;
            // 変形したエンティティの RenderMeshItem::entity_index。シーンを足すか閉じると、描く並びの番号がずれる。
            // 番号でなくエンティティで照合して、別のキャラクターの前の頂点を使わないようにする。0 は番号で引く。
            uint32_t entity_index = 0;
            std::vector<Deformed> primitives;
            // 前に変形したときのボーンの行列（変わったかの比較用）。
            std::vector<Matrix4x4> last_bones;
            bool has_last = false;
            // 今のフレームで骨の行列が変わり、まだリングへ書いていない。
            bool pending_upload = false;
            // 最後に変形を決めたときの pose_counter。
            uint64_t pose_version = 0;
        };
        struct Dispatch
        {
            uint32_t item_index = 0;
            uint32_t primitive_index = 0;
            RenderHardwareInterface::DescriptorIndex bind_srv = 0;
            RenderHardwareInterface::DescriptorIndex skin_srv = 0;
            uint32_t bones_offset = 0;
            uint32_t bone_count = 0;
        };
        struct Retired
        {
            std::unique_ptr<RenderHardwareInterface::Buffer> buffer;
            RenderHardwareInterface::DescriptorIndex srv = 0;
            RenderHardwareInterface::DescriptorIndex uav = 0;
            uint64_t fence_value = 0;
        };

        SkinningPass() = default;
        void Retire(Deformed& deformed);
        // 変形の結果を、描く並びの項目に合わせて並べ替える。instances は、scene.meshes 以上の長さにしてから呼ぶ。
        void MatchInstances(const RenderScene& scene);
        [[nodiscard]] const SkinnedVertexHistory* FindHistory(uint32_t item_index, uint32_t primitive_index) const;

        RenderHardwareInterface::Device* device = nullptr;
        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        RenderHardwareInterface::FrameResources* frames = nullptr;
        const RenderHardwareInterface::RootSignature* root = nullptr;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> pipeline;
        RenderHardwareInterface::DescriptorIndex ring_index = 0;
        std::vector<Instance> instances;
        // 変形を決めるたびに進める。項目が作り直されても、同じ番号を 2 度使わない。
        uint64_t pose_counter = 0;
        std::vector<Dispatch> dispatches;
        // dispatches を作ったフレーム（同じフレームの 2 つめの View でも、変形の一覧を消さない）。
        uint64_t dispatch_frame = UINT64_MAX;
        std::vector<Retired> retired;
    };
}
