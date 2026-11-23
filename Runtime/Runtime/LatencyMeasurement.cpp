#include "Runtime/LatencyMeasurement.h"

#include <format>
#include <fstream>
#include <system_error>

#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Latency";

        std::string DescribeCode(HRESULT hr)
        {
            return std::format("0x{:08X}", static_cast<uint32_t>(hr));
        }
    }

    LatencyMeasurement::LatencyMeasurement(std::filesystem::path path, uint32_t frame_count)
        : output_path(std::move(path)), probe(SAMPLE_COUNT), slots(frame_count + 1)
    {
    }

    LatencyMeasurement::~LatencyMeasurement() = default;

    void LatencyMeasurement::OnCommandApplied(int32_t seq, int32_t frame, std::string_view type)
    {
        if (type != "SetFields")
        {
            return;
        }
        // 前の変更の組がまだ決まらないとき（または 100 組そろったあと）は、probe が数えない。基準の色は替えない。
        LogInfo(LOG_CATEGORY, std::format("SetFields（seq {}）をフレーム {} で反映した", seq, frame));
        const bool accepted = !this->probe.HasPending() && !this->probe.IsFull();
        this->probe.OnChangeApplied(seq, frame);
        if (accepted)
        {
            this->reference_pixel = this->last_pixel;
        }
    }

    void LatencyMeasurement::RecordCopy(RenderHardwareInterface::Device& device,
                                        RenderHardwareInterface::FrameResources& frames,
                                        RenderHardwareInterface::CommandList& commands,
                                        RenderHardwareInterface::Texture& target, int32_t frame)
    {
        if (this->probe.IsFull())
        {
            return;
        }
        Slot& slot = this->slots[this->next_slot];
        if (slot.in_flight)
        {
            // 前の読み戻しをまだ読んでいない。このフレームは測らない。
            return;
        }
        if (!slot.readback || slot.readback->GetWidth() != target.GetWidth() ||
            slot.readback->GetHeight() != target.GetHeight())
        {
            slot.readback.reset();
            auto created = RenderHardwareInterface::ReadbackBuffer::Create(device, target);
            if (!created)
            {
                LogError(LOG_CATEGORY, std::format("読み戻しのバッファを作れない: {}", DescribeCode(created.error())));
                return;
            }
            slot.readback = std::move(*created);
        }
        commands.CopyTextureToReadback(target, *slot.readback);
        slot.frame = frame;
        slot.fence_value = frames.GetFrameFenceValue();
        slot.x = target.GetWidth() / 2;
        slot.y = target.GetHeight() / 2;
        slot.in_flight = true;
        this->next_slot = (this->next_slot + 1) % static_cast<uint32_t>(this->slots.size());
        ++this->in_flight_count;
    }

    void LatencyMeasurement::Poll(RenderHardwareInterface::FrameResources& frames)
    {
        const uint64_t completed = frames.GetCompletedFenceValue();
        while (this->in_flight_count > 0)
        {
            Slot& slot = this->slots[this->oldest_slot];
            if (completed < slot.fence_value)
            {
                break;
            }
            const auto pixel = slot.readback->ReadPixel(slot.x, slot.y);
            if (pixel)
            {
                // 変更を待っていて、基準の色があるときだけ、変わったかを見る。
                const bool changed = this->reference_pixel && *pixel != *this->reference_pixel;
                this->probe.OnPixelRead(slot.frame, changed);
                if (this->last_pixel != *pixel)
                {
                    // 色が変わったときだけ書く（毎フレームは書かない）。測定がそろわないときの手がかり。
                    LogInfo(LOG_CATEGORY, std::format("フレーム {} の中央の画素: 0x{:08X}", slot.frame, *pixel));
                }
                this->last_pixel = *pixel;
            }
            else
            {
                LogError(LOG_CATEGORY, std::format("画素を読み戻せない: {}", DescribeCode(pixel.error())));
            }
            slot.in_flight = false;
            this->oldest_slot = (this->oldest_slot + 1) % static_cast<uint32_t>(this->slots.size());
            --this->in_flight_count;
        }
        if (this->probe.IsFull())
        {
            this->WriteOutput();
        }
    }

    void LatencyMeasurement::WriteOutput()
    {
        if (this->output_written)
        {
            return;
        }
        this->output_written = true;
        // 読む側が書きかけを読まないよう、別の名前に書いてから改名する。
        std::filesystem::path temporary = this->output_path;
        temporary += ".tmp";
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            const std::string json = this->probe.ToJson();
            file.write(json.data(), static_cast<std::streamsize>(json.size()));
            if (!file)
            {
                LogError(LOG_CATEGORY, std::format("遅れの測定を書けない: {}", temporary.string()));
                return;
            }
        }
        std::error_code error;
        std::filesystem::rename(temporary, this->output_path, error);
        if (error)
        {
            LogError(LOG_CATEGORY, std::format("遅れの測定の出力を改名できない: {}", error.message()));
            return;
        }
        const auto median = this->probe.GetMedianDelay();
        LogInfo(LOG_CATEGORY, std::format("遅れの測定を書いた: {}（{} 組、中央値 {} フレーム、数えなかった変更 {}）",
                                          this->output_path.string(), this->probe.GetSamples().size(),
                                          median.value_or(-1.0), this->probe.GetDroppedCount()));
    }
}
