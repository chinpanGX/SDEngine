#include "pch.h"
#include "Asset/SettingsYaml.h"

namespace SDEngine::Asset
{
    c4::csubstr ToSubstr(std::string_view text)
    {
        return c4::csubstr(text.data(), text.size());
    }

    std::string ExtractBody(std::string_view text)
    {
        std::string body;
        bool found_document = false;
        while (!text.empty())
        {
            const auto end = text.find('\n');
            std::string_view line = text.substr(0, end);
            text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
            if (line.starts_with("---"))
            {
                if (found_document)
                {
                    break;
                }
                found_document = true;
                continue;
            }
            if (found_document)
            {
                body += line;
                body += '\n';
            }
        }
        return body;
    }

    std::string_view GetText(c4::yml::ConstNodeRef map, std::string_view key)
    {
        if (!map.has_child(ToSubstr(key)))
        {
            return {};
        }
        const c4::yml::ConstNodeRef child = map[ToSubstr(key)];
        if (!child.has_val() || child.val_is_null())
        {
            return {};
        }
        return std::string_view(child.val().data(), child.val().size());
    }
}
