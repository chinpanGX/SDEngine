#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Result.h"

// 1 つのファイルに複数のドキュメントを持つ、Unity の形の YAML（.scene、.prefab、.controller）の分け方。
namespace SDEngine::Asset
{
    struct YamlDocumentHeader
    {
        int32_t class_id = 0;
        int64_t file_id = 0;
        bool stripped = false;
    };

    struct YamlDocument
    {
        // 区切りの行の番号（1 から）。
        uint32_t line = 0;
        YamlDocumentHeader header;
        // 区切りの次の行から。行の終わりは LF。YAML として読めるかは見ない。
        std::string body;
    };

    struct YamlDocumentError
    {
        std::string message;
        uint32_t line = 0;
    };

    // `--- !u!<クラス ID> &<fileID>` と、その後ろに ` stripped` が付いた形だけを受ける。
    [[nodiscard]] std::optional<YamlDocumentHeader> ParseYamlDocumentHeader(std::string_view line);

    // 区切りの形が違うときと、最初のドキュメントの前に読めない行があるときは YamlDocumentError。
    [[nodiscard]] Result<std::vector<YamlDocument>, YamlDocumentError> SplitYamlDocuments(std::string_view text);
}
