#include "pch.h"
#include "Audio/VorbisReader.h"

#include <climits>
#include <cstdio>
#include <cstring>

// ファイルを読む既定の関数を、使わない静的な変数として作らせない。
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>

namespace SDEngine::Audio
{
    namespace
    {
        struct MemorySource
        {
            std::span<const std::byte> bytes;
            size_t position = 0;
        };

        size_t ReadBytes(void* destination, size_t size, size_t count, void* user)
        {
            MemorySource& source = *static_cast<MemorySource*>(user);
            if (size == 0)
            {
                return 0;
            }
            const size_t items = std::min(count, (source.bytes.size() - source.position) / size);
            if (items != 0)
            {
                std::memcpy(destination, source.bytes.data() + source.position, items * size);
                source.position += items * size;
            }
            return items;
        }

        // 範囲の外なら、位置を変えずに失敗を返す。
        int SeekBytes(void* user, ogg_int64_t offset, int whence)
        {
            MemorySource& source = *static_cast<MemorySource*>(user);
            const ogg_int64_t size = static_cast<ogg_int64_t>(source.bytes.size());
            ogg_int64_t base = 0;
            switch (whence)
            {
            case SEEK_SET:
                break;
            case SEEK_CUR:
                base = static_cast<ogg_int64_t>(source.position);
                break;
            case SEEK_END:
                base = size;
                break;
            default:
                return -1;
            }
            // 先に範囲を確かめる。足し算があふれないようにするため。
            if (offset < -base || offset > size - base)
            {
                return -1;
            }
            source.position = static_cast<size_t>(base + offset);
            return 0;
        }

        long TellBytes(void* user)
        {
            return static_cast<long>(static_cast<const MemorySource*>(user)->position);
        }
    }

    struct VorbisReader::Implementation
    {
        MemorySource source;
        // 中に自分を指すポインタを持つ。開いたあとは動かさない。
        OggVorbis_File file{};
        bool is_open = false;
        uint32_t channel_count = 0;
        uint32_t sample_rate = 0;
        uint64_t frame_count = 0;
        uint64_t position = 0;

        ~Implementation()
        {
            this->Close();
        }

        [[nodiscard]] bool OpenFile() noexcept
        {
            this->source.position = 0;
            this->file = OggVorbis_File{};
            const ov_callbacks callbacks{ReadBytes, SeekBytes, nullptr, TellBytes};
            // 失敗したときの後始末は、ライブラリの中で済んでいる。
            this->is_open = ov_open_callbacks(&this->source, &this->file, nullptr, 0, callbacks) == 0;
            return this->is_open;
        }

        void Close() noexcept
        {
            if (this->is_open)
            {
                ov_clear(&this->file);
                this->is_open = false;
            }
        }
    };

    VorbisReader::VorbisReader() noexcept = default;
    VorbisReader::~VorbisReader() = default;

    Result<std::unique_ptr<VorbisReader>, AudioClipError> VorbisReader::Open(std::span<const std::byte> bytes)
    {
        // 位置を返す関数の戻り値は long で、Windows では 32 ビット。
        if (bytes.size() > static_cast<size_t>(INT32_MAX))
        {
            return std::unexpected(AudioClipError::InvalidFormat);
        }
        std::unique_ptr<VorbisReader> result(new VorbisReader());
        result->implementation = std::make_unique<Implementation>();
        Implementation& implementation = *result->implementation;
        implementation.source.bytes = bytes;
        if (!implementation.OpenFile() || ov_streams(&implementation.file) != 1)
        {
            return std::unexpected(AudioClipError::InvalidFormat);
        }
        const vorbis_info* info = ov_info(&implementation.file, -1);
        const ogg_int64_t frame_count = ov_pcm_total(&implementation.file, -1);
        if (info == nullptr || info->channels <= 0 || info->rate <= 0 || frame_count < 0)
        {
            return std::unexpected(AudioClipError::InvalidFormat);
        }
        implementation.channel_count = static_cast<uint32_t>(info->channels);
        implementation.sample_rate = static_cast<uint32_t>(info->rate);
        implementation.frame_count = static_cast<uint64_t>(frame_count);
        return result;
    }

    uint32_t VorbisReader::GetChannelCount() const noexcept
    {
        return this->implementation->channel_count;
    }

    uint32_t VorbisReader::GetSampleRate() const noexcept
    {
        return this->implementation->sample_rate;
    }

    uint64_t VorbisReader::GetFrameCount() const noexcept
    {
        return this->implementation->frame_count;
    }

    uint64_t VorbisReader::GetPosition() const noexcept
    {
        return this->implementation->position;
    }

    uint64_t VorbisReader::Read(std::span<float> interleaved) noexcept
    {
        Implementation& state = *this->implementation;
        if (!state.is_open)
        {
            return 0;
        }
        const uint64_t wanted = interleaved.size() / state.channel_count;
        uint64_t done = 0;
        while (done < wanted)
        {
            float** channels = nullptr;
            int section = 0;
            const int request = static_cast<int>(std::min<uint64_t>(wanted - done, INT_MAX));
            // 0 は終わり、負の値は読めなかった印。どちらも、そこで止める。
            const long frames = ov_read_float(&state.file, &channels, request, &section);
            if (frames <= 0)
            {
                break;
            }
            // チャンネルごとに分かれた配列で返る。交互に並べ直す。
            for (uint32_t channel = 0; channel < state.channel_count; ++channel)
            {
                for (long frame = 0; frame < frames; ++frame)
                {
                    interleaved[(done + static_cast<uint64_t>(frame)) * state.channel_count + channel] =
                        channels[channel][frame];
                }
            }
            done += static_cast<uint64_t>(frames);
        }
        state.position += done;
        return done;
    }

    bool VorbisReader::Rewind() noexcept
    {
        // ライブラリの「位置を移す」関数には、解放したメモリを使う不具合がある。閉じて、開き直す。
        Implementation& state = *this->implementation;
        state.Close();
        if (!state.OpenFile())
        {
            return false;
        }
        state.position = 0;
        return true;
    }
}
