#include "pch.h"
#include "Asset/YamlDocuments.h"

#include <charconv>

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view DOCUMENT_PREFIX = "--- !u!";
        constexpr std::string_view STRIPPED_SUFFIX = " stripped";

        template <typename T> std::optional<T> ParseInteger(std::string_view text)
        {
            T value{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }
    }

    std::optional<YamlDocumentHeader> ParseYamlDocumentHeader(std::string_view line)
    {
        if (!line.starts_with(DOCUMENT_PREFIX))
        {
            return std::nullopt;
        }
        line.remove_prefix(DOCUMENT_PREFIX.size());
        const auto separator = line.find(" &");
        if (separator == std::string_view::npos)
        {
            return std::nullopt;
        }
        const auto class_id = ParseInteger<int32_t>(line.substr(0, separator));
        std::string_view id_text = line.substr(separator + 2);
        const bool stripped = id_text.ends_with(STRIPPED_SUFFIX);
        if (stripped)
        {
            id_text.remove_suffix(STRIPPED_SUFFIX.size());
        }
        const auto file_id = ParseInteger<int64_t>(id_text);
        if (!class_id || !file_id)
        {
            return std::nullopt;
        }
        return YamlDocumentHeader{.class_id = *class_id, .file_id = *file_id, .stripped = stripped};
    }

    Result<std::vector<YamlDocument>, YamlDocumentError> SplitYamlDocuments(std::string_view text)
    {
        std::vector<YamlDocument> documents;
        uint32_t line_number = 0;
        while (!text.empty())
        {
            const auto end = text.find('\n');
            std::string_view line = text.substr(0, end);
            text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
            ++line_number;
            if (line.ends_with('\r'))
            {
                line.remove_suffix(1);
            }

            if (line.starts_with("---"))
            {
                const auto header = ParseYamlDocumentHeader(line);
                if (!header)
                {
                    return std::unexpected(
                        YamlDocumentError{.message = "ドキュメントの区切りの形が違う（--- !u!<クラス ID> &<fileID>）",
                                          .line = line_number});
                }
                documents.push_back(YamlDocument{.line = line_number, .header = *header, .body = {}});
            }
            else if (!documents.empty())
            {
                documents.back().body += line;
                documents.back().body += '\n';
            }
            else if (!line.empty() && !line.starts_with('%') && !line.starts_with('#'))
            {
                return std::unexpected(
                    YamlDocumentError{.message = "最初のドキュメントの前に、読めない行がある", .line = line_number});
            }
        }
        return documents;
    }
}
