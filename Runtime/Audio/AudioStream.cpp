#include "pch.h"
#include "Audio/AudioStream.h"

#include "Audio/AudioDecoder.h"
#include "Core/Async.h"
#include "Core/Log.h"

namespace SDEngine::Audio
{
    namespace
    {
        // 先に読んでおく長さ。メインスレッドが読む合図を出すので、フレームが止まっても音が切れない長さにする。
        constexpr uint64_t BUFFER_SECONDS = 4;
        // 1 度に波形へ直す量。この単位で書いた位置を公開するので、初めの音は、入れ物が満ちるのを待たずに鳴る。
        constexpr uint64_t DECODE_CHUNK_FRAMES = 4096;
    }

    AudioStream::AudioStream(std::shared_ptr<const AudioClipData> stream_clip, uint64_t start_frame)
        : clip(std::move(stream_clip)), capacity_frames(BUFFER_SECONDS * this->clip->GetSampleRate()),
          written_frame(start_frame), read_frame(start_frame)
    {
        this->buffer.resize(this->capacity_frames * this->clip->GetChannelCount());
    }

    AudioStream::~AudioStream() = default;

    bool AudioStream::Fill() noexcept
    {
        const uint64_t total_frames = this->clip->GetFrameCount();
        uint64_t written = this->written_frame.load(std::memory_order_relaxed);
        const uint64_t read = this->read_frame.load(std::memory_order_acquire);

        bool needs_seek = false;
        if (this->decoder == nullptr && !this->has_failed)
        {
            auto opened = AudioDecoder::Open(this->clip->GetEncodedBytes(), this->clip->GetFileFormat());
            if (opened)
            {
                this->decoder = std::move(*opened);
                needs_seek = written % total_frames != 0;
            }
            else
            {
                this->has_failed = true;
            }
        }
        if (read > written)
        {
            // 装置なしの実行は、入れ物を待たずに位置を進める。間のフレームは、もう使われない。
            written = read;
            this->written_frame.store(written, std::memory_order_release);
            needs_seek = true;
        }
        if (needs_seek && !this->has_failed)
        {
            this->decoder_frame = written % total_frames;
            this->has_failed = !this->decoder->Seek(this->decoder_frame);
        }

        // 読む側は、読んだ位置から後ろを読んでいる。それより 1 周先を書くと、まだ読まれていない値を壊す。
        const uint64_t end = read + this->capacity_frames;
        bool is_ok = !this->has_failed;
        while (written < end)
        {
            const uint64_t ring_offset = written % this->capacity_frames;
            const uint64_t count = std::min({DECODE_CHUNK_FRAMES, end - written, this->capacity_frames - ring_offset,
                                             total_frames - this->decoder_frame});
            if (!this->Decode(ring_offset, count))
            {
                is_ok = false;
            }
            written += count;
            this->written_frame.store(written, std::memory_order_release);
        }
        return is_ok;
    }

    bool AudioStream::Decode(uint64_t frame, uint64_t count) noexcept
    {
        const uint32_t channel_count = this->clip->GetChannelCount();
        const std::span<float> target =
            std::span<float>(this->buffer).subspan(frame * channel_count, count * channel_count);
        if (!this->has_failed)
        {
            // 読み込みのときに全部を読んで確かめてあるので、頼んだ数より少なければ、読めなかった。
            if (this->decoder->Read(target) == count)
            {
                this->decoder_frame += count;
                if (this->decoder_frame == this->clip->GetFrameCount())
                {
                    this->decoder_frame = 0;
                    this->has_failed = !this->decoder->Seek(0);
                }
                return true;
            }
            this->has_failed = true;
        }
        // 輪の古い値を鳴らさない。位置は進むので、声は終わりまで進む。
        std::ranges::fill(target, 0.0f);
        this->decoder_frame = (this->decoder_frame + count) % this->clip->GetFrameCount();
        return false;
    }

    const float* AudioStream::GetFrame(uint64_t frame) const noexcept
    {
        return this->buffer.data() + (frame % this->capacity_frames) * this->clip->GetChannelCount();
    }

    void AudioStream::SetReadFrame(uint64_t frame) noexcept
    {
        this->read_frame.store(frame, std::memory_order_release);
    }

    uint64_t AudioStream::GetWrittenFrame() const noexcept
    {
        return this->written_frame.load(std::memory_order_acquire);
    }

    uint32_t AudioStream::GetBufferedFrames() const noexcept
    {
        const uint64_t written = this->written_frame.load(std::memory_order_acquire);
        const uint64_t read = this->read_frame.load(std::memory_order_acquire);
        // 2 つを別々に読むので、あいだに読む側が進むと、入れ物より大きく見えることがある。
        return written > read ? static_cast<uint32_t>(std::min(written - read, this->capacity_frames)) : 0;
    }

    bool AudioStream::NeedsFill() const noexcept
    {
        const uint64_t written = this->written_frame.load(std::memory_order_acquire);
        const uint64_t read = this->read_frame.load(std::memory_order_acquire);
        // 1 回の仕事を小さくし過ぎないよう、1 秒の空きができてから読み足す。
        return read > written || read + this->capacity_frames - written >= this->clip->GetSampleRate();
    }

    TaskVoid RunAudioStream(std::shared_ptr<AudioStream> stream, std::stop_token stop_token)
    {
        bool has_logged = false;
        for (;;)
        {
            co_await Async::SwitchToThreadPool(stop_token);
            const bool is_ok = stream->Fill();
            co_await Async::SwitchToMainThread(FrameTiming::Simulation, stop_token);
            if (!is_ok && !has_logged)
            {
                has_logged = true;
                LogError("Audio", "A streaming audio clip could not be decoded. The voice plays silence.");
            }
            // 条件は、コルーチンのフレームに置かれる。待つたびに確保しない。
            co_await Async::WaitUntil([target = stream.get()] { return target->NeedsFill(); }, FrameTiming::Simulation,
                                      stop_token);
        }
    }
}
