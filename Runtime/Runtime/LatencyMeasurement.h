#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "EditorLink/LatencyProbe.h"

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class Device;
    class FrameResources;
    class ReadbackBuffer;
    class Texture;
}

namespace SDEngine
{
    // 値の変更から Scene View の絵に出るまでの遅れの測定（NFR-10。`--measure-latency <出力>`）。
    // 毎フレーム、Present の前に、描き先の中央の画素を読み戻しのバッファにコピーする（測る間だけ。GPU
    // の完了は待たない）。 GPU が終えたコピーを順に読み、変更を反映したフレームの前の色から変わった最初のフレームを N1
    // にする（LatencyProbe）。 100 組がそろったら、N0、N1 を JSON に書く。メインスレッドだけで使う。
    class LatencyMeasurement
    {
      public:
        static constexpr uint32_t SAMPLE_COUNT = 100;

        // frame_count は、FrameResources のフレーム・イン・フライトの数。読み戻しのバッファは、それより 1 つ多く持つ
        // （使い回すバッファの GPU の完了を待たないため）。
        LatencyMeasurement(std::filesystem::path output_path, uint32_t frame_count);
        ~LatencyMeasurement();
        LatencyMeasurement(const LatencyMeasurement&) = delete;
        LatencyMeasurement& operator=(const LatencyMeasurement&) = delete;

        // SyncReceiver が命令を反映したときに呼ぶ。SetFields だけを測る。
        void OnCommandApplied(int32_t seq, int32_t frame, std::string_view type);

        // BeginFrame と EndFrame のあいだ、描き終えたあとに呼ぶ。描き先の中央の画素のコピーを記録する。
        void RecordCopy(RenderHardwareInterface::Device& device, RenderHardwareInterface::FrameResources& frames,
                        RenderHardwareInterface::CommandList& commands, RenderHardwareInterface::Texture& target,
                        int32_t frame);

        // Present のあとに呼ぶ。GPU が終えたコピーを読み、100 組そろったら出力に書く。
        void Poll(RenderHardwareInterface::FrameResources& frames);

        // 100 組そろっていなくても、あるぶんを出力に書く（終わるとき）。書き済みなら何もしない。
        void WriteOutput();

        [[nodiscard]] const EditorLink::LatencyProbe& GetProbe() const noexcept
        {
            return this->probe;
        }

      private:
        struct Slot
        {
            std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> readback;
            int32_t frame = 0;
            uint64_t fence_value = 0;
            uint32_t x = 0;
            uint32_t y = 0;
            bool in_flight = false;
        };

        std::filesystem::path output_path;
        EditorLink::LatencyProbe probe;
        std::vector<Slot> slots;
        uint32_t next_slot = 0;
        uint32_t oldest_slot = 0;
        uint32_t in_flight_count = 0;
        // 最後に読めた画素と、いま待っている変更の前の画素。
        std::optional<uint32_t> last_pixel;
        std::optional<uint32_t> reference_pixel;
        bool output_written = false;
    };
}
