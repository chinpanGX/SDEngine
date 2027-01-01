#include "pch.h"
#include "EditorLink/PlayEntitySender.h"

#include <algorithm>
#include <array>

#include "Core/Reflection/TypeRegistry.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // Inspector が祖先から読む型。親の大きさ、並べる部品が決める値、祖先の Rigidbody の判定に使う。
        // Transform は入れない。動く親の下のものを選ぶだけで、送り続けることになるため。
        constexpr std::array<std::string_view, 10> ANCESTOR_TYPES = {
            "EntityInfo",      "RectTransform",         "Canvas",
            "CanvasScaler",    "HorizontalLayoutGroup", "VerticalLayoutGroup",
            "GridLayoutGroup", "ContentSizeFitter",     "LayoutElement",
            "Rigidbody",
        };
    }

    nlohmann::json CollectComponents(const Scene::Entity& entity, std::span<const std::string_view> only)
    {
        nlohmann::json components = nlohmann::json::object();
        for (const Scene::ComponentOps& ops : Scene::ComponentRegistry::Get().GetAll())
        {
            if (!only.empty() && std::ranges::find(only, ops.GetTypeName()) == only.end())
            {
                continue;
            }
            const auto info = TypeRegistry::Get().FindComponent(ops.GetTypeName());
            if (info && !info->get().runtime_only && ops.Has(entity))
            {
                components[std::string(ops.GetTypeName())] = ops.ToJson(entity);
            }
        }
        return components;
    }

    PlayEntitySender::PlayEntitySender(SendFunction send_function) : send(std::move(send_function))
    {
    }

    bool PlayEntitySender::Update(Clock::time_point now, Scene::Scene& scene, std::span<const Guid> selection,
                                  Scene::PlayState state)
    {
        const auto entity = state != Scene::PlayState::Stopped && selection.size() == 1
                                ? scene.FindEntity(selection.front())
                                : std::nullopt;
        if (!entity)
        {
            this->Forget();
            return false;
        }

        CollectStamps(scene, *entity, this->current_stamps);
        const bool is_same_target = this->has_target && this->stamps.front().id == selection.front();
        if (is_same_target)
        {
            if (this->current_stamps == this->stamps)
            {
                return false;
            }
            // 別のエンティティを選んだときだけ、間隔を待たずに送る。
            if (this->last_compared && now - *this->last_compared < MIN_INTERVAL)
            {
                return false;
            }
        }
        this->last_compared = now;

        PlayEntityValues message;
        message.entity = selection.front().ToString();
        message.components = CollectComponents(*entity);
        for (size_t index = 1; index < this->current_stamps.size(); ++index)
        {
            const Guid& ancestor = this->current_stamps[index].id;
            message.ancestors.push_back({.entity = ancestor.ToString(),
                                         .components = CollectComponents(*scene.FindEntity(ancestor), ANCESTOR_TYPES)});
        }
        Envelope envelope = MakeEnvelope(message);

        // 値を読んだあとの番号を控える。読むことで番号が進む型があっても、次のフレームで変わったと見ないため。
        CollectStamps(scene, *entity, this->stamps);
        this->has_target = true;
        // 番号は、値が同じままの書き込みでも進む。そのため、値も比べる。
        if (is_same_target && envelope.body == this->sent_body)
        {
            return false;
        }
        this->send(envelope);
        this->sent_body = std::move(envelope.body);
        return true;
    }

    void PlayEntitySender::Forget()
    {
        this->has_target = false;
        this->last_compared.reset();
        this->stamps.clear();
    }

    void PlayEntitySender::CollectStamps(Scene::Scene& scene, const Scene::Entity& entity, std::vector<Stamp>& stamps)
    {
        stamps.clear();
        std::optional<Scene::Entity> current = entity;
        while (current)
        {
            stamps.push_back({.id = current->GetGuid(), .revision = current->GetRevision()});
            current =
                current->Has<Scene::Parent>() ? scene.FindEntity(current->Read<Scene::Parent>().parent) : std::nullopt;
        }
    }
}
