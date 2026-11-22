#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Result.h"

namespace SDEngine::EditorLink
{
    enum class FrameError
    {
        ZeroLength,
        TooLarge,
        BomPresent,
    };

    // 本文のバイト数の上限。暫定値（案）で、超えたら接続を閉じる（N-21-01）。
    inline constexpr uint32_t MAX_FRAME_BODY_BYTES = 16 * 1024 * 1024;
    inline constexpr uint32_t FRAME_HEADER_BYTES = 4;

    class FrameWriter
    {
      public:
        // 長さ（uint32、リトルエンディアン）と本文（UTF-8、BOM なし）をつないだバイト列。
        // 空の本文と上限を超える本文は、呼び出し側のバグとして止める。
        [[nodiscard]] static std::vector<uint8_t> Encode(std::string_view json);
    };

    class FrameReader
    {
      public:
        // 届いた分だけ受け、そろったフレームの本文を順に返す。1 回の受信で全部届く前提にしない。
        // 一度エラーになったら、以後の Feed は同じエラーを返す（接続は閉じる）。
        [[nodiscard]] Result<std::vector<std::string>, FrameError> Feed(std::span<const uint8_t> bytes);

      private:
        std::vector<uint8_t> buffer;
        std::optional<FrameError> error;
    };
}
