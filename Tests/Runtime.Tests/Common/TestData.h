#pragma once

#include <string>
#include <string_view>

namespace SDEngine::Tests
{
    // Tests/Data/ の下のファイルのパス（UTF-8）。SDENGINE_TESTS_DIR の上に作る（D-ENG-57）。
    [[nodiscard]] std::string TestDataPath(std::string_view relative);
}
