#include "pch.h"
#include "Scene/SceneDigest.h"

#include <set>
#include <utility>

#include "Core/Hash64.h"
#include "Core/Reflection/DigestBytes.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Hierarchy.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view ENTITY_INFO_TYPE = "EntityInfo";
        constexpr std::string_view TRANSFORM_TYPE = "Transform";
        // 値が型に合わないときの目印。型情報から作った値では起きないので、起きたら digest がずれて気づける。
        constexpr uint8_t BAD_FIELD_MARK = 0xFF;

        using DocumentReference = std::pair<std::string, std::string>;

        // ドキュメントを指すフィールドの GUID を集める。登録された種類かどうかは、あとで集めるときに見る
        // （控えに残す値が、登録に依らないようにするため）。
        void CollectDocumentReference(const DocumentDigestRegistry& docs, const ComponentTypeInfo& info,
                                      const FieldInfo& field, const nlohmann::json& value,
                                      std::vector<DocumentReference>& references)
        {
            for (const DocumentDigestRegistry::ReferenceField& reference : docs.GetReferenceFields())
            {
                if (reference.component == info.type_name && reference.field == field.name && value.is_string())
                {
                    references.emplace_back(reference.kind, value.get<std::string>());
                }
            }
            if (field.type == FieldType::Ref && field.ref && field.ref->kind == RefKind::Asset && value.is_object() &&
                value.contains("guid") && value["guid"].is_string())
            {
                references.emplace_back(field.ref->asset_type, value["guid"].get<std::string>());
            }
        }

        void AppendComponent(DigestBytes& bytes, const DocumentDigestRegistry* docs, const ComponentTypeInfo& info,
                             const nlohmann::json& values, std::vector<DocumentReference>& references)
        {
            bytes.AppendRaw(info.type_name);
            bytes.AppendU8(0);
            for (const FieldInfo& field : info.fields)
            {
                const auto found = values.find(field.name);
                if (found == values.end() || !bytes.AppendField(field, *found))
                {
                    bytes.AppendU8(BAD_FIELD_MARK);
                    continue;
                }
                if (docs != nullptr)
                {
                    CollectDocumentReference(*docs, info, field, *found, references);
                }
            }
        }

        uint64_t HashEntity(const Entity entity, DigestBytes& bytes, const DocumentDigestRegistry* docs,
                            const Guid& parent, uint32_t sibling_index, std::vector<DocumentReference>& references)
        {
            bytes.Clear();
            bytes.AppendGuid(entity.GetGuid());
            bytes.AppendGuid(parent);
            bytes.AppendU32(sibling_index);
            for (const ComponentOps& ops : ComponentRegistry::Get().GetAll())
            {
                const std::string_view type_name = ops.GetTypeName();
                // 持っていない型を先に外す。型情報を名前で引くほうが重く、型が増えるたびに全エンティティで効くため。
                const bool has_component = ops.Has(entity);
                const bool always = type_name == ENTITY_INFO_TYPE || type_name == TRANSFORM_TYPE;
                if (!always && !has_component)
                {
                    continue;
                }
                const auto info = TypeRegistry::Get().FindComponent(type_name);
                if (!info || info->get().runtime_only)
                {
                    continue;
                }
                const nlohmann::json values = has_component ? ops.ToJson(entity) : info->get().default_to_json();
                AppendComponent(bytes, docs, info->get(), values, references);
            }
            return bytes.Hash();
        }

        // 参照のフィールドの登録の内容。変わったら、控えの参照の候補が古くなる。
        uint64_t ReferenceStamp(const DocumentDigestRegistry* docs)
        {
            if (docs == nullptr)
            {
                return 0;
            }
            std::string text;
            for (const DocumentDigestRegistry::ReferenceField& field : docs->GetReferenceFields())
            {
                text += field.component;
                text += '\0';
                text += field.field;
                text += '\0';
                text += field.kind;
                text += '\1';
            }
            return Hash64(text) | 1;
        }
    }

    void SceneDigestCache::Clear()
    {
        *this = SceneDigestCache{};
    }

    uint32_t SceneDigestCache::GetRecomputedCount() const noexcept
    {
        return this->recomputed;
    }

    bool SceneDigestCache::EntityEntry::HasChanged(uint64_t current_revision, const Guid& current_parent,
                                                   uint32_t current_sibling_index) const noexcept
    {
        return this->revision != current_revision || this->parent != current_parent ||
               this->sibling_index != current_sibling_index;
    }

    SceneDigest ComputeSceneDigest(Scene& scene, const DocumentDigestRegistry* docs, SceneDigestCache* cache)
    {
        SceneDigestCache local;
        SceneDigestCache& state = cache != nullptr ? *cache : local;
        const uint64_t stamp = ReferenceStamp(docs);
        if (state.scene_id != scene.GetId() || state.reference_stamp != stamp)
        {
            state.Clear();
            state.scene_id = scene.GetId();
            state.reference_stamp = stamp;
        }
        const uint64_t pass = ++state.pass;
        state.recomputed = 0;

        SceneDigest digest;
        DigestBytes bytes;

        struct Pending
        {
            Guid guid;
            Guid parent;
            uint32_t sibling_index = 0;
        };
        std::vector<Pending> pending;
        for (const auto& [index, root] : std::views::enumerate(scene.GetRootGuids()))
        {
            pending.push_back({.guid = root, .parent = Guid{}, .sibling_index = static_cast<uint32_t>(index)});
        }
        while (!pending.empty())
        {
            const Pending current = pending.back();
            pending.pop_back();
            const Entity entity = *scene.FindEntity(current.guid);
            const uint64_t revision = entity.GetRevision();

            const auto [found, inserted] = state.entries.try_emplace(current.guid);
            SceneDigestCache::EntityEntry& entry = found->second;
            if (inserted || entry.HasChanged(revision, current.parent, current.sibling_index))
            {
                // 古い値を合計から引いて、新しい値を足す。
                state.sum -= entry.mixed;
                entry.references.clear();
                entry.mixed =
                    Mix64(HashEntity(entity, bytes, docs, current.parent, current.sibling_index, entry.references));
                entry.revision = revision;
                entry.parent = current.parent;
                entry.sibling_index = current.sibling_index;
                state.sum += entry.mixed;
                ++state.recomputed;
            }
            entry.pass = pass;
            ++digest.entity_count;
            if (entity.Has<Children>())
            {
                for (const auto& [index, child] : std::views::enumerate(entity.Read<Children>().children))
                {
                    pending.push_back(
                        {.guid = child, .parent = current.guid, .sibling_index = static_cast<uint32_t>(index)});
                }
            }
        }

        // 消えたエンティティの値を、合計から引く。
        std::erase_if(state.entries, [&state, pass](const auto& item) {
            if (item.second.pass == pass)
            {
                return false;
            }
            state.sum -= item.second.mixed;
            return true;
        });

        digest.value = state.sum;
        if (docs != nullptr)
        {
            std::set<DocumentReference> references;
            for (const auto& [guid, entry] : state.entries)
            {
                for (const DocumentReference& reference : entry.references)
                {
                    if (docs->HasKind(reference.first))
                    {
                        references.insert(reference);
                    }
                }
            }
            for (const auto& [kind, guid] : references)
            {
                if (const auto document = docs->Find(kind, guid))
                {
                    digest.value += Mix64(*document);
                }
            }
        }
        return digest;
    }
}
