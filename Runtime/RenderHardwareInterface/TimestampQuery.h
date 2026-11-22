#pragma once

#include <cstdint>
#include <memory>
#include <span>

#include <wrl/client.h>

#include "Core/Result.h"

struct ID3D12QueryHeap;
struct ID3D12Resource;

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class Device;

    // タイムスタンプのクエリヒープと、フレーム・イン・フライトの数だけの読み戻し先。フレームごとの区画（slot）に
    // queries_per_frame 個ずつ持つ。GPU が使い終えた区画だけを ReadTicks で読む。
    class TimestampQuery
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<TimestampQuery>> Create(Device& device, uint32_t queries_per_frame,
                                                                            uint32_t frame_count);

        ~TimestampQuery();
        TimestampQuery(const TimestampQuery&) = delete;
        TimestampQuery& operator=(const TimestampQuery&) = delete;

        // index は区画の中の番号。範囲の外は Check で止める。
        void Write(CommandList& commands, uint32_t slot, uint32_t index);
        // 区画の先頭から count 個を読み戻し先へ写す。Write したものだけを数える。
        void Resolve(CommandList& commands, uint32_t slot, uint32_t count);
        // Resolve を記録したコマンドを GPU が終えてから呼ぶ。ticks.size() 個を区画の先頭から読む。
        [[nodiscard]] Result<void> ReadTicks(uint32_t slot, std::span<uint64_t> ticks) const;
        // 1 秒あたりの tick の数（直接キューの GetTimestampFrequency）。
        [[nodiscard]] uint64_t GetFrequency() const noexcept;
        [[nodiscard]] uint32_t GetQueriesPerFrame() const noexcept;
        [[nodiscard]] uint32_t GetFrameCount() const noexcept;

      private:
        TimestampQuery() = default;

        Microsoft::WRL::ComPtr<ID3D12QueryHeap> heap;
        Microsoft::WRL::ComPtr<ID3D12Resource> readback;
        uint64_t frequency = 0;
        uint32_t queries_per_frame = 0;
        uint32_t frame_count = 0;
    };
}
