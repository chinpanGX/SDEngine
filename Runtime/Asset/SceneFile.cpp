#include "pch.h"
#include "Asset/SceneFile.h"

#include <charconv>

#include <ryml_std.hpp>

#include "Asset/ComponentYaml.h"
#include "Asset/PrefabExpander.h"
#include "Core/Hash64.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view FILE_HEADER = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";
        constexpr std::string_view DOCUMENT_PREFIX = "--- !u!";
        constexpr std::string_view STRIPPED_SUFFIX = " stripped";
        // m_Script が指す先の fileID（Unity の MonoScript と同じ値）。
        constexpr int64_t SCRIPT_FILE_ID = 11500000;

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

        std::string_view ToView(c4::csubstr text)
        {
            return std::string_view(text.data(), text.size());
        }

        std::unexpected<SceneFileError> Fail(uint32_t line, std::string message)
        {
            return std::unexpected(SceneFileError{.line = line, .message = std::move(message)});
        }

        struct DocumentHeader
        {
            int32_t class_id = 0;
            int64_t file_id = 0;
            bool stripped = false;
        };

        // `--- !u!<クラス ID> &<fileID>` と、その後ろに ` stripped` が付いた形だけを受ける。
        std::optional<DocumentHeader> ParseHeader(std::string_view line)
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
            return DocumentHeader{.class_id = *class_id, .file_id = *file_id, .stripped = stripped};
        }

        // `{fileID: <整数>}` の形。
        std::optional<int64_t> ReadFileId(c4::yml::ConstNodeRef node)
        {
            if (!node.is_map() || !node.has_child("fileID") || !node["fileID"].has_val())
            {
                return std::nullopt;
            }
            return ParseInteger<int64_t>(ToView(node["fileID"].val()));
        }

        // 並びの要素ごとに `{fileID: <整数>}`（key_name が空でなければ `{<key_name>: {fileID: <整数>}}`）。
        std::optional<std::vector<int64_t>> ReadFileIdList(c4::yml::ConstNodeRef node, std::string_view key_name)
        {
            if (!node.is_seq())
            {
                return std::nullopt;
            }
            std::vector<int64_t> ids;
            for (const ryml::ConstNodeRef item : node.children())
            {
                std::optional<int64_t> id;
                if (key_name.empty())
                {
                    id = ReadFileId(item);
                }
                else if (item.is_map() && item.has_child(c4::csubstr(key_name.data(), key_name.size())))
                {
                    id = ReadFileId(item[c4::csubstr(key_name.data(), key_name.size())]);
                }
                if (!id)
                {
                    return std::nullopt;
                }
                ids.push_back(*id);
            }
            return ids;
        }

        // フィールド 1 つ分の YAML（鍵から行の終わりまで）。rapidyaml は、ブロックの並びを鍵より 2 つ下げて書く。
        // Unity と同じく鍵と同じ位置に "- " を置くため、要素が 1 行（値か flow）の並びは自分で書く。
        std::string EmitField(const ryml::ConstNodeRef item)
        {
            bool simple = item.is_seq() && item.num_children() > 0 && !item.is_flow();
            if (simple)
            {
                for (const ryml::ConstNodeRef child : item.children())
                {
                    if (!child.has_val() && !child.is_flow())
                    {
                        simple = false;
                        break;
                    }
                }
            }
            if (!simple)
            {
                return ryml::emitrs_yaml<std::string>(item);
            }
            std::string text(ToView(item.key()));
            text += ":\n";
            for (const ryml::ConstNodeRef child : item.children())
            {
                std::string element = ryml::emitrs_yaml<std::string>(child);
                while (element.ends_with('\n'))
                {
                    element.pop_back();
                }
                text += "- ";
                text += element;
                text += '\n';
            }
            return text;
        }

        Result<SceneDocumentData, SceneFileError> ParseDocument(uint32_t line, const DocumentHeader& header,
                                                                std::string_view body)
        {
            SceneDocumentData document;
            document.line = line;
            document.class_id = header.class_id;
            document.file_id = header.file_id;
            document.stripped = header.stripped;

            const ryml::Tree tree = ryml::parse_in_arena(c4::csubstr(body.data(), body.size()));
            const ryml::ConstNodeRef root = tree.rootref();
            if (!root.is_map() || root.num_children() != 1 || !root.first_child().is_map())
            {
                return Fail(line, "ドキュメントは、最上位の鍵が 1 つの辞書でなければならない");
            }
            const ryml::ConstNodeRef top = root.first_child();
            document.top_key = std::string(ToView(top.key()));

            bool has_version = false;
            for (const ryml::ConstNodeRef item : top.children())
            {
                const std::string_view key = ToView(item.key());
                if (key == "serializedVersion")
                {
                    const auto version = item.has_val() ? ParseInteger<int32_t>(ToView(item.val())) : std::nullopt;
                    if (!version)
                    {
                        return Fail(line, "serializedVersion が整数でない");
                    }
                    document.serialized_version = *version;
                    has_version = true;
                }
                else if (key == "m_GameObject")
                {
                    document.game_object = ReadFileId(item);
                    if (!document.game_object)
                    {
                        return Fail(line, "m_GameObject が {fileID: ...} の形でない");
                    }
                }
                else if (key == "m_EntityGuid")
                {
                    if (!item.has_val())
                    {
                        return Fail(line, "m_EntityGuid が文字列でない");
                    }
                    document.entity_guid = std::string(ToView(item.val()));
                }
                else if (key == "m_TypeName")
                {
                    if (!item.has_val())
                    {
                        return Fail(line, "m_TypeName が文字列でない");
                    }
                    document.type_name = std::string(ToView(item.val()));
                }
                else if (key == "m_Script")
                {
                    if (!item.is_map() || !item.has_child("guid") || !item["guid"].has_val())
                    {
                        return Fail(line, "m_Script が {fileID: ..., guid: ..., type: ...} の形でない");
                    }
                    document.script_guid = std::string(ToView(item["guid"].val()));
                }
                else if (key == "m_StaticEditorFlags")
                {
                    const auto flags = item.has_val() ? ParseInteger<int64_t>(ToView(item.val())) : std::nullopt;
                    if (!flags)
                    {
                        return Fail(line, "m_StaticEditorFlags が整数でない");
                    }
                    document.static_editor_flags = *flags;
                }
                else if (key == "m_Component")
                {
                    document.components = ReadFileIdList(item, "component");
                    if (!document.components)
                    {
                        return Fail(line, "m_Component が - component: {fileID: ...} の並びでない");
                    }
                }
                else if (key == "m_Children")
                {
                    document.children = ReadFileIdList(item, "");
                    if (!document.children)
                    {
                        return Fail(line, "m_Children が - {fileID: ...} の並びでない");
                    }
                }
                else if (key == "m_Father")
                {
                    document.father = ReadFileId(item);
                    if (!document.father)
                    {
                        return Fail(line, "m_Father が {fileID: ...} の形でない");
                    }
                }
                else
                {
                    document.fields_yaml += EmitField(item);
                }
            }
            if (!has_version && !document.stripped)
            {
                return Fail(line, "serializedVersion が無い");
            }
            return document;
        }

        struct PendingDocument
        {
            uint32_t line = 0;
            DocumentHeader header;
            std::string body;
        };

        Result<void, SceneFileError> Flush(std::optional<PendingDocument>& pending, SceneFileData& data)
        {
            if (!pending)
            {
                return {};
            }
            // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える。
            try
            {
                auto document = ParseDocument(pending->line, pending->header, pending->body);
                if (!document)
                {
                    return std::unexpected(document.error());
                }
                data.documents.push_back(std::move(*document));
            }
            catch (const c4::yml::ExceptionBasic&)
            {
                return Fail(pending->line, "ドキュメントが YAML として読めない");
            }
            pending.reset();
            return {};
        }

        void AppendChildren(std::string& text, const std::vector<int64_t>& ids)
        {
            if (ids.empty())
            {
                text += "  m_Children: []\n";
                return;
            }
            text += "  m_Children:\n";
            for (const int64_t id : ids)
            {
                text += std::format("  - {{fileID: {}}}\n", id);
            }
        }
    }

    Result<SceneFileData, SceneFileError> ParseSceneYaml(std::string_view text)
    {
        SceneFileData data;
        std::optional<PendingDocument> pending;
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
                if (const auto flushed = Flush(pending, data); !flushed)
                {
                    return std::unexpected(flushed.error());
                }
                const auto header = ParseHeader(line);
                if (!header)
                {
                    return Fail(line_number, "ドキュメントの区切りの形が違う（--- !u!<クラス ID> &<fileID>）");
                }
                pending = PendingDocument{.line = line_number, .header = *header, .body = {}};
            }
            else if (!pending)
            {
                if (!line.empty() && !line.starts_with('%') && !line.starts_with('#'))
                {
                    return Fail(line_number, "最初のドキュメントの前に、読めない行がある");
                }
            }
            else
            {
                pending->body += line;
                pending->body += '\n';
            }
        }
        if (const auto flushed = Flush(pending, data); !flushed)
        {
            return std::unexpected(flushed.error());
        }
        return data;
    }

    void ResolveScriptTypes(SceneFileData& data, const ScriptTypeSource& scripts)
    {
        if (!scripts)
        {
            return;
        }
        for (SceneDocumentData& document : data.documents)
        {
            if (document.script_guid && !document.type_name)
            {
                document.type_name = scripts(*document.script_guid);
            }
        }
    }

    Result<SceneFileData, SceneFileError> ParseSceneYaml(std::string_view text, const PrefabTextSource& source,
                                                         const ScriptTypeSource& scripts)
    {
        auto data = ParseSceneYaml(text);
        if (data)
        {
            // 展開は、コンポーネントの fileID を型名から作るので、先に型名を引く。
            ResolveScriptTypes(*data, scripts);
            if (const auto expanded = ExpandPrefabs(*data, source, scripts); !expanded)
            {
                return std::unexpected(expanded.error());
            }
        }
        return data;
    }

    int64_t EntityFileId(const Guid& guid) noexcept
    {
        uint64_t value = 0;
        for (const uint8_t byte : guid.GetBytes().subspan(8))
        {
            value = (value << 8) | byte;
        }
        return static_cast<int64_t>(value);
    }

    int64_t ComponentFileId(const Guid& guid, std::string_view type_name)
    {
        std::vector<std::byte> bytes;
        bytes.reserve(Guid::BYTE_COUNT + type_name.size());
        for (const uint8_t byte : guid.GetBytes())
        {
            bytes.push_back(static_cast<std::byte>(byte));
        }
        for (const char character : type_name)
        {
            bytes.push_back(static_cast<std::byte>(character));
        }
        return static_cast<int64_t>(Hash64(bytes));
    }

    std::string EmitSceneYaml(const SceneFileData& data)
    {
        std::string text(FILE_HEADER);
        for (const SceneDocumentData& document : data.documents)
        {
            text += std::format("--- !u!{} &{}{}\n{}:\n", document.class_id, document.file_id,
                                document.stripped ? STRIPPED_SUFFIX : std::string_view(), document.top_key);
            if (!document.stripped)
            {
                text += std::format("  serializedVersion: {}\n", document.serialized_version);
            }
            if (document.entity_guid)
            {
                text += std::format("  m_EntityGuid: {}\n", *document.entity_guid);
            }
            if (document.game_object)
            {
                text += std::format("  m_GameObject: {{fileID: {}}}\n", *document.game_object);
            }
            if (document.script_guid)
            {
                text += std::format("  m_Script: {{fileID: {}, guid: {}, type: 3}}\n", SCRIPT_FILE_ID,
                                    *document.script_guid);
            }
            else if (document.type_name)
            {
                text += std::format("  m_TypeName: {}\n", QuoteYamlString(*document.type_name));
            }

            std::string_view fields = document.fields_yaml;
            while (!fields.empty())
            {
                const auto end = fields.find('\n');
                text += "  ";
                text += fields.substr(0, end);
                text += '\n';
                fields = end == std::string_view::npos ? std::string_view() : fields.substr(end + 1);
            }

            if (document.static_editor_flags)
            {
                text += std::format("  m_StaticEditorFlags: {}\n", *document.static_editor_flags);
            }
            if (document.components)
            {
                text += "  m_Component:\n";
                for (const int64_t id : *document.components)
                {
                    text += std::format("  - component: {{fileID: {}}}\n", id);
                }
            }
            if (document.children)
            {
                AppendChildren(text, *document.children);
            }
            if (document.father)
            {
                text += std::format("  m_Father: {{fileID: {}}}\n", *document.father);
            }
        }
        return text;
    }
}
