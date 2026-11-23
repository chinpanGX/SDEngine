#pragma once

#include <string>
#include <string_view>

namespace SDEngine::Tests
{
    // Tests/Data/ の下のファイルのパス（UTF-8）。SDENGINE_TESTS_DIR の上に作る（D-ENG-57）。
    [[nodiscard]] std::string TestDataPath(std::string_view relative);

    // リポジトリの直下の Assets/ の下のファイルのパス（UTF-8。同梱の資材。43_資材 §3.1）。
    [[nodiscard]] std::string AssetsPath(std::string_view relative);
}
