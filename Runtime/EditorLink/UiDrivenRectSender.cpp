#include "pch.h"
#include "EditorLink/UiDrivenRectSender.h"

#include <cmath>

#include "EditorLink/Protocol/Messages.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        [[nodiscard]] bool IsFinite(const Vector2& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y);
        }
    }

    UiDrivenRectSender::UiDrivenRectSender(SendFunction send_function) : send(std::move(send_function))
    {
    }

    bool UiDrivenRectSender::Update(Clock::time_point now, Scene::Scene& scene, std::span<const Guid> selection)
    {
        if (selection.size() != 1)
        {
            return false;
        }
        const Guid& guid = selection.front();
        const auto entity = scene.FindEntity(guid);
        if (!entity || !entity->Has<Scene::UiLayoutResult>())
        {
            return false;
        }
        const Scene::UiLayoutResult& layout = entity->Read<Scene::UiLayoutResult>();
        // アンカーだけを部品が決める要素は、Inspector に出す値が保存した値と同じなので送らない。
        using Scene::UiDrivenFlags;
        const UiDrivenFlags sent_flags =
            UiDrivenFlags::PositionX | UiDrivenFlags::PositionY | UiDrivenFlags::Width | UiDrivenFlags::Height;
        if (!Scene::HasAny(layout.driven, sent_flags) && !layout.is_parent_size_driven)
        {
            return false;
        }
        // JSON に書けない値は送らない。
        if (!IsFinite(layout.driven_anchored_position) || !IsFinite(layout.driven_size_delta) ||
            !IsFinite(layout.parent_size))
        {
            return false;
        }
        if (this->last_sent && this->last_entity == guid)
        {
            if (this->last_anchored_position == layout.driven_anchored_position &&
                this->last_size_delta == layout.driven_size_delta && this->last_parent_size == layout.parent_size)
            {
                return false;
            }
            if (now - *this->last_sent < MIN_INTERVAL)
            {
                return false;
            }
        }
        this->last_sent = now;
        this->last_entity = guid;
        this->last_anchored_position = layout.driven_anchored_position;
        this->last_size_delta = layout.driven_size_delta;
        this->last_parent_size = layout.parent_size;
        this->send(MakeEnvelope(UiDrivenRect{.entity = guid.ToString(),
                                             .anchored_position = layout.driven_anchored_position,
                                             .size_delta = layout.driven_size_delta,
                                             .parent_size = layout.parent_size}));
        return true;
    }
}
