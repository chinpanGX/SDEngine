#pragma once

#include <expected>

#include <windows.h>

namespace SDEngine
{
    // 失敗しうる処理の戻り値（D-ENG-20、D-ENG-33）。
    // 失敗の理由は既定で HRESULT にし、DX12 の失敗をそのまま返せるようにする。
    // 失敗は return std::unexpected(hr); で返す。
    // std::expected は [[nodiscard]] なので、確認し忘れは C4834 の警告になる。
    template <typename T, typename E = HRESULT> using Result = std::expected<T, E>;
}
