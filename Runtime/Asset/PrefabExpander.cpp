#include "pch.h"
#include "Asset/PrefabExpander.h"

#include <charconv>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include <ryml_std.hpp>

#include "Asset/AssetRegistry.h"
#include "Asset/ComponentYaml.h"
#include "Core/Hash64.h"
#include "Core/Log.h"
#include "Core/Reflection/ClassId.h"
#include "Core/Reflection/FieldName.h"
#include "Core/Reflection/TypeRegistry.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr int32_t GAME_OBJECT_CLASS = static_cast<int32_t>(ClassId::GameObject);
        constexpr int32_t TRANSFORM_CLASS = static_cast<int32_t>(ClassId::Transform);
        constexpr int32_t PREFAB_INSTANCE_CLASS = 1001;
        constexpr std::string_view ENTITY_INFO_TYPE = "EntityInfo";
        constexpr std::string_view TRANSFORM_TYPE = "Transform";
        constexpr std::string_view MISSING_PREFAB_NAME = "Missing Prefab";
        constexpr std::string_view REFERENCE_OPEN = "{fileID: ";
        constexpr int64_t STATIC_EVERYTHING = 4294967295;

        // fileID から fileID への付け替えの表。
        using IdMap = std::unordered_map<int64_t, int64_t>;

        struct Modification
        {
            int64_t target = 0;
            std::string path;
            std::string value;
            int64_t reference_id = 0;
            std::string reference_guid;
            std::string reference_type;
        };

        struct AddedObject
        {
            int64_t target = 0;
            int64_t index = -1;
            int64_t object = 0;
        };

        // PrefabInstance のドキュメントから読んだ中身。fileID は、元の Prefab のファイルの中のもの。
        struct InstanceData
        {
            std::string guid;
            int64_t transform_parent = 0;
            std::vector<Modification> modifications;
            std::vector<int64_t> removed;
            std::vector<AddedObject> added_objects;
        };

        // インスタンス 1 つを展開した結果。
        struct Expansion
        {
            std::vector<SceneDocumentData> documents;
            // Prefab の中の fileID から、展開したドキュメントの fileID。
            IdMap ids;
            // 元が無いときの、代わりの GameObject と Transform の fileID。
            bool missing = false;
            int64_t game_object = 0;
            int64_t transform = 0;
        };

        // 読み込み 1 回のあいだの状態。chain は今たどっている Prefab の GUID（輪を見つける）。
        struct Context
        {
            const PrefabTextSource& source;
            const ScriptTypeSource& scripts;
            std::vector<std::string> chain;
            std::unordered_map<std::string, std::optional<SceneFileData>> cache;
        };

        Result<void, SceneFileError> ExpandDocuments(SceneFileData& data, Context& context);

        std::unexpected<SceneFileError> Fail(uint32_t line, std::string message)
        {
            return std::unexpected(SceneFileError{.line = line, .message = std::move(message)});
        }

        std::string_view ToView(c4::csubstr text)
        {
            return std::string_view(text.data(), text.size());
        }

        c4::csubstr ToSubstr(std::string_view text)
        {
            return c4::csubstr(text.data(), text.size());
        }

        std::optional<int64_t> ParseId(std::string_view text)
        {
            int64_t value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        // 辞書の子の値。子が無いか、値でなければ空。
        std::string_view ValueOf(ryml::ConstNodeRef node, std::string_view key)
        {
            const c4::csubstr name = ToSubstr(key);
            if (!node.is_map() || !node.has_child(name) || !node[name].has_val())
            {
                return {};
            }
            return ToView(node[name].val());
        }

        // 辞書の子 `<key>: {fileID: <整数>, ...}` の整数。
        std::optional<int64_t> FileIdOf(ryml::ConstNodeRef node, std::string_view key)
        {
            const c4::csubstr name = ToSubstr(key);
            if (!node.is_map() || !node.has_child(name))
            {
                return std::nullopt;
            }
            return ParseId(ValueOf(node[name], "fileID"));
        }

        template <typename Visit> void ForEachItem(ryml::ConstNodeRef node, std::string_view key, Visit&& visit)
        {
            const c4::csubstr name = ToSubstr(key);
            if (!node.is_map() || !node.has_child(name) || !node[name].is_seq())
            {
                return;
            }
            for (const ryml::ConstNodeRef item : node[name].children())
            {
                visit(item);
            }
        }

        Result<InstanceData, SceneFileError> ReadInstance(const SceneDocumentData& document)
        {
            const ryml::Tree tree = ryml::parse_in_arena(ToSubstr(document.fields_yaml));
            const ryml::ConstNodeRef root = tree.rootref();
            InstanceData instance;
            if (root.is_map() && root.has_child("m_SourcePrefab"))
            {
                instance.guid = ValueOf(root["m_SourcePrefab"], "guid");
            }
            if (instance.guid.empty())
            {
                return Fail(document.line, "PrefabInstance の m_SourcePrefab に guid が無い");
            }
            if (!root.has_child("m_Modification"))
            {
                return instance;
            }
            const ryml::ConstNodeRef modification = root["m_Modification"];
            instance.transform_parent = FileIdOf(modification, "m_TransformParent").value_or(0);
            ForEachItem(modification, "m_Modifications", [&instance](ryml::ConstNodeRef item) {
                Modification entry;
                entry.target = FileIdOf(item, "target").value_or(0);
                entry.path = ValueOf(item, "propertyPath");
                entry.value = ValueOf(item, "value");
                if (item.is_map() && item.has_child("objectReference"))
                {
                    const ryml::ConstNodeRef reference = item["objectReference"];
                    entry.reference_id = ParseId(ValueOf(reference, "fileID")).value_or(0);
                    entry.reference_guid = ValueOf(reference, "guid");
                    entry.reference_type = ValueOf(reference, "type");
                }
                instance.modifications.push_back(std::move(entry));
            });
            for (const std::string_view key :
                 {std::string_view("m_RemovedComponents"), std::string_view("m_RemovedGameObjects")})
            {
                ForEachItem(modification, key, [&instance](ryml::ConstNodeRef item) {
                    if (const auto file_id = ParseId(ValueOf(item, "fileID")))
                    {
                        instance.removed.push_back(*file_id);
                    }
                });
            }
            ForEachItem(modification, "m_AddedGameObjects", [&instance](ryml::ConstNodeRef item) {
                const auto target = FileIdOf(item, "targetCorrespondingSourceObject");
                const auto object = FileIdOf(item, "addedObject");
                if (target && object)
                {
                    instance.added_objects.push_back(AddedObject{
                        .target = *target,
                        .index = ParseId(ValueOf(item, "insertIndex")).value_or(-1),
                        .object = *object,
                    });
                }
            });
            return instance;
        }

        // `{fileID: N}`（guid の無い参照）の N が表にあれば、付け替える。
        void RemapReferences(std::string& yaml, const IdMap& ids)
        {
            for (size_t at = yaml.find(REFERENCE_OPEN); at != std::string::npos;
                 at = yaml.find(REFERENCE_OPEN, at + REFERENCE_OPEN.size()))
            {
                const size_t begin = at + REFERENCE_OPEN.size();
                const size_t end = yaml.find_first_not_of("-0123456789", begin);
                if (end == std::string::npos || yaml[end] != '}')
                {
                    continue;
                }
                const auto file_id = ParseId(std::string_view(yaml).substr(begin, end - begin));
                const auto found = file_id ? ids.find(*file_id) : ids.end();
                if (found != ids.end())
                {
                    yaml.replace(begin, end - begin, std::to_string(found->second));
                }
            }
        }

        void RemapId(std::optional<int64_t>& file_id, const IdMap& ids)
        {
            if (const auto found = file_id ? ids.find(*file_id) : ids.end(); found != ids.end())
            {
                file_id = found->second;
            }
        }

        // fields_yaml の中の、行の頭から始まるフィールド 1 つ。value から end が値（改行は含まない）。
        struct FieldSpan
        {
            size_t value = 0;
            size_t end = 0;
            bool single_line = false;
        };

        std::optional<FieldSpan> FindField(std::string_view yaml, std::string_view key)
        {
            for (size_t line = 0; line < yaml.size();)
            {
                const size_t newline = yaml.find('\n', line);
                const size_t end = newline == std::string_view::npos ? yaml.size() : newline;
                const size_t next = std::min(end + 1, yaml.size());
                const std::string_view text = yaml.substr(line, end - line);
                if (text.starts_with(key) && text.substr(key.size()).starts_with(':'))
                {
                    FieldSpan span;
                    span.value = std::min(line + key.size() + 1, end);
                    if (span.value < end && yaml[span.value] == ' ')
                    {
                        ++span.value;
                    }
                    span.end = end;
                    // 続きの行（字下げした中身か、並びの "- "）があれば、1 行のフィールドでない。
                    span.single_line = next >= yaml.size() || (yaml[next] != ' ' && yaml[next] != '-');
                    return span;
                }
                line = next;
            }
            return std::nullopt;
        }

        // flow の辞書（`{x: 1, y: 2}`）の要素 1 つの値を書き換える。
        bool SetFlowMember(std::string& flow, std::string_view member, std::string_view value)
        {
            if (value.empty() || value.find_first_of(",{}\n") != std::string_view::npos)
            {
                return false;
            }
            const std::string needle = std::string(member) + ": ";
            for (size_t at = flow.find(needle); at != std::string::npos; at = flow.find(needle, at + 1))
            {
                if (at == 0 || (flow[at - 1] != '{' && flow[at - 1] != ',' && flow[at - 1] != ' '))
                {
                    continue;
                }
                const size_t begin = at + needle.size();
                const size_t end = flow.find_first_of(",}", begin);
                if (end == std::string::npos)
                {
                    return false;
                }
                flow.replace(begin, end - begin, value);
                return true;
            }
            return false;
        }

        // 項目が、値の全体を 1 行の {...} で書く型（曲線、色の変化、構造体）なら、そのコンポーネントの型情報。
        // 型が引けないときと、ほかの型の項目は nullptr。文字列の `{` で始まる値を、辞書にしないために型を見る。
        const ComponentTypeInfo* FindWholeValueType(const SceneDocumentData& document, std::string_view key)
        {
            const auto info =
                TypeRegistry::Get().FindComponent(document.type_name ? *document.type_name : document.top_key);
            if (!info)
            {
                return nullptr;
            }
            for (const FieldInfo& field : info->get().fields)
            {
                if (ToYamlName(field.name) == key)
                {
                    const bool whole = field.type == FieldType::Curve || field.type == FieldType::Gradient ||
                                       field.type == FieldType::Struct;
                    return whole ? &info->get() : nullptr;
                }
            }
            return nullptr;
        }

        // 上書き 1 つを、展開したドキュメントに当てる。当てる形は、値、ベクトルの 1 要素（`m_X.y`）、
        // アセットの参照、無参照。エンティティの参照と並びの要素は当てない。
        void ApplyModification(SceneDocumentData& document, const Modification& entry)
        {
            const size_t dot = entry.path.find('.');
            const std::string_view key = std::string_view(entry.path).substr(0, dot);
            const std::string_view member =
                dot == std::string::npos ? std::string_view() : std::string_view(entry.path).substr(dot + 1);
            if (key == "m_StaticEditorFlags")
            {
                const bool off =
                    entry.value.empty() || entry.value == "0" || entry.value == "false" || entry.value == "False";
                document.static_editor_flags = off ? 0 : STATIC_EVERYTHING;
                return;
            }

            std::string& yaml = document.fields_yaml;
            const std::optional<FieldSpan> field = FindField(yaml, key);
            if (const ComponentTypeInfo* info = FindWholeValueType(document, key))
            {
                // 曲線、色の変化、構造体は、値の全体の 1 行だけを当てる。中の 1 つだけの上書きは当てない。
                // 読めない値を入れると、シーンごと読めなくなるので、入れる前に読めるかを確かめる。
                const bool readable =
                    member.empty() && entry.value.find('\n') == std::string::npos &&
                    ReadComponentYaml(*info, std::format("{}: {}\n", key, entry.value), {}).has_value();
                if (!readable || (field && !field->single_line))
                {
                    return;
                }
                if (!field)
                {
                    yaml += std::format("{}: {}\n", key, entry.value);
                    return;
                }
                const bool needs_space = yaml[field->value - 1] == ':';
                yaml.replace(field->value, field->end - field->value, (needs_space ? " " : "") + entry.value);
                return;
            }
            if (!field)
            {
                if (member.empty() && !entry.value.empty())
                {
                    yaml += std::format("{}: {}\n", key, QuoteYamlString(entry.value));
                }
                return;
            }
            if (!field->single_line)
            {
                return;
            }
            const std::string_view current = std::string_view(yaml).substr(field->value, field->end - field->value);
            std::string replacement;
            if (!member.empty())
            {
                replacement = std::string(current);
                if (!SetFlowMember(replacement, member, entry.value))
                {
                    return;
                }
            }
            else if (current.starts_with(REFERENCE_OPEN))
            {
                if (!entry.reference_guid.empty())
                {
                    replacement =
                        std::format("{{fileID: {}, guid: {}, type: {}}}", entry.reference_id, entry.reference_guid,
                                    entry.reference_type.empty() ? std::string("3") : entry.reference_type);
                }
                else if (entry.reference_id == 0)
                {
                    replacement = "{fileID: 0}";
                }
                else
                {
                    return;
                }
            }
            else if (current.starts_with('{') || current.starts_with('['))
            {
                return;
            }
            else
            {
                replacement = QuoteYamlString(entry.value);
            }
            if (yaml[field->value - 1] == ':')
            {
                replacement.insert(0, " ");
            }
            yaml.replace(field->value, field->end - field->value, replacement);
        }

        int32_t VersionOf(std::string_view type_name)
        {
            const auto info = TypeRegistry::Get().FindComponent(type_name);
            return info ? static_cast<int32_t>(info->get().serialized_version) : 1;
        }

        // 元の Prefab が使えないインスタンスの代わり。名前が「Missing Prefab」の、Transform だけのエンティティ。
        Expansion MakeMissing(const SceneDocumentData& origin, const InstanceData& instance)
        {
            const Guid guid = PrefabEntityGuid(origin.file_id, 0);
            Expansion result;
            result.missing = true;
            result.game_object = EntityFileId(guid);
            result.transform = ComponentFileId(guid, TRANSFORM_TYPE);

            SceneDocumentData entity;
            entity.line = origin.line;
            entity.class_id = GAME_OBJECT_CLASS;
            entity.file_id = result.game_object;
            entity.top_key = "GameObject";
            entity.serialized_version = VersionOf(ENTITY_INFO_TYPE);
            entity.entity_guid = guid.ToString();
            entity.static_editor_flags = 0;
            entity.components = std::vector<int64_t>{result.transform};
            entity.fields_yaml = std::format("m_Name: {}\nm_IsActive: 1\nm_TagString: \"Untagged\"\nm_Layer: 0\n",
                                             QuoteYamlString(MISSING_PREFAB_NAME));

            SceneDocumentData transform;
            transform.line = origin.line;
            transform.class_id = TRANSFORM_CLASS;
            transform.file_id = result.transform;
            transform.top_key = std::string(TRANSFORM_TYPE);
            transform.serialized_version = VersionOf(TRANSFORM_TYPE);
            transform.game_object = result.game_object;
            transform.father = instance.transform_parent;
            transform.children.emplace();
            for (const AddedObject& added : instance.added_objects)
            {
                transform.children->push_back(added.object);
            }
            transform.fields_yaml = "m_LocalPosition: {x: 0, y: 0, z: 0}\nm_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                                    "m_LocalScale: {x: 1, y: 1, z: 1}\n";

            result.documents.push_back(std::move(entity));
            result.documents.push_back(std::move(transform));
            return result;
        }

        // Prefab の中身（中の PrefabInstance は展開済み）を複製し、fileID と GUID を付け替え、上書きを当てる。
        // 根が決まらない Prefab は std::nullopt。
        std::optional<Expansion> Instantiate(const SceneDocumentData& origin, const InstanceData& instance,
                                             const SceneFileData& prefab)
        {
            // 根は、親の無い最初の Transform。
            const SceneDocumentData* root = nullptr;
            std::unordered_map<int64_t, const SceneDocumentData*> transforms;
            for (const SceneDocumentData& document : prefab.documents)
            {
                if (document.class_id != TRANSFORM_CLASS || !document.game_object)
                {
                    continue;
                }
                transforms.emplace(document.file_id, &document);
                if (root == nullptr && document.father.value_or(0) == 0)
                {
                    root = &document;
                }
            }
            if (root == nullptr)
            {
                LogWarning(std::format("Prefab に根のエンティティが無い。Missing Prefab にする: {}", instance.guid));
                return std::nullopt;
            }

            // 消した GameObject は、子孫ごと出さない。根は消せない。
            std::unordered_set<int64_t> removed(instance.removed.begin(), instance.removed.end());
            removed.erase(*root->game_object);
            for (bool changed = true; changed;)
            {
                changed = false;
                for (const SceneDocumentData* transform : std::views::values(transforms))
                {
                    if (!removed.contains(*transform->game_object) || !transform->children)
                    {
                        continue;
                    }
                    for (const int64_t child : *transform->children)
                    {
                        const auto found = transforms.find(child);
                        if (found != transforms.end() && removed.insert(*found->second->game_object).second)
                        {
                            changed = true;
                        }
                    }
                }
            }

            // 新しい GUID と fileID。Transform と GameObject は消せない。
            Expansion result;
            std::unordered_map<int64_t, Guid> guids;
            for (const SceneDocumentData& document : prefab.documents)
            {
                if (document.class_id != GAME_OBJECT_CLASS || removed.contains(document.file_id))
                {
                    continue;
                }
                const Guid guid = PrefabEntityGuid(origin.file_id, document.file_id);
                guids.emplace(document.file_id, guid);
                result.ids[document.file_id] = EntityFileId(guid);
            }
            if (!guids.contains(*root->game_object))
            {
                LogWarning(std::format("Prefab に根のエンティティが無い。Missing Prefab にする: {}", instance.guid));
                return std::nullopt;
            }
            for (const SceneDocumentData& document : prefab.documents)
            {
                if (document.class_id == GAME_OBJECT_CLASS || !document.game_object)
                {
                    continue;
                }
                const auto owner = guids.find(*document.game_object);
                const bool dropped = document.class_id != TRANSFORM_CLASS && removed.contains(document.file_id);
                if (owner != guids.end() && !dropped)
                {
                    result.ids[document.file_id] =
                        ComponentFileId(owner->second, document.type_name.value_or(document.top_key));
                }
            }

            // フィールドの中の参照の付け替え。消したものを指す参照は、無参照にする。
            IdMap references = result.ids;
            for (const int64_t file_id : removed)
            {
                references.emplace(file_id, 0);
            }
            const auto map_id = [&result](int64_t file_id) {
                const auto found = result.ids.find(file_id);
                return found == result.ids.end() ? int64_t{0} : found->second;
            };
            const auto map_list = [&map_id](std::vector<int64_t>& list) {
                for (int64_t& file_id : list)
                {
                    file_id = map_id(file_id);
                }
                std::erase(list, int64_t{0});
            };

            // 展開した fileID から、result.documents の位置。
            std::unordered_map<int64_t, size_t> indices;
            for (const SceneDocumentData& document : prefab.documents)
            {
                const auto id = result.ids.find(document.file_id);
                if (id == result.ids.end())
                {
                    continue;
                }
                SceneDocumentData copy = document;
                copy.line = origin.line;
                copy.file_id = id->second;
                if (const auto guid = guids.find(document.file_id); guid != guids.end())
                {
                    copy.entity_guid = guid->second.ToString();
                }
                if (copy.game_object)
                {
                    copy.game_object = map_id(*copy.game_object);
                }
                if (copy.components)
                {
                    map_list(*copy.components);
                }
                if (copy.children)
                {
                    map_list(*copy.children);
                }
                if (&document == root)
                {
                    copy.father = instance.transform_parent;
                }
                else if (copy.father)
                {
                    copy.father = map_id(*copy.father);
                }
                RemapReferences(copy.fields_yaml, references);
                indices.emplace(copy.file_id, result.documents.size());
                result.documents.push_back(std::move(copy));
            }

            const auto find_copy = [&result, &indices](int64_t source_file_id) -> SceneDocumentData* {
                const auto id = result.ids.find(source_file_id);
                return id == result.ids.end() ? nullptr : &result.documents[indices.at(id->second)];
            };
            for (const Modification& entry : instance.modifications)
            {
                if (SceneDocumentData* target = find_copy(entry.target))
                {
                    ApplyModification(*target, entry);
                }
            }
            // 下に足した子は、対象の Transform の子の並びに、書いてある位置で入れる（範囲の外は末尾）。
            for (const AddedObject& added : instance.added_objects)
            {
                SceneDocumentData* target = find_copy(added.target);
                if (target == nullptr || target->class_id != TRANSFORM_CLASS)
                {
                    continue;
                }
                if (!target->children)
                {
                    target->children.emplace();
                }
                std::vector<int64_t>& children = *target->children;
                const bool inside = added.index >= 0 && static_cast<size_t>(added.index) <= children.size();
                children.insert(inside ? children.begin() + added.index : children.end(), added.object);
            }
            return result;
        }

        // 元の Prefab を読み、中の PrefabInstance を先に展開する。引けない、読めない、輪になるときは nullptr。
        const SceneFileData* LoadPrefab(Context& context, const std::string& guid)
        {
            if (std::ranges::find(context.chain, guid) != context.chain.end())
            {
                LogWarning(std::format("Prefab が自分自身を含んでいる。Missing Prefab にする: {}", guid));
                return nullptr;
            }
            if (const auto cached = context.cache.find(guid); cached != context.cache.end())
            {
                return cached->second ? &*cached->second : nullptr;
            }

            std::optional<SceneFileData> loaded;
            const std::optional<std::string> text = context.source ? context.source(guid) : std::nullopt;
            if (!text)
            {
                LogWarning(std::format("元の Prefab が見つからない。Missing Prefab にする: {}", guid));
            }
            else if (auto prefab = ParseSceneYaml(*text); !prefab)
            {
                LogWarning(std::format("元の Prefab を読めない（{} 行目: {}）。Missing Prefab にする: {}",
                                       prefab.error().line, prefab.error().message, guid));
            }
            else
            {
                ResolveScriptTypes(*prefab, context.scripts);
                context.chain.push_back(guid);
                const auto nested = ExpandDocuments(*prefab, context);
                context.chain.pop_back();
                if (nested)
                {
                    loaded = std::move(*prefab);
                }
                else
                {
                    LogWarning(std::format("元の Prefab を読めない（{} 行目: {}）。Missing Prefab にする: {}",
                                           nested.error().line, nested.error().message, guid));
                }
            }
            const auto entry = context.cache.insert_or_assign(guid, std::move(loaded)).first;
            return entry->second ? &*entry->second : nullptr;
        }

        Result<void, SceneFileError> ExpandDocuments(SceneFileData& data, Context& context)
        {
            const auto is_prefab_part = [](const SceneDocumentData& document) {
                return document.stripped || document.class_id == PREFAB_INSTANCE_CLASS;
            };
            if (std::ranges::none_of(data.documents, is_prefab_part))
            {
                return {};
            }

            // PrefabInstance を、その場所で、展開したドキュメントに置き換える。
            std::unordered_map<int64_t, Expansion> instances;
            std::vector<SceneDocumentData> documents;
            std::vector<SceneDocumentData> stripped;
            for (SceneDocumentData& document : data.documents)
            {
                if (document.stripped)
                {
                    stripped.push_back(std::move(document));
                    continue;
                }
                if (document.class_id != PREFAB_INSTANCE_CLASS)
                {
                    documents.push_back(std::move(document));
                    continue;
                }
                const auto instance = ReadInstance(document);
                if (!instance)
                {
                    return std::unexpected(instance.error());
                }
                const SceneFileData* prefab = LoadPrefab(context, instance->guid);
                std::optional<Expansion> expansion =
                    prefab != nullptr ? Instantiate(document, *instance, *prefab) : std::nullopt;
                if (!expansion)
                {
                    expansion = MakeMissing(document, *instance);
                }
                std::ranges::move(expansion->documents, std::back_inserter(documents));
                expansion->documents.clear();
                instances.insert_or_assign(document.file_id, std::move(*expansion));
            }

            // stripped
            // のドキュメントは、展開したドキュメントの別名。元が無いインスタンスでは、代わりのエンティティを指す。
            IdMap aliases;
            std::unordered_set<int64_t> missing_objects;
            for (const SceneDocumentData& document : stripped)
            {
                std::optional<int64_t> instance_id;
                std::optional<int64_t> source_id;
                if (!document.fields_yaml.empty())
                {
                    const ryml::Tree tree = ryml::parse_in_arena(ToSubstr(document.fields_yaml));
                    instance_id = FileIdOf(tree.rootref(), "m_PrefabInstance");
                    source_id = FileIdOf(tree.rootref(), "m_CorrespondingSourceObject");
                }
                const auto found = instance_id ? instances.find(*instance_id) : instances.end();
                if (found == instances.end() || !source_id)
                {
                    return Fail(document.line, "stripped のドキュメントが指す PrefabInstance が無い");
                }
                const Expansion& expansion = found->second;
                if (expansion.missing)
                {
                    const bool is_object = document.class_id == GAME_OBJECT_CLASS;
                    aliases[document.file_id] = is_object ? expansion.game_object : expansion.transform;
                    missing_objects.insert(expansion.game_object);
                    continue;
                }
                const auto target = expansion.ids.find(*source_id);
                if (target == expansion.ids.end())
                {
                    return Fail(document.line, "stripped のドキュメントが指す、インスタンスの中身が無い");
                }
                aliases[document.file_id] = target->second;
            }

            // 元が無いインスタンスに足したコンポーネントは、どのエンティティのものか決まらないので出さない。
            std::erase_if(documents, [&aliases, &missing_objects](const SceneDocumentData& document) {
                if (document.class_id == GAME_OBJECT_CLASS || !document.game_object)
                {
                    return false;
                }
                const auto alias = aliases.find(*document.game_object);
                return alias != aliases.end() && missing_objects.contains(alias->second);
            });
            for (SceneDocumentData& document : documents)
            {
                RemapId(document.game_object, aliases);
                RemapId(document.father, aliases);
                if (document.children)
                {
                    for (int64_t& child : *document.children)
                    {
                        if (const auto found = aliases.find(child); found != aliases.end())
                        {
                            child = found->second;
                        }
                    }
                }
                RemapReferences(document.fields_yaml, aliases);
            }
            data.documents = std::move(documents);
            return {};
        }
    }

    Result<void, SceneFileError> ExpandPrefabs(SceneFileData& data, const PrefabTextSource& source,
                                               const ScriptTypeSource& scripts)
    {
        Context context{.source = source, .scripts = scripts, .chain = {}, .cache = {}};
        return ExpandDocuments(data, context);
    }

    Guid PrefabEntityGuid(int64_t instance_file_id, int64_t source_file_id)
    {
        // 2 つの fileID を、リトルエンディアンの 8 バイトずつで続けたもののハッシュが下位。上位は、それを混ぜた値。
        std::array<std::byte, 16> bytes{};
        for (size_t index = 0; index < 8; ++index)
        {
            bytes[index] = static_cast<std::byte>((static_cast<uint64_t>(instance_file_id) >> (index * 8)) & 0xff);
            bytes[index + 8] = static_cast<std::byte>((static_cast<uint64_t>(source_file_id) >> (index * 8)) & 0xff);
        }
        const uint64_t low = Hash64(std::span<const std::byte>(bytes));
        return *Guid::Parse(std::format("{:016x}{:016x}", Mix64(low), low));
    }

    ScriptTypeSource MakeScriptTypeSource(const AssetRegistry& registry)
    {
        return [&registry](std::string_view guid_text) -> std::optional<std::string> {
            static constexpr std::string_view HEADER_EXTENSION = ".h";
            const std::optional<std::string_view> path = registry.FindPath(guid_text);
            if (!path || !path->ends_with(HEADER_EXTENSION))
            {
                return std::nullopt;
            }
            const size_t slash = path->find_last_of('/');
            const size_t start = slash == std::string_view::npos ? 0 : slash + 1;
            return std::string(path->substr(start, path->size() - start - HEADER_EXTENSION.size()));
        };
    }

    PrefabTextSource MakePrefabTextSource(const AssetRegistry& registry, std::filesystem::path project_root)
    {
        return [&registry, root = std::move(project_root)](std::string_view guid_text) -> std::optional<std::string> {
            const std::optional<std::string_view> path = registry.FindPath(guid_text);
            if (!path)
            {
                return std::nullopt;
            }
            std::ifstream stream(root / std::filesystem::path(std::u8string(path->begin(), path->end())),
                                 std::ios::binary);
            if (!stream)
            {
                return std::nullopt;
            }
            std::ostringstream buffer;
            buffer << stream.rdbuf();
            return buffer.str();
        };
    }
}
