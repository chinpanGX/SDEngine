#include "pch.h"

#include "EditorLink/Picking.h"

#include <algorithm>
#include <cmath>

#include "Core/Log.h"

namespace SDEngine::EditorLink
{
    Picking::Picking(SendFunction send_, ResolveFunction resolve_, PickUiFunction pick_ui_)
        : send(std::move(send_)), resolve(std::move(resolve_)), pick_ui(std::move(pick_ui_))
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
                    const PickRequest click{.kind = PickRequestKind::Click,
                                            .x = static_cast<int32_t>(std::lround(pressed.x)),
                                            .y = static_cast<int32_t>(std::lround(pressed.y)),
                                            .ctrl = pressed.ctrl,
                                            .shift = pressed.shift,
                                            .corr = std::nullopt};
                    if (const std::optional<Guid> ui = this->pick_ui ? this->pick_ui(click.x, click.y) : std::nullopt)
                    {
                        // 先に出したクリックの結果が、あとから届いて、この選択を上書きしないようにする。
                        this->pending_click.reset();
                        std::erase_if(this->in_flight, [](const PickRequest& request) {
                            return request.kind == PickRequestKind::Click;
                        });
                        this->SendPicked(click, ui);
                    }
                    else
                    {
                        // 古い未処理のクリックは捨てて、最新だけ残す。
                        this->pending_click = click;
                    }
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
        // 古い未処理の PickAt は、同じ種類（entity と depth は別）のものを捨てて、最新だけ残す。
        if (message->mode == PickMode::Depth)
        {
            request.kind = PickRequestKind::Depth;
            this->pending_depth = request;
        }
        else if (const std::optional<Guid> ui = this->pick_ui ? this->pick_ui(request.x, request.y) : std::nullopt)
        {
            this->SendQueryResult(request, ui);
        }
        else
        {
            this->pending_query = request;
        }
        return true;
    }

    bool Picking::HasPending() const noexcept
    {
        return this->pending_click.has_value() || this->pending_query.has_value() || this->pending_depth.has_value();
    }

    std::optional<PickRequest> Picking::TakePending()
    {
        std::optional<PickRequest>* slot = &this->pending_click;
        if (!slot->has_value())
        {
            slot = &this->pending_query;
        }
        if (!slot->has_value())
        {
            slot = &this->pending_depth;
        }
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
            this->SendPicked(request, guid);
            return;
        }
        this->SendQueryResult(request, guid);
    }

    void Picking::SendPicked(const PickRequest& request, const std::optional<Guid>& guid) const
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
        picked.x = request.x;
        picked.y = request.y;
        this->Emit(MakeEnvelope(picked));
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
        else if (request.kind == PickRequestKind::Depth)
        {
            // 深度を読み戻せなかった: 「何も無い所」（hit = false で、光線上の点）とは別に、失敗として答える。
            Envelope response = MakeEnvelope(PickAtResult{});
            response.corr = request.corr;
            response.ok = false;
            response.error = nlohmann::json{{"message", "深度を読み戻せなかった"}};
            this->Emit(response);
        }
    }

    DepthPickResult Picking::ResolveDepthPick(int32_t x, int32_t y, float depth, const DepthPickContext& context)
    {
        DepthPickResult result;
        if (context.width == 0 || context.height == 0)
        {
            return result;
        }
        const double aspect = static_cast<double>(context.width) / static_cast<double>(context.height);
        const double half_height = std::tan(static_cast<double>(context.fov_y) * 0.5);
        // 画素の中心の NDC（y は上が正）。
        const double ndc_x = (static_cast<double>(x) + 0.5) / static_cast<double>(context.width) * 2.0 - 1.0;
        const double ndc_y = 1.0 - (static_cast<double>(y) + 0.5) / static_cast<double>(context.height) * 2.0;
        // ビュー空間で、奥行き 1 の面の上の点（カメラは +Z を向く）。
        const double unit_x = ndc_x * half_height * aspect;
        const double unit_y = ndc_y * half_height;
        const Matrix4x4 rotation = MakeRotation(context.rotation);

        result.hit = depth > 0.0f && depth <= 1.0f;
        if (result.hit)
        {
            // Reverse-Z の深度（near が 1、far が 0。MakePerspectiveReverseZ）から、ビュー空間の奥行きに戻す。
            const double near_plane = context.near_plane;
            const double far_plane = context.far_plane;
            const double view_z =
                far_plane * near_plane / (near_plane - static_cast<double>(depth) * (near_plane - far_plane));
            const Float3 in_view = {static_cast<float>(unit_x * view_z), static_cast<float>(unit_y * view_z),
                                    static_cast<float>(view_z)};
            const Float3 offset = TransformPoint(in_view, rotation);
            result.position = {context.eye.x + offset.x, context.eye.y + offset.y, context.eye.z + offset.z};
            return result;
        }
        // 何も無い画素: 光線の上の、カメラから pivot_distance の点。
        const double length = std::sqrt(unit_x * unit_x + unit_y * unit_y + 1.0);
        const Float3 direction = TransformPoint({static_cast<float>(unit_x / length),
                                                 static_cast<float>(unit_y / length), static_cast<float>(1.0 / length)},
                                                rotation);
        result.position = {context.eye.x + direction.x * context.pivot_distance,
                           context.eye.y + direction.y * context.pivot_distance,
                           context.eye.z + direction.z * context.pivot_distance};
        return result;
    }

    void Picking::CompleteDepth(uint64_t request_id, float depth, const DepthPickContext& context)
    {
        const auto found = std::ranges::find(this->in_flight, request_id, &PickRequest::id);
        if (found == this->in_flight.end())
        {
            return;
        }
        const PickRequest request = *found;
        this->in_flight.erase(found);
        const DepthPickResult resolved = ResolveDepthPick(request.x, request.y, depth, context);
        PickAtResult result;
        result.hit = resolved.hit;
        result.position = {resolved.position.x, resolved.position.y, resolved.position.z};
        result.normal = {resolved.normal.x, resolved.normal.y, resolved.normal.z};
        Envelope response = MakeEnvelope(result);
        response.corr = request.corr;
        response.ok = true;
        this->Emit(response);
    }
}
