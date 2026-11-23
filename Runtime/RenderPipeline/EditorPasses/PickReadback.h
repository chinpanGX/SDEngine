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
        // Request に渡した、描いたシーンの ID（Scene::GetId）。番号は、そのシーンの中でだけ意味を持つ。ID
        // の読み戻しだけが使う。
        uint64_t scene_id = 0;
        // ID バッファのその画素の値（0 は無し）。succeeded が false
        // のときは意味を持たない。深度の読み戻し（is_depth）のときは使わない。
        uint32_t value = 0;
        // 読み戻せたか。false なら、値は 0 ではなく「読めなかった」（背景のクリックとして扱わない）。ID も深度も同じ。
        bool succeeded = true;
        // RequestDepth の結果か。
        bool is_depth = false;
        // 深度（Reverse-Z。near が 1、far が 0、何も描いていない画素は 0。D-CNV-02）。is_depth かつ succeeded
        // のときだけ。
        float depth = 0.0f;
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

        // 今のフレームに、深度テクスチャ（D32FloatS8X24Uint）の (x, y) の深度 1 つを読み戻す命令を記録する（FR-PLC-02。
        // Q-PLC-01: ID と同じ読み戻しの仕組み）。結果は Poll で、is_depth = true
        // で返る。範囲の外か、バッファを作れなければ false。
        [[nodiscard]] bool RequestDepth(RenderHardwareInterface::Texture& depth_texture, uint32_t x, uint32_t y,
                                        uint64_t tag);

        // GPU が終えた読み戻しを、頼んだ順に 1 つ返す。無ければ nullopt。
        [[nodiscard]] std::optional<PickReadbackResult> Poll();

        // まだ受け取っていない頼みの数。
        [[nodiscard]] uint32_t GetPendingCount() const noexcept
        {
            return static_cast<uint32_t>(this->in_flight.size());
        }

      private:
        // 使い回しのバッファ（無ければ作る。4 バイトの 1 画素）。作れなければ null。
        [[nodiscard]] std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> AcquireBuffer();

        struct Entry
        {
            std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> buffer;
            uint64_t tag = 0;
            uint64_t scene_id = 0;
            bool is_depth = false;
            // この頼みを記録したフレームの信号の値。
            uint64_t fence_value = 0;
        };

        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::FrameResources& frames;
        std::vector<Entry> in_flight;
        std::vector<std::unique_ptr<RenderHardwareInterface::ReadbackBuffer>> free_buffers;
    };
}
