#include "pch.h"

#include "EditorLink/GizmoDrag.h"

#include <DirectXMath.h>

#include "Core/Assert.h"
#include "EditorLink/GizmoMath.h"
#include "Scene/Entity.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        Vector3 ToVector3(DirectX::FXMVECTOR value)
        {
            DirectX::XMFLOAT3 stored;
            DirectX::XMStoreFloat3(&stored, value);
            return {stored.x, stored.y, stored.z};
        }

        Quaternion ToQuaternion(DirectX::FXMVECTOR value)
        {
            DirectX::XMFLOAT4 stored;
            DirectX::XMStoreFloat4(&stored, value);
            return {stored.x, stored.y, stored.z, stored.w};
        }

        bool Same(const Vector3& a, const Vector3& b)
        {
            return a.x == b.x && a.y == b.y && a.z == b.z;
        }
        bool Same(const Quaternion& a, const Quaternion& b)
        {
            return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
        }

        GizmoEntityState MakeState(const Guid& guid, const Vector3& position, const Quaternion& rotation,
                                   const Vector3& scale)
        {
            return {
                .guid = guid.ToString(), .local_position = position, .local_rotation = rotation, .local_scale = scale};
        }

        void SendEnvelope(const GizmoDrag::SendFunction& send, const Envelope& envelope)
        {
            if (send)
            {
                send(envelope);
            }
        }

        void WriteTransforms(Scene::Scene& scene, const std::vector<GizmoTarget>& targets)
        {
            for (const GizmoTarget& target : targets)
            {
                const auto entity = scene.FindEntity(target.guid);
                if (!entity || !entity->Has<Scene::Transform>())
                {
                    continue;
                }
                const auto& current = entity->Read<Scene::Transform>();
                if (Same(current.local_position, target.position) && Same(current.local_rotation, target.rotation) &&
                    Same(current.local_scale, target.scale))
                {
                    continue;
                }
                auto& transform = entity->Get<Scene::Transform>();
                transform.local_position = target.position;
                transform.local_rotation = target.rotation;
                transform.local_scale = target.scale;
            }
        }
    }

    void GizmoDrag::BeginDrag(Scene::Scene& scene, std::vector<GizmoTarget>& targets,
                              const Matrix4x4& gizmo_start_matrix, GizmoTool tool, GizmoSpace space,
                              const SendFunction& send)
    {
        ++this->session;
        this->dragging = true;
        this->gizmo_start = gizmo_start_matrix;
        this->gizmo_start_inverse = Inverse(gizmo_start_matrix);
        this->gizmo_current = gizmo_start_matrix;

        GizmoBegin begin;
        begin.session = this->session;
        begin.tool = tool;
        begin.space = space;
        begin.entities.reserve(targets.size());
        for (GizmoTarget& target : targets)
        {
            const auto entity = scene.FindEntity(target.guid);
            Check(entity.has_value(), "ギズモの対象のエンティティが、ドラッグの開始で見つからない");
            const auto& transform = entity->Read<Scene::Transform>();
            target.start_position = transform.local_position;
            target.start_rotation = transform.local_rotation;
            target.start_scale = transform.local_scale;
            target.position = target.start_position;
            target.rotation = target.start_rotation;
            target.scale = target.start_scale;
            target.last_position = target.start_position;
            target.last_rotation = target.start_rotation;
            target.last_scale = target.start_scale;
            target.parent_inverse = Matrix4x4{};
            if (entity->Has<Scene::Parent>())
            {
                if (const auto parent = scene.FindEntity(entity->Read<Scene::Parent>().parent))
                {
                    // UI は、自分と親の両方に Canvas の倍率が掛かった行列で割る（倍率が消える）。
                    target.parent_inverse = Inverse(target.is_ui ? GizmoTargets::GetUiWorld(scene, *parent)
                                                                 : GizmoTargets::GetWorld(scene, *parent));
                }
            }
            begin.entities.push_back(
                MakeState(target.guid, target.start_position, target.start_rotation, target.start_scale));
        }
        SendEnvelope(send, MakeEnvelope(begin));
    }

    void GizmoDrag::ApplyDrag(Scene::Scene& scene, std::vector<GizmoTarget>& targets, GizmoTool tool) const
    {
        // ドラッグの開始のギズモから今のギズモへの変換を、世界で全員に掛ける。
        const Matrix4x4 delta = Multiply(this->gizmo_start_inverse, this->gizmo_current);
        for (GizmoTarget& target : targets)
        {
            const auto entity = scene.FindEntity(target.guid);
            if (!entity || !entity->Has<Scene::Transform>())
            {
                continue;
            }
            const Matrix4x4 world = Multiply(target.world, delta);
            const Matrix4x4 local = Multiply(world, target.parent_inverse);
            DirectX::XMVECTOR local_scale;
            DirectX::XMVECTOR local_rotation;
            DirectX::XMVECTOR local_position;
            if (!DirectX::XMMatrixDecompose(&local_scale, &local_rotation, &local_position, Load(local)))
            {
                continue;
            }
            // UI の位置は Rect Transform が決める。回転と拡大は、ギズモの位置によらない。
            if (!target.is_ui)
            {
                target.position = ToVector3(local_position);
            }
            if (tool == GizmoTool::Rotate)
            {
                Quaternion rotation = ToQuaternion(local_rotation);
                // q と -q は同じ回転。開始の値に近いほうにそろえる。
                const float similarity = rotation.x * target.start_rotation.x + rotation.y * target.start_rotation.y +
                                         rotation.z * target.start_rotation.z + rotation.w * target.start_rotation.w;
                if (similarity < 0.0f)
                {
                    rotation = {-rotation.x, -rotation.y, -rotation.z, -rotation.w};
                }
                target.rotation = rotation;
            }
            else if (tool == GizmoTool::Scale)
            {
                target.scale = ToVector3(local_scale);
            }
        }
        WriteTransforms(scene, targets);
    }

    void GizmoDrag::SendState(std::vector<GizmoTarget>& targets, bool end, const SendFunction& send) const
    {
        // 値が変わっていなければ、Update は送らない（End は、いつも送る）。
        bool changed = false;
        for (const GizmoTarget& target : targets)
        {
            if (!Same(target.position, target.last_position) || !Same(target.rotation, target.last_rotation) ||
                !Same(target.scale, target.last_scale))
            {
                changed = true;
                break;
            }
        }
        if (!changed && !end)
        {
            return;
        }
        std::vector<GizmoEntityState> states;
        states.reserve(targets.size());
        for (GizmoTarget& target : targets)
        {
            states.push_back(MakeState(target.guid, target.position, target.rotation, target.scale));
            target.last_position = target.position;
            target.last_rotation = target.rotation;
            target.last_scale = target.scale;
        }
        if (end)
        {
            SendEnvelope(send, MakeEnvelope(GizmoEnd{.session = this->session, .entities = std::move(states)}));
        }
        else
        {
            SendEnvelope(send, MakeEnvelope(GizmoUpdate{.session = this->session, .entities = std::move(states)}));
        }
    }

    void GizmoDrag::CancelDrag(Scene::Scene& scene, std::vector<GizmoTarget>& targets, const SendFunction& send)
    {
        for (GizmoTarget& target : targets)
        {
            target.position = target.start_position;
            target.rotation = target.start_rotation;
            target.scale = target.start_scale;
        }
        WriteTransforms(scene, targets);
        SendEnvelope(send, MakeEnvelope(GizmoCancel{.session = this->session}));
        this->dragging = false;
        targets.clear();
    }
}
