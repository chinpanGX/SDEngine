#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "Core/Result.h"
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

namespace SDEngine::RenderPipeline
{
    class MaterialCache;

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

      private:
        RaytracingScene() = default;

        RenderHardwareInterface::Device* device = nullptr;
        std::unique_ptr<RenderHardwareInterface::TopLevelAS> tlas;
        // slot ごとのインスタンスの表（Upload ヒープ）。
        std::vector<std::unique_ptr<RenderHardwareInterface::Buffer>> tables;
        // プリミティブのインデックスバッファを鍵にする。モデルを解放してアドレスが再利用されても古い BLAS を使わない
        // ように、頂点バッファと数も覚えて照合する。keep_frames 回の更新のあいだ使われなかったものは捨てる。
        struct BlasEntry
        {
            std::unique_ptr<RenderHardwareInterface::BottomLevelAS> blas;
            const RenderHardwareInterface::Buffer* vertices = nullptr;
            uint32_t index_count = 0;
            uint64_t last_used = 0;
        };
        std::unordered_map<const RenderHardwareInterface::Buffer*, BlasEntry> blases;
        uint64_t update_count = 0;
        uint32_t keep_frames = 0;
        bool overflow_warned = false;
        // 毎フレーム使い回す（確保しない）。
        std::vector<RenderHardwareInterface::TlasInstance> instances;
        uint32_t max_instances = 0;
    };
}
