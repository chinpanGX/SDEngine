#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "Core/Result.h"
#include "RenderGraph/RenderGraphResources.h"
#include "RenderHardwareInterface/AccelerationStructure.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class DescriptorHeap;
    class Device;
}

namespace SDEngine::RenderGraph
{
    class RenderGraph;
}

namespace SDEngine::RenderPipeline
{
    class MaterialCache;
    class SkinningPass;

    // インスタンスの表の 1 行が、どの描画項目のどのプリミティブから来たか（行ごとのマテリアルを引くため。FR-GI-02）。
    struct RaytracingRowSource
    {
        // RenderScene::meshes の番号。
        uint32_t item = 0;
        // そのメッシュのプリミティブの番号（マテリアルのスロット）。
        uint32_t primitive = 0;
    };

    // シーンの BLAS（メッシュのプリミティブごとに 1 回だけ構築）と TLAS（毎フレーム作り直す）、インスタンスの表
    // （RaytracingInstanceData の並び。TLAS の InstanceID が行番号）を持つ（FR-GI-01）。
    // 毎フレームのヒープ確保は 0（NFR-11）。BLAS を新しく作るフレームだけ確保する。
    // 半透明のメッシュは入れない（影を落とさない）。
    class RaytracingScene
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<RaytracingScene>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap, uint32_t slot_count,
            uint32_t max_instances);

        // scene のメッシュから、必要な BLAS を構築し、slot のインスタンスの表と TLAS を構築するコマンドを記録する。
        // models は scene.meshes[].model の添字で引く。
        // 半透明かは Deferred と同じく、マテリアルの参照（scene.materials）を materials で引いて決める
        // （materials が nullptr、または引けないときは、半透明にしない）。
        // 毎フレーム TLAS を作り直す（ALLOW_UPDATE の更新は使わない）。
        // Update は 1 フレームに 1 回だけ呼ぶ（BLAS を捨てる keep_frames は Update の呼び出し回数で数える）。
        [[nodiscard]] Result<void> Update(RenderHardwareInterface::CommandList& commands, const RenderScene& scene,
                                          std::span<const GpuModel> models, MaterialCache* materials, uint32_t slot);

        [[nodiscard]] RenderHardwareInterface::TopLevelAS& GetTlas() noexcept
        {
            return *this->tlas;
        }
        // TLAS と、TLAS が指す BLAS の全体を、1 つのリソースとして graph に取り込む。グラフを組むたびに呼ぶ。
        // BLAS を構築か refit するパスと Update を呼ぶパスは AccelerationStructureWrite を、レイを飛ばすパスは
        // AccelerationStructureRead を宣言する。BLAS を分けないのは、レイが TLAS を通してだけ BLAS を読むため
        // （BLAS ごとの UAV のバリアは、構築と refit のコマンドが自分で出す）。
        [[nodiscard]] RenderGraph::BufferHandle ImportAccelerationStructures(RenderGraph::RenderGraph& graph);
        // slot のインスタンスの表の SRV の番号（StructuredBuffer<RaytracingInstanceData>）。
        [[nodiscard]] uint32_t GetInstanceTableSrvIndex(uint32_t slot) const noexcept;
        [[nodiscard]] uint32_t GetInstanceCount(uint32_t slot) const noexcept
        {
            return this->tlas->GetInstanceCount(slot);
        }
        [[nodiscard]] size_t GetBlasCount() const noexcept
        {
            return this->blases.size();
        }
        // スキニングしない BLAS を構築した回数。
        [[nodiscard]] uint64_t GetStaticBlasBuildCount() const noexcept
        {
            return this->static_blas_build_count;
        }
        // 作り直しで外し、まだ残している BLAS の数。
        [[nodiscard]] size_t GetRetiredBlasCount() const noexcept
        {
            return this->retired_blases.size();
        }

        // --- スキニングしたメッシュの BLAS（FR-GI-06）---
        // スキンのあるメッシュ項目（RenderMeshItem::bone_count > 0）ごとに、変形後の頂点バッファ（SkinningPass）から
        // BLAS を 1 つ持つ（プリミティブごとに 1 ジオメトリ。ALLOW_UPDATE | PREFER_FAST_BUILD）。
        // 初めて見た項目は構築し、ポーズの版の番号（SkinningPass::GetPoseVersion）が、前に構築か refit したときと
        // 違うときだけ refit を 1 回行う。構築も refit も、更新 1 回と数える。
        //
        // Skinning のパスの実行のあと、Update（TLAS の構築）の前に呼ぶ（BlasUpdatePass が呼ぶ）。
        // 同じフレームに 2 回呼んでも、2 回目は何もしない。
        //
        // Update は、この BLAS がある項目を 1 つのインスタンスにし、インスタンスの表でジオメトリの数だけ続いた行を
        // 使う（行番号は InstanceID() + GeometryIndex()。ほかのメッシュは 1 ジオメトリなので InstanceID() のまま）。
        // 変形後の頂点バッファが無いプリミティブは、今までどおりバインド姿勢の BLAS にする。
        [[nodiscard]] Result<void> UpdateSkinnedBlas(RenderHardwareInterface::CommandList& commands,
                                                     const RenderScene& scene, std::span<const GpuModel> models,
                                                     MaterialCache* materials, const SkinningPass& skinning);

        // UpdateSkinnedBlas が構築か refit する項目の数。0 のフレームは、BlasUpdate のパスを登録しない。
        // スキニングした BLAS を使うあいだは、毎フレーム呼ぶ（項目とメッシュの対応が変わったのを、ここで見つける）。
        [[nodiscard]] uint32_t CountPendingSkinnedBlas(const RenderScene& scene, std::span<const GpuModel> models,
                                                       MaterialCache* materials, const SkinningPass& skinning);

        // 項目（scene.meshes の番号）のスキニングした BLAS を、構築か refit した回数。BLAS が無ければ 0。
        [[nodiscard]] uint64_t GetBlasUpdateCount(uint32_t item_index) const noexcept;

        // 最後の Update が書いた行の出どころ（行番号の順）。次の Update まで有効。
        [[nodiscard]] std::span<const RaytracingRowSource> GetRowSources() const noexcept
        {
            return this->row_sources;
        }

      private:
        RaytracingScene() = default;

        // スキニングした BLAS の 1 ジオメトリ（プリミティブ 1 つ）。
        struct SkinnedGeometry
        {
            uint32_t primitive = 0;
            // 今の変形後の頂点バッファ（SkinningPass が変形のたびに 2 本を入れ替える）と、その SRV。
            RenderHardwareInterface::Buffer* vertices = nullptr;
            RenderHardwareInterface::DescriptorIndex vertex_srv = 0;
            RenderHardwareInterface::Buffer* indices = nullptr;
            uint32_t index_count = 0;
            // 元のプリミティブの GpuPrimitive::upload_id。
            uint64_t upload_id = 0;
        };
        // スキンのあるメッシュ項目の BLAS。model と mesh は、項目の番号が別のメッシュを指すようになったかの照合用。
        struct SkinnedBlas
        {
            std::unique_ptr<RenderHardwareInterface::BottomLevelAS> blas;
            uint32_t model = 0;
            uint32_t mesh = 0;
            std::vector<SkinnedGeometry> geometries;
            // 構築と refit の回数。
            uint64_t update_count = 0;
            // 最後に構築か refit したときの、ポーズの版の番号（SkinningPass::GetPoseVersion）。
            uint64_t pose_version = 0;
            // 最後に TLAS へ入れたときの RaytracingScene::update_count。
            uint64_t last_used = 0;
        };
        // commands が nullptr なら、構築か refit する項目を数えるだけ。
        [[nodiscard]] Result<uint32_t> ProcessSkinnedBlas(RenderHardwareInterface::CommandList* commands,
                                                          const RenderScene& scene, std::span<const GpuModel> models,
                                                          MaterialCache* materials, const SkinningPass& skinning);

        // scene.meshes の番号を鍵にする。keep_frames 回の更新のあいだ TLAS に入らなかったものは捨てる。
        std::unordered_map<uint32_t, SkinnedBlas> skinned_blases;
        // 作り直しで外した古い BLAS（外したときの update_count と組にする）。飛行中のフレームが使い終えるまで残す。
        // スキニングした BLAS も、しない BLAS も入る。
        std::vector<std::pair<uint64_t, std::unique_ptr<RenderHardwareInterface::BottomLevelAS>>> retired_blases;
        // ProcessSkinnedBlas が使い回す（毎フレーム確保しない）。
        std::vector<SkinnedGeometry> skinned_scratch;

        RenderHardwareInterface::Device* device = nullptr;
        std::unique_ptr<RenderHardwareInterface::TopLevelAS> tlas;
        // slot ごとのインスタンスの表（Upload ヒープ）。
        std::vector<std::unique_ptr<RenderHardwareInterface::Buffer>> tables;
        // プリミティブのインデックスバッファを鍵にする。モデルを解放してアドレスが再利用されても古い BLAS を使わない
        // ように、頂点バッファ、数、載せた番号も覚えて照合する。頂点バッファのアドレスまで同じになることがあるので、
        // 載せた番号が要る。keep_frames 回の更新のあいだ使われなかったものは捨てる。
        struct BlasEntry
        {
            std::unique_ptr<RenderHardwareInterface::BottomLevelAS> blas;
            const RenderHardwareInterface::Buffer* vertices = nullptr;
            uint32_t index_count = 0;
            uint64_t upload_id = 0;
            uint64_t last_used = 0;
        };
        std::unordered_map<const RenderHardwareInterface::Buffer*, BlasEntry> blases;
        uint64_t update_count = 0;
        uint64_t static_blas_build_count = 0;
        uint32_t keep_frames = 0;
        bool overflow_warned = false;
        // 毎フレーム使い回す（確保しない）。
        std::vector<RenderHardwareInterface::TlasInstance> instances;
        uint32_t max_instances = 0;
        // 毎フレーム使い回す（確保しない）。
        std::vector<RaytracingRowSource> row_sources;
    };
}
