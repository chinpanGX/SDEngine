#include "pch.h"
#include "EditorLink/SceneCommandApplier.h"

#include <charconv>
#include <set>

#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Core/TerminateHandler.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        using Scene::SceneError;

        constexpr std::unexpected<SceneError> UNKNOWN_ENTITY{SceneError::UnknownEntity};
        constexpr std::unexpected<SceneError> UNKNOWN_COMPONENT{SceneError::UnknownComponent};
        constexpr std::unexpected<SceneError> UNKNOWN_FIELD{SceneError::UnknownField};
        constexpr std::unexpected<SceneError> BAD_VALUE{SceneError::BadValue};

        constexpr std::array<std::string_view, 7> DOCUMENT_COMMANDS = {
            CreateEntity::TYPE_NAME,    DestroyEntity::TYPE_NAME, Reparent::TYPE_NAME, AddComponent::TYPE_NAME,
            RemoveComponent::TYPE_NAME, SetFields::TYPE_NAME,     Batch::TYPE_NAME};

        SceneError FromFieldError(FieldError error)
        {
            return error == FieldError::UnknownField ? SceneError::UnknownField : SceneError::BadValue;
        }

        std::string_view Describe(SceneError error)
        {
            switch (error)
            {
            case SceneError::DuplicateGuid:
                return "DuplicateGuid";
            case SceneError::UnknownEntity:
                return "UnknownEntity";
            case SceneError::HierarchyCycle:
                return "HierarchyCycle";
            case SceneError::UnknownType:
                return "UnknownType";
            case SceneError::UnknownComponent:
                return "UnknownComponent";
            case SceneError::UnknownField:
                return "UnknownField";
            case SceneError::BadValue:
                return "BadValue";
            case SceneError::EpochStale:
                return "EpochStale";
            case SceneError::Internal:
                return "Internal";
            }
            return "Unknown";
        }

        // 本文を、メッセージの型に読む。形が合わなければ BadValue。
        template <typename T> Result<T, SceneError> ReadBody(const nlohmann::json& body)
        {
            Envelope envelope;
            envelope.kind = MessageKind::Command;
            envelope.type = std::string(T::TYPE_NAME);
            envelope.body = body;
            auto message = ReadMessage<T>(envelope);
            if (!message)
            {
                return BAD_VALUE;
            }
            return std::move(*message);
        }

        Result<Guid, SceneError> ParseGuid(const std::string& text)
        {
            const std::optional<Guid> guid = Guid::Parse(text);
            if (!guid)
            {
                return BAD_VALUE;
            }
            return *guid;
        }

        Result<Scene::Entity, SceneError> FindEntity(Scene::Scene& scene, const std::string& text)
        {
            const auto guid = ParseGuid(text);
            if (!guid)
            {
                return std::unexpected(guid.error());
            }
            const auto entity = scene.FindEntity(*guid);
            if (!entity)
            {
                return UNKNOWN_ENTITY;
            }
            return *entity;
        }

        // 保存と通信の対象外（EntityGuid、Parent、Children）と、登録の無い型は、命令では触れない。
        Result<const Scene::ComponentOps*, SceneError> FindOps(const std::string& type_name)
        {
            const auto info = TypeRegistry::Get().FindComponent(type_name);
            if (!info || info->get().runtime_only)
            {
                return UNKNOWN_COMPONENT;
            }
            const auto ops = Scene::ComponentRegistry::Get().Find(type_name);
            if (!ops)
            {
                return UNKNOWN_COMPONENT;
            }
            return &ops->get();
        }

        // 親が空の文字列なら根にする。
        Result<void, SceneError> PlaceEntity(Scene::Scene& scene, const Scene::Entity& entity,
                                             const std::string& parent_text, int32_t index)
        {
            const uint32_t position = static_cast<uint32_t>(std::max(index, 0));
            if (parent_text.empty())
            {
                scene.MoveToRoot(entity, position);
                return {};
            }
            const auto parent = FindEntity(scene, parent_text);
            if (!parent)
            {
                return std::unexpected(parent.error());
            }
            return scene.SetParent(entity, *parent, position);
        }

        Result<void, SceneError> ApplyCreateEntity(Scene::Scene& scene, const nlohmann::json& body)
        {
            const auto message = ReadBody<CreateEntity>(body);
            if (!message)
            {
                return std::unexpected(message.error());
            }
            const auto guid = ParseGuid(message->guid);
            if (!guid)
            {
                return std::unexpected(guid.error());
            }
            if (!message->components.is_object())
            {
                return BAD_VALUE;
            }
            // 作る前に、親とコンポーネントの型を確かめる（値の中身は、作りながら確かめる）。
            if (!message->parent.empty())
            {
                if (const auto parent = FindEntity(scene, message->parent); !parent)
                {
                    return std::unexpected(parent.error());
                }
            }
            for (const auto& [type_name, data] : message->components.items())
            {
                if (const auto ops = FindOps(type_name); !ops)
                {
                    return std::unexpected(ops.error());
                }
                if (!data.is_object())
                {
                    return BAD_VALUE;
                }
            }

            const auto created = scene.CreateEntity(*guid);
            if (!created)
            {
                return std::unexpected(created.error());
            }
            const Scene::Entity entity = *created;
            Result<void, SceneError> result = PlaceEntity(scene, entity, message->parent, message->index);
            for (const auto& [type_name, data] : message->components.items())
            {
                if (!result)
                {
                    break;
                }
                const Scene::ComponentOps& ops = **FindOps(type_name);
                if (const auto added = ops.AddFromJson(entity, data); !added)
                {
                    result = std::unexpected(FromFieldError(added.error()));
                }
            }
            if (!result)
            {
                // 作りかけのエンティティを残さない。
                scene.DestroyEntity(entity);
            }
            return result;
        }

        Result<void, SceneError> ApplyDestroyEntity(Scene::Scene& scene, const nlohmann::json& body)
        {
            const auto message = ReadBody<DestroyEntity>(body);
            if (!message)
            {
                return std::unexpected(message.error());
            }
            const auto entity = FindEntity(scene, message->guid);
            if (!entity)
            {
                return std::unexpected(entity.error());
            }
            scene.DestroyEntity(*entity);
            return {};
        }

        Result<void, SceneError> ApplyReparent(Scene::Scene& scene, const nlohmann::json& body)
        {
            const auto message = ReadBody<Reparent>(body);
            if (!message)
            {
                return std::unexpected(message.error());
            }
            const auto entity = FindEntity(scene, message->guid);
            if (!entity)
            {
                return std::unexpected(entity.error());
            }
            return PlaceEntity(scene, *entity, message->parent, message->index);
        }

        Result<void, SceneError> ApplyAddComponent(Scene::Scene& scene, const nlohmann::json& body)
        {
            const auto message = ReadBody<AddComponent>(body);
            if (!message)
            {
                return std::unexpected(message.error());
            }
            const auto entity = FindEntity(scene, message->guid);
            if (!entity)
            {
                return std::unexpected(entity.error());
            }
            const auto ops = FindOps(message->component);
            if (!ops)
            {
                return std::unexpected(ops.error());
            }
            // すでに持っている型は、追加できない（BadValue。ack のコードに専用のものは無い）。
            if (!message->data.is_object() || (*ops)->Has(*entity))
            {
                return BAD_VALUE;
            }
            if (const auto added = (*ops)->AddFromJson(*entity, message->data); !added)
            {
                return std::unexpected(FromFieldError(added.error()));
            }
            return {};
        }

        Result<void, SceneError> ApplyRemoveComponent(Scene::Scene& scene, const nlohmann::json& body)
        {
            const auto message = ReadBody<RemoveComponent>(body);
            if (!message)
            {
                return std::unexpected(message.error());
            }
            const auto entity = FindEntity(scene, message->guid);
            if (!entity)
            {
                return std::unexpected(entity.error());
            }
            const auto ops = FindOps(message->component);
            if (!ops || !(*ops)->Has(*entity))
            {
                return UNKNOWN_COMPONENT;
            }
            (*ops)->Remove(*entity);
            return {};
        }

        // フィールドの経路の 1 区切り。名前か、配列の添字。
        struct PathSegment
        {
            std::string name;
            std::optional<uint32_t> index;
        };

        bool IsDigits(std::string_view text)
        {
            return !text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
        }

        // "a.b"、"a[2]"、"a.2"、"a[1].b" を区切る。形が合わなければ nullopt。先頭は名前でなければならない。
        std::optional<std::vector<PathSegment>> ParsePath(std::string_view path)
        {
            if (path.size() > UINT32_MAX)
            {
                return std::nullopt;
            }
            std::vector<PathSegment> segments;
            uint32_t position = 0;
            while (position < path.size())
            {
                if (path[position] == '[')
                {
                    if (path.find(']', position) == std::string_view::npos || segments.empty())
                    {
                        return std::nullopt;
                    }
                    const auto close = static_cast<uint32_t>(path.find(']', position));
                    const std::string_view digits = path.substr(position + 1, close - position - 1);
                    uint32_t index = 0;
                    if (!IsDigits(digits) ||
                        std::from_chars(digits.data(), digits.data() + digits.size(), index).ec != std::errc{})
                    {
                        return std::nullopt;
                    }
                    segments.push_back(PathSegment{{}, index});
                    position = close + 1;
                }
                else
                {
                    const uint32_t start = position;
                    while (position < path.size() && path[position] != '.' && path[position] != '[')
                    {
                        ++position;
                    }
                    const std::string_view token = path.substr(start, position - start);
                    if (token.empty())
                    {
                        return std::nullopt;
                    }
                    uint32_t index = 0;
                    if (!segments.empty() && IsDigits(token) &&
                        std::from_chars(token.data(), token.data() + token.size(), index).ec == std::errc{})
                    {
                        segments.push_back(PathSegment{{}, index});
                    }
                    else
                    {
                        segments.push_back(PathSegment{std::string(token), std::nullopt});
                    }
                }
                if (position < path.size() && path[position] == '.')
                {
                    ++position;
                    if (position == path.size())
                    {
                        return std::nullopt;
                    }
                }
            }
            if (segments.empty() || segments.front().index)
            {
                return std::nullopt;
            }
            return segments;
        }

        // component_json の中の、経路の指す所に value を置く。経路の途中が無ければ UnknownField。
        Result<void, SceneError> WriteAtPath(nlohmann::json& component_json, const std::vector<PathSegment>& segments,
                                             const nlohmann::json& value)
        {
            nlohmann::json* node = &component_json;
            for (const PathSegment& segment : segments)
            {
                if (segment.index)
                {
                    if (!node->is_array() || *segment.index >= node->size())
                    {
                        return UNKNOWN_FIELD;
                    }
                    node = &(*node)[*segment.index];
                }
                else
                {
                    const auto found = node->is_object() ? node->find(segment.name) : node->end();
                    if (!node->is_object() || found == node->end())
                    {
                        return UNKNOWN_FIELD;
                    }
                    node = &*found;
                }
            }
            *node = value;
            return {};
        }

        Result<void, SceneError> ApplySetFields(Scene::Scene& scene, const nlohmann::json& body)
        {
            const auto message = ReadBody<SetFields>(body);
            if (!message)
            {
                return std::unexpected(message.error());
            }
            const auto entity = FindEntity(scene, message->guid);
            if (!entity)
            {
                return std::unexpected(entity.error());
            }
            const auto ops = FindOps(message->component);
            if (!ops || !(*ops)->Has(*entity))
            {
                return UNKNOWN_COMPONENT;
            }
            if (!message->fields.is_object())
            {
                return BAD_VALUE;
            }

            // 1 つのフィールドだけを書き換える操作は無いので、コンポーネントを JSON にして、経路の所を書き換え、
            // 変わったフィールドだけを書き戻す（1 回の編集ごとなので、毎フレームの確保には入らない）。
            // どこかで失敗したら、何も書かない。
            nlohmann::json component_json = (*ops)->ToJson(*entity);
            std::set<std::string> changed;
            for (const auto& [path, value] : message->fields.items())
            {
                const auto segments = ParsePath(path);
                if (!segments)
                {
                    return BAD_VALUE;
                }
                if (!component_json.contains(segments->front().name))
                {
                    return UNKNOWN_FIELD;
                }
                if (const auto written = WriteAtPath(component_json, *segments, value); !written)
                {
                    return written;
                }
                changed.insert(segments->front().name);
            }
            nlohmann::json patch = nlohmann::json::object();
            for (const std::string& name : changed)
            {
                patch[name] = component_json[name];
            }
            if (const auto set = (*ops)->SetFromJson(*entity, patch); !set)
            {
                return std::unexpected(FromFieldError(set.error()));
            }
            return {};
        }

        Result<void, SceneError> ApplyBatch(Scene::Scene& scene, const nlohmann::json& body);

        // 入れ子の Batch は作れない（Batch は 1 つの seq の単位）。
        Result<void, SceneError> ApplyOne(Scene::Scene& scene, std::string_view type, const nlohmann::json& body,
                                          bool allow_batch)
        {
            if (type == CreateEntity::TYPE_NAME)
            {
                return ApplyCreateEntity(scene, body);
            }
            if (type == DestroyEntity::TYPE_NAME)
            {
                return ApplyDestroyEntity(scene, body);
            }
            if (type == Reparent::TYPE_NAME)
            {
                return ApplyReparent(scene, body);
            }
            if (type == AddComponent::TYPE_NAME)
            {
                return ApplyAddComponent(scene, body);
            }
            if (type == RemoveComponent::TYPE_NAME)
            {
                return ApplyRemoveComponent(scene, body);
            }
            if (type == SetFields::TYPE_NAME)
            {
                return ApplySetFields(scene, body);
            }
            if (type == Batch::TYPE_NAME && allow_batch)
            {
                return ApplyBatch(scene, body);
            }
            return std::unexpected(SceneError::UnknownType);
        }

        Result<void, SceneError> ApplyBatch(Scene::Scene& scene, const nlohmann::json& body)
        {
            const auto message = ReadBody<Batch>(body);
            if (!message)
            {
                return std::unexpected(message.error());
            }
            Result<void, SceneError> first_failure;
            for (const BatchItem& item : message->commands)
            {
                Result<void, SceneError> result;
                try
                {
                    result = ApplyOne(scene, item.type, item.body, false);
                }
                catch (const std::bad_alloc&)
                {
                    throw;
                }
                catch (...)
                {
                    LogError(std::format("[EditorLink] 命令 {} の反映で例外が出た: {}", item.type,
                                         DescribeException(std::current_exception())));
                    result = std::unexpected(SceneError::Internal);
                }
                if (!result && first_failure)
                {
                    first_failure = result;
                }
            }
            return first_failure;
        }
    }

    bool SceneCommandApplier::IsDocumentCommand(std::string_view type)
    {
        return std::ranges::contains(DOCUMENT_COMMANDS, type);
    }

    std::string_view SceneCommandApplier::DescribeError(Scene::SceneError error)
    {
        return Describe(error);
    }

    Result<void, SceneError> SceneCommandApplier::Apply(Scene::Scene& scene, const Envelope& envelope,
                                                        ApplyFailureLog failure_log) const
    {
        if (envelope.kind != MessageKind::Command)
        {
            return std::unexpected(SceneError::UnknownType);
        }
        Result<void, SceneError> result;
        try
        {
            result = ApplyOne(scene, envelope.type, envelope.body, true);
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            LogError(std::format("[EditorLink] 命令 {} の反映で例外が出た: {}", envelope.type,
                                 DescribeException(std::current_exception())));
            return std::unexpected(SceneError::Internal);
        }
        if (!result && failure_log == ApplyFailureLog::Warning)
        {
            LogWarning(std::format("[EditorLink] 命令 {} を反映できない: {}", envelope.type, Describe(result.error())));
        }
        return result;
    }
}
