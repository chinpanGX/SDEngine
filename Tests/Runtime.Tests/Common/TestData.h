#pragma once

#include <string>
#include <string_view>

namespace SDEngine::Tests
{
    // Tests/Data/ の下のファイルのパス（UTF-8）。SDENGINE_TESTS_DIR の上に作る。
    [[nodiscard]] std::string TestDataPath(std::string_view relative);

    // デモの Samples/Demo/Assets/ の下のファイルのパス（UTF-8。同梱の資材）。
    [[nodiscard]] std::string AssetsPath(std::string_view relative);
}
