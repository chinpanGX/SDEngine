#pragma once

namespace SDEngine::RenderHardwareInterface
{
    // ライブラリの名前を返す。リンクと依存の向きを確かめるためだけの関数で、機能が入ったら消す。
    [[nodiscard]] const char* LibraryName() noexcept;
}
