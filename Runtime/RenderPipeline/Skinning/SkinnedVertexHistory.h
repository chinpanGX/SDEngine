#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/ResourceState.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
}

namespace SDEngine::RenderPipeline
{
    // スキンメッシュ 1 プリミティブの変形後の頂点バッファ 2 本（今、前）。
    // 変形したフレームで今と前を入れ替え、前に変形後の位置を残す。変形しなかったフレームと最初の変形では、
    // 前を今と同じバッファにする（モーションベクトルが 0 になる）。2 本とも作るときに確保する。
    class SkinnedVertexHistory
    {
      public:
        // 2 本を作り、SRV と UAV を足す。最初は前 = 今。
        [[nodiscard]] static std::unique_ptr<SkinnedVertexHistory> Create(RenderHardwareInterface::Device& device,
                                                                          RenderHardwareInterface::DescriptorHeap& heap,
                                                                          uint32_t vertex_count);

        // 変形するフレームの前に呼ぶ。今だったバッファが前になり、もう 1 本が今（書き先）になる。
        // 最初の変形（まだ 1 度も書いていない）では入れ替えず、前 = 今のままにする。
        void BeginDeform() noexcept;
        // 変形しないフレームに呼ぶ。前を今と同じバッファにする。
        void HoldCurrent() noexcept;
        // 1 度も変形していない状態に戻す。次の BeginDeform は入れ替えず、前 = 今になる。HoldCurrent だけでは、
        // 次の BeginDeform が入れ替えて、捨てたはずの頂点が前に戻る。
        void Discard() noexcept;

        [[nodiscard]] RenderHardwareInterface::Buffer& GetCurrent() const noexcept;
        [[nodiscard]] RenderHardwareInterface::Buffer& GetPrevious() const noexcept;
        [[nodiscard]] RenderHardwareInterface::ResourceState& GetCurrentState() noexcept;
        [[nodiscard]] uint32_t GetVertexCount() const noexcept;
        // 解放のために 2 本を 1 本ずつ取り出す（今と前が同じバッファでも、2 本とも別々に持つ）。
        [[nodiscard]] RenderHardwareInterface::Buffer& GetBuffer(uint32_t slot) const noexcept;
        [[nodiscard]] std::unique_ptr<RenderHardwareInterface::Buffer> TakeBuffer(uint32_t slot) noexcept;

      private:
        std::array<std::unique_ptr<RenderHardwareInterface::Buffer>, 2> buffers;
        std::array<RenderHardwareInterface::ResourceState, 2> states = {RenderHardwareInterface::ResourceState::Common,
                                                                        RenderHardwareInterface::ResourceState::Common};
        uint32_t current = 0;
        uint32_t previous = 0;
        uint32_t vertex_count = 0;
        // 1 度でも変形して書いたか。
        bool written = false;
    };
}
