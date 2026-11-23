#include "pch.h"

#include "EditorLink/Picking.h"

#include <algorithm>
#include <cmath>

#include "Core/Log.h"

namespace SDEngine::EditorLink
{
    Picking::Picking(SendFunction send_, ResolveFunction resolve_)
        : send(std::move(send_)), resolve(std::move(resolve_))
    {
        this->in_flight.reserve(8);
    }

    void Picking::Emit(const Envelope& envelope) const
    {
        if (this->send)
        {
            this->send(envelope);
        }
    }

    void Picking::HandleInput(const InputEvent& event)
    {
        switch (event.type)
        {
        case InputEventType::MouseDown:
            if (event.button == MouseButton::Left && !event.alt)
            {
                this->press = Press{.x = event.x, .y = event.y, .ctrl = event.ctrl, .shift = event.shift};
            }
            else
            {
                // Alt+左（回転）、右（見回し）、中（パン）は、クリックではない。
                this->press.reset();
            }
            break;
        case InputEventType::MouseUp:
            if (event.button == MouseButton::Left && this->press)
            {
                const Press pressed = *this->press;
                this->press.reset();
                if (std::abs(event.x - pressed.x) <= CLICK_TOLERANCE_PIXELS &&
                    std::abs(event.y - pressed.y) <= CLICK_TOLERANCE_PIXELS)
                {
                    // 古い未処理のクリックは捨てて、最新だけ残す。
                    this->pending_click = PickRequest{.kind = PickRequestKind::Click,
                                                      .x = static_cast<int32_t>(std::lround(pressed.x)),
                                                      .y = static_cast<int32_t>(std::lround(pressed.y)),
                                                      .ctrl = pressed.ctrl,
                                                      .shift = pressed.shift,
                                                      .corr = std::nullopt};
                }
            }
            break;
        case InputEventType::Reset:
            this->press.reset();
            break;
        case InputEventType::KeyDown:
        case InputEventType::KeyUp:
        case InputEventType::MouseMove:
        case InputEventType::MouseWheel:
        case InputEventType::Advance:
            break;
        }
    }

    bool Picking::HandleMessage(const Envelope& envelope)
    {
        if (envelope.type != PickAt::TYPE_NAME)
        {
            return false;
        }
        const auto message = ReadMessage<PickAt>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] PickAt の本文を読めない");
            return true;
        }
        if (message->view_id != SCENE_VIEW_ID)
        {
            // Scene View 以外のビューは、まだ無い。当たらなかったとして答える。
            PickRequest unknown;
            unknown.kind = PickRequestKind::Query;
            unknown.corr = envelope.corr;
            this->SendQueryResult(unknown, std::nullopt);
            return true;
        }
        PickRequest request{.kind = PickRequestKind::Query,
                            .x = message->x,
                            .y = message->y,
                            .ctrl = false,
                            .shift = false,
                            .corr = envelope.corr};
        if (message->mode != PickMode::Entity)
        {
            // 面のワールド位置と法線は、配置（FR-PLC-02）が作る。それまでは、当たらなかったとして答える。
            this->SendQueryResult(request, std::nullopt);
            return true;
        }
        // 古い未処理の PickAt は捨てて、最新だけ残す。
        this->pending_query = request;
        return true;
    }

    bool Picking::HasPending() const noexcept
    {
        return this->pending_click.has_value() || this->pending_query.has_value();
    }

    std::optional<PickRequest> Picking::TakePending()
    {
        std::optional<PickRequest>* slot = this->pending_click ? &this->pending_click : &this->pending_query;
        if (!slot->has_value())
        {
            return std::nullopt;
        }
        PickRequest request = **slot;
        slot->reset();
        request.id = this->next_id++;
        this->in_flight.push_back(request);
        return request;
    }

    void Picking::SendQueryResult(const PickRequest& request, const std::optional<Guid>& guid) const
    {
        PickAtResult result;
        result.hit = guid.has_value();
        if (guid)
        {
            result.guid = guid->ToString();
        }
        Envelope response = MakeEnvelope(result);
        response.corr = request.corr;
        response.ok = true;
        this->Emit(response);
    }

    void Picking::Complete(uint64_t request_id, uint32_t entity_index, uint64_t scene_id)
    {
        const auto found = std::ranges::find(this->in_flight, request_id, &PickRequest::id);
        if (found == this->in_flight.end())
        {
            return;
        }
        const PickRequest request = *found;
        this->in_flight.erase(found);
        std::optional<Guid> guid;
        if (entity_index != 0 && this->resolve)
        {
            guid = this->resolve(scene_id, entity_index);
        }
        if (request.kind == PickRequestKind::Click)
        {
            Picked picked;
            picked.view_id = SCENE_VIEW_ID;
            if (guid)
            {
                picked.guid = guid->ToString();
            }
            // 何も無いときは、guid は JSON の null のまま。
            picked.ctrl = request.ctrl;
            picked.shift = request.shift;
            this->Emit(MakeEnvelope(picked));
            return;
        }
        this->SendQueryResult(request, guid);
    }

    void Picking::Cancel(uint64_t request_id)
    {
        const auto found = std::ranges::find(this->in_flight, request_id, &PickRequest::id);
        if (found == this->in_flight.end())
        {
            return;
        }
        const PickRequest request = *found;
        this->in_flight.erase(found);
        if (request.kind == PickRequestKind::Query)
        {
            this->SendQueryResult(request, std::nullopt);
        }
    }
}
