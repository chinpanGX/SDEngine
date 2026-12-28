#include "pch.h"
#include "Audio/AudioDecoder.h"

#include <miniaudio.h>

#include "Audio/VorbisReader.h"

namespace SDEngine::Audio
{
    namespace
    {
        // 読んで捨てるときの、1 回の長さ。
        constexpr uint64_t SKIP_CHUNK_FRAMES = 4096;

        [[nodiscard]] ma_encoding_format ToEncodingFormat(AudioFileFormat format) noexcept
        {
            switch (format)
            {
            case AudioFileFormat::Wav:
                return ma_encoding_format_wav;
            case AudioFileFormat::Vorbis:
                return ma_encoding_format_vorbis;
            case AudioFileFormat::Mp3:
                return ma_encoding_format_mp3;
            case AudioFileFormat::Flac:
                return ma_encoding_format_flac;
            }
            return ma_encoding_format_unknown;
        }

        // 今の位置から count フレームを読んで捨てる。終わりに当たったら偽。
        [[nodiscard]] bool SkipFrames(AudioDecoder& decoder, uint64_t count) noexcept
        {
            std::array<float, SKIP_CHUNK_FRAMES * 2> discarded{};
            uint64_t remaining = count;
            while (remaining != 0)
            {
                const uint64_t chunk = std::min(remaining, SKIP_CHUNK_FRAMES);
                if (decoder.Read(std::span(discarded).first(chunk * decoder.GetChannelCount())) != chunk)
                {
                    return false;
                }
                remaining -= chunk;
            }
            return true;
        }
    }

    struct AudioDecoder::Implementation
    {
        ma_decoder decoder{};
        bool is_open = false;
        // OGG のときだけ持つ。このときは、decoder を使わない。
        std::unique_ptr<VorbisReader> vorbis;

        ~Implementation()
        {
            if (this->is_open)
            {
                ma_decoder_uninit(&this->decoder);
            }
        }
    };

    AudioDecoder::AudioDecoder() noexcept = default;
    AudioDecoder::~AudioDecoder() = default;

    Result<std::unique_ptr<AudioDecoder>, AudioClipError> AudioDecoder::Open(std::span<const std::byte> bytes,
                                                                             AudioFileFormat format)
    {
        std::unique_ptr<AudioDecoder> result(new AudioDecoder());
        result->implementation = std::make_unique<Implementation>();
        result->format = format;

        if (format == AudioFileFormat::Vorbis)
        {
            auto vorbis = VorbisReader::Open(bytes);
            if (!vorbis)
            {
                return std::unexpected(vorbis.error());
            }
            if ((*vorbis)->GetChannelCount() > 2)
            {
                return std::unexpected(AudioClipError::TooManyChannels);
            }
            result->channel_count = (*vorbis)->GetChannelCount();
            result->sample_rate = (*vorbis)->GetSampleRate();
            result->written_frame_count = (*vorbis)->GetFrameCount();
            result->implementation->vorbis = std::move(*vorbis);
            return result;
        }

        // チャンネル数と周波数は、ファイルのまま受け取る。周波数は、鳴らすときに直す。
        ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
        // 形式を指定しないと、拡張子と違う中身を、別の形式として読んでしまう。
        config.encodingFormat = ToEncodingFormat(format);
        ma_decoder& decoder = result->implementation->decoder;
        if (ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &decoder) != MA_SUCCESS)
        {
            return std::unexpected(AudioClipError::InvalidFormat);
        }
        result->implementation->is_open = true;

        ma_format sample_format = ma_format_unknown;
        ma_uint32 channel_count = 0;
        ma_uint32 sample_rate = 0;
        if (ma_decoder_get_data_format(&decoder, &sample_format, &channel_count, &sample_rate, nullptr, 0) !=
                MA_SUCCESS ||
            channel_count == 0 || sample_rate == 0)
        {
            return std::unexpected(AudioClipError::InvalidFormat);
        }
        if (channel_count > 2)
        {
            return std::unexpected(AudioClipError::TooManyChannels);
        }
        result->channel_count = channel_count;
        result->sample_rate = sample_rate;

        ma_uint64 written_frame_count = 0;
        if (ma_decoder_get_length_in_pcm_frames(&decoder, &written_frame_count) == MA_SUCCESS)
        {
            result->written_frame_count = written_frame_count;
        }
        return result;
    }

    uint32_t AudioDecoder::GetChannelCount() const noexcept
    {
        return this->channel_count;
    }

    uint32_t AudioDecoder::GetSampleRate() const noexcept
    {
        return this->sample_rate;
    }

    uint64_t AudioDecoder::GetWrittenFrameCount() const noexcept
    {
        return this->written_frame_count;
    }

    uint64_t AudioDecoder::Read(std::span<float> interleaved) noexcept
    {
        if (this->implementation->vorbis)
        {
            return this->implementation->vorbis->Read(interleaved);
        }
        ma_uint64 frames_read = 0;
        // 終わりでは MA_AT_END が返る。読めた数だけを見る。
        static_cast<void>(ma_decoder_read_pcm_frames(&this->implementation->decoder, interleaved.data(),
                                                     interleaved.size() / this->channel_count, &frames_read));
        return frames_read;
    }

    bool AudioDecoder::Seek(uint64_t frame) noexcept
    {
        if (VorbisReader* vorbis = this->implementation->vorbis.get())
        {
            // 後ろへは、初めから読み直す。前へは、足りない分を読んで捨てる。
            if (frame < vorbis->GetPosition() && !vorbis->Rewind())
            {
                return false;
            }
            return SkipFrames(*this, frame - vorbis->GetPosition());
        }

        ma_decoder& decoder = this->implementation->decoder;
        if (this->format != AudioFileFormat::Flac || this->written_frame_count != 0)
        {
            return ma_decoder_seek_to_pcm_frame(&decoder, frame) == MA_SUCCESS;
        }

        // 長さの書いていない FLAC では、位置が長さ（0）に切り詰められる。先頭から読んで捨てて、正しい位置に移す。
        return ma_decoder_seek_to_pcm_frame(&decoder, 0) == MA_SUCCESS && SkipFrames(*this, frame);
    }
}
