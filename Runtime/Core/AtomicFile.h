#pragma once

#include <filesystem>
#include <string_view>

#include "Core/Result.h"

namespace SDEngine
{
    // 同じフォルダの一時ファイルに書き切ってから、path を置き換える。
    // 失敗したとき、path の前の中身は残る。一時ファイルは消す。フォルダは作らない。
    [[nodiscard]] Result<void> WriteFileAtomically(const std::filesystem::path& path, std::string_view bytes);
}
