#pragma once

#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "Core/Result.h"

namespace SDEngine
{
    // 同じフォルダの一時ファイルに書き切ってから、path を置き換える。
    // 失敗したとき、path の前の中身は残る。一時ファイルは消す。フォルダは作らない。
    [[nodiscard]] Result<void> WriteFileAtomically(const std::filesystem::path& path, std::string_view bytes);

    // path の前の中身を backup_path に移してから、新しい中身に替える。path が無ければ、移さない。
    // 途中で電源が切れると、path が無く backup_path だけがある形が残る。読む側は両方を見る。
    // 置き換えに失敗したときは、backup_path を path に戻す。
    [[nodiscard]] Result<void> WriteFileAtomically(const std::filesystem::path& path, std::string_view bytes,
                                                   const std::filesystem::path& backup_path);

    // ほかのプロセスの読み書きと削除を許して開き、全部を読む。無いファイルは、空の optional を返す。
    // max_size を超えるファイルは、中身を読まずに ERROR_FILE_TOO_LARGE の HRESULT を返す。
    [[nodiscard]] Result<std::optional<std::string>> ReadWholeFile(
        const std::filesystem::path& path, uint64_t max_size = std::numeric_limits<uint64_t>::max());
}
