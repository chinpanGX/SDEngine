#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "Audio/AudioClipData.h"
#include "Core/Result.h"

namespace SDEngine::Audio
{
    // メモリ上の .ogg を、-1〜1 の波形に直す。Runtime/Audio の外からは使わない。
    // 同時に 1 つのスレッドだけで使う。bytes は、このオブジェクトより長く生きる。
    // 失敗してもログを出さない。呼んだ側が、エラーを 1 回だけ出す。
    class VorbisReader
    {
      public:
        // 失敗は InvalidFormat。2 つ以上の .ogg をつないだファイルも断る。途中でチャンネル数と周波数が変わりうるため。
        [[nodiscard]] static Result<std::unique_ptr<VorbisReader>, AudioClipError> Open(
            std::span<const std::byte> bytes);
        ~VorbisReader();

        VorbisReader(const VorbisReader&) = delete;
        VorbisReader& operator=(const VorbisReader&) = delete;

        [[nodiscard]] uint32_t GetChannelCount() const noexcept;
        [[nodiscard]] uint32_t GetSampleRate() const noexcept;
        [[nodiscard]] uint64_t GetFrameCount() const noexcept;
        // 次に読むフレーム。
        [[nodiscard]] uint64_t GetPosition() const noexcept;
        // 読めたフレーム数を返す。頼んだ数より少なければ、終わりか、読めなかった。
        [[nodiscard]] uint64_t Read(std::span<float> interleaved) noexcept;
        // 初めに戻す。失敗したら、そのあとの Read は 0 を返す。
        [[nodiscard]] bool Rewind() noexcept;

      private:
        struct Implementation;

        VorbisReader() noexcept;

        // 外部の音のライブラリの型を、ヘッダに出さない。
        std::unique_ptr<Implementation> implementation;
    };
}
