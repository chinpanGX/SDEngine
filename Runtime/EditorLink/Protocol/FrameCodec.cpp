#include "pch.h"
#include "EditorLink/Protocol/FrameCodec.h"

#include "Core/Assert.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        constexpr std::array<uint8_t, 3> UTF8_BOM = {0xEF, 0xBB, 0xBF};

        uint32_t ReadLength(std::span<const uint8_t> header)
        {
            // リトルエンディアンで読む（この環境は ARM64 だが、バイト順をコードで決めて環境に依らないようにする）。
            return static_cast<uint32_t>(header[0]) | (static_cast<uint32_t>(header[1]) << 8) |
                   (static_cast<uint32_t>(header[2]) << 16) | (static_cast<uint32_t>(header[3]) << 24);
        }
    }

    std::vector<uint8_t> FrameWriter::Encode(std::string_view json)
    {
        Check(!json.empty() && json.size() <= MAX_FRAME_BODY_BYTES, "フレームの本文の大きさが 1 バイト以上、上限以下でない");
        const uint32_t length = static_cast<uint32_t>(json.size());
        std::vector<uint8_t> bytes;
        bytes.reserve(FRAME_HEADER_BYTES + json.size());
        bytes.push_back(static_cast<uint8_t>(length & 0xFF));
        bytes.push_back(static_cast<uint8_t>((length >> 8) & 0xFF));
        bytes.push_back(static_cast<uint8_t>((length >> 16) & 0xFF));
        bytes.push_back(static_cast<uint8_t>((length >> 24) & 0xFF));
        bytes.insert(bytes.end(), json.begin(), json.end());
        return bytes;
    }

    Result<std::vector<std::string>, FrameError> FrameReader::Feed(std::span<const uint8_t> bytes)
    {
        if (this->error)
        {
            return std::unexpected(*this->error);
        }
        this->buffer.insert(this->buffer.end(), bytes.begin(), bytes.end());

        std::vector<std::string> frames;
        uint64_t consumed = 0;
        while (this->buffer.size() - consumed >= FRAME_HEADER_BYTES)
        {
            const std::span<const uint8_t> remaining = std::span<const uint8_t>(this->buffer).subspan(consumed);
            const uint32_t length = ReadLength(remaining);
            if (length == 0)
            {
                this->error = FrameError::ZeroLength;
                return std::unexpected(FrameError::ZeroLength);
            }
            if (length > MAX_FRAME_BODY_BYTES)
            {
                this->error = FrameError::TooLarge;
                return std::unexpected(FrameError::TooLarge);
            }
            if (remaining.size() < FRAME_HEADER_BYTES + static_cast<uint64_t>(length))
            {
                break;
            }
            const std::span<const uint8_t> body = remaining.subspan(FRAME_HEADER_BYTES, length);
            if (body.size() >= UTF8_BOM.size() && std::ranges::equal(body.first(UTF8_BOM.size()), UTF8_BOM))
            {
                this->error = FrameError::BomPresent;
                return std::unexpected(FrameError::BomPresent);
            }
            frames.emplace_back(body.begin(), body.end());
            consumed += FRAME_HEADER_BYTES + static_cast<uint64_t>(length);
        }
        this->buffer.erase(this->buffer.begin(), this->buffer.begin() + static_cast<std::ptrdiff_t>(consumed));
        return frames;
    }
}
