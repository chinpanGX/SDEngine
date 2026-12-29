#pragma once

namespace SDEngine::Asset
{
    class FontLibrary;
}

namespace SDEngine::Scene
{
    // Input Field が字を並べるときに、フォントを引く入口。Scene は FontLibrary を持てないため、
    // 実体は呼び出し側（Runtime.exe、テスト）が作ってここに置く。Scene のメンバにしないのは、
    // シーンを入れ替えても残すため。触るのは、システムを動かすスレッド（メインスレッド）だけ。
    // nullptr なら、字を並べない。呼び出し側が所有し、外す前に nullptr を入れる。
    void SetUiFonts(Asset::FontLibrary* fonts) noexcept;
    [[nodiscard]] Asset::FontLibrary* GetUiFonts() noexcept;
}
