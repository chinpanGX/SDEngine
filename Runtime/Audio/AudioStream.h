#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <stop_token>
#include <vector>

#include "Audio/AudioClipData.h"
#include "Core/TaskVoid.h"

namespace SDEngine::Audio
{
    class AudioDecoder;

    // 少しずつ読む声 1 つの、読み終えた波形を置く輪の形の入れ物。Runtime/Audio の外からは使わない。
    // 位置は、くり返しを延ばした通しの番号で数える。通しの番号 n のフレームは、ファイルの n % 全体のフレーム数 番目。
    // 書くのはワーカー、読むのは混ぜる処理。それぞれ、同時に 1 つのスレッドだけが使う。
    class AudioStream
    {
      public:
        // メインスレッドで呼ぶ。入れ物を確保する。書いた位置と読んだ位置を start_frame にする。
        AudioStream(std::shared_ptr<const AudioClipData> stream_clip, uint64_t start_frame);
        ~AudioStream();

        AudioStream(const AudioStream&) = delete;
        AudioStream& operator=(const AudioStream&) = delete;

        // ワーカーだけが呼ぶ。空きを全部埋める。終わりのあとは、くり返しの設定を見ずに、初めへ続けて読む。
        // 開けない、読めないときは、残りを 0 で埋めて、偽を返す。
        [[nodiscard]] bool Fill() noexcept;

        // 混ぜる処理だけが呼ぶ。frame は、読んだ位置以上、書いた位置未満。チャンネルの数だけ値が並ぶ。
        [[nodiscard]] const float* GetFrame(uint64_t frame) const noexcept;
        void SetReadFrame(uint64_t frame) noexcept;
        // このあとで GetFrame を呼ぶ。返した値より前のフレームは、読める。
        [[nodiscard]] uint64_t GetWrittenFrame() const noexcept;

        // どのスレッドからも呼べる。読み終えて待っているフレーム数。
        [[nodiscard]] uint32_t GetBufferedFrames() const noexcept;
        // 空きが 1 秒以上か、読んだ位置が書いた位置を追い越していれば真。
        [[nodiscard]] bool NeedsFill() const noexcept;

      private:
        // 空きの先頭から count フレームを書く。読めなければ、0 で埋めて偽を返す。
        [[nodiscard]] bool Decode(uint64_t frame, uint64_t count) noexcept;

        std::shared_ptr<const AudioClipData> clip;
        std::unique_ptr<AudioDecoder> decoder;
        std::vector<float> buffer;
        uint64_t capacity_frames = 0;
        // decoder が次に読む、ファイルの中の位置。ワーカーだけが使う。
        uint64_t decoder_frame = 0;
        bool has_failed = false;
        std::atomic<uint64_t> written_frame = 0;
        std::atomic<uint64_t> read_frame = 0;
    };

    // ワーカーで stream を読み足し続ける。止めるまで終わらない。
    // 1 本を使い続けるので、鳴らしているあいだは確保しない。
    TaskVoid RunAudioStream(std::shared_ptr<AudioStream> stream, std::stop_token stop_token);
}
