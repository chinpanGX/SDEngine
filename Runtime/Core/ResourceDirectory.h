#pragma once

#include <filesystem>

namespace SDEngine
{
    // 同梱したデータ（Film Grain のノイズなど。Runtime/Resources/）の置き場所。開発中は元の
    // Runtime/Resources/（ビルドで渡したパスがあれば）、無ければ exe の隣の Resources/。
    // 取得に失敗したときは空のパスを返す（呼び出し側は、無いものとして扱う）。
    [[nodiscard]] std::filesystem::path GetResourceDirectory();
}
