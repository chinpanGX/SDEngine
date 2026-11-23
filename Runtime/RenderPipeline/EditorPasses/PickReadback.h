#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class FrameResources;
    class ReadbackBuffer;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    // 読み戻した ID（FR-SV-04）。tag は、頼んだ側が付けた印（頼みを区別する）。
    struct PickReadbackResult
    {
        uint64_t tag = 0;
        // Request に渡した、描いたシーンの ID（Scene::GetId）。番号は、そのシーンの中でだけ意味を持つ。
        uint64_t scene_id = 0;
        // ID バッファのその画素の値（0 は無し）。succeeded が false のときは意味を持たない。
        uint32_t value = 0;
        // 読み戻せたか。false なら、値は 0 ではなく「読めなかった」（背景のクリックとして扱わない）。
        bool succeeded = true;
    };

    // ID バッファ（R32_UINT）の 1 画素を、GPU から CPU へ読み戻す（FR-SV-04。Q-PLC-01: ピッキングの読み戻し。1 フレーム
    // 遅れてよい）。頼む（Request）と同じフレームでは待たず、GPU が終えたあとの Poll で受け取る。
    // 読み戻しのバッファは、使い終えたら使い回す（定常状態でヒープを確保しない。D-ENG-37。同時に頼んだ数まで増える）。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。device、frames より先に壊す。
    class PickReadback
    {
      public:
        PickReadback(RenderHardwareInterface::Device& device, RenderHardwareInterface::FrameResources& frames);
        ~PickReadback();
        PickReadback(const PickReadback&) = delete;
        PickReadback& operator=(const PickReadback&) = delete;

        // 今のフレーム（BeginFrame と EndFrame のあいだ）に、id_texture の (x, y) の 1 画素を読み戻す命令を記録する。
        // id_texture は R32_UINT。範囲の外か、バッファを作れなければ false。
        // scene_id は、id_texture を描いたシーンの ID（結果に付いて返る）。
        [[nodiscard]] bool Request(RenderHardwareInterface::Texture& id_texture, uint32_t x, uint32_t y, uint64_t tag,
                                   uint64_t scene_id);

        // GPU が終えた読み戻しを、頼んだ順に 1 つ返す。無ければ nullopt。
        [[nodiscard]] std::optional<PickReadbackResult> Poll();

        // まだ受け取っていない頼みの数。
        [[nodiscard]] uint32_t GetPendingCount() const noexcept
        {
            return static_cast<uint32_t>(this->in_flight.size());
        }

      private:
        struct Entry
        {
            std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> buffer;
            uint64_t tag = 0;
            uint64_t scene_id = 0;
            // この頼みを記録したフレームの信号の値。
            uint64_t fence_value = 0;
        };

        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::FrameResources& frames;
        std::vector<Entry> in_flight;
        std::vector<std::unique_ptr<RenderHardwareInterface::ReadbackBuffer>> free_buffers;
    };
}
