#include "pch.h"

#include "EditorLink/GizmoController.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <DirectXMath.h>
#include <imgui.h>
#include <ImGuizmo.h>

#include "Core/Assert.h"
#include "Scene/Entity.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // Windows の仮想キーコードの Esc。
        constexpr int32_t KEY_ESCAPE = 0x1B;
        // ImGuizmo の、軸の当たりの始まり（軸の長さに対する割合）と、平面の四角の範囲（ImGuizmo.cpp の値）。
        constexpr float AXIS_HIT_START = 0.1f;
        constexpr float PLANE_QUAD_MIN = 0.5f;
        constexpr float PLANE_QUAD_MAX = 0.8f;
        // 回転の輪の半径（ギズモの大きさに対する割合）と、画面に向く輪の大きさ（画面の高さに対する割合）。
        constexpr float ROTATION_RING_FACTOR = 1.2f;
        constexpr float SCREEN_RING_HEIGHT_FACTOR = 0.06f;
        constexpr float CENTER_SQUARE_HALF_PIXELS = 10.0f;
        constexpr float RING_HIT_PIXELS = 8.0f;
        // ギズモの大きさ（クリップ空間の長さ。ImGuizmo の既定の mGizmoSizeClipSpace）。
        constexpr float GIZMO_SIZE_CLIP_SPACE = 0.1f;
        constexpr size_t MAX_PENDING_INPUT = 4096;
        constexpr size_t RESERVED_TARGETS = 64;

        DirectX::XMMATRIX Load(const Matrix4x4& matrix)
        {
            DirectX::XMFLOAT4X4 stored;
            std::memcpy(&stored, &matrix, sizeof(stored));
            return DirectX::XMLoadFloat4x4(&stored);
        }

        Matrix4x4 Store(DirectX::FXMMATRIX matrix)
        {
            DirectX::XMFLOAT4X4 stored;
            DirectX::XMStoreFloat4x4(&stored, matrix);
            Matrix4x4 result;
            std::memcpy(&result, &stored, sizeof(result));
            return result;
        }

        Matrix4x4 Inverse(const Matrix4x4& matrix)
        {
            return Store(DirectX::XMMatrixInverse(nullptr, Load(matrix)));
        }

        Matrix4x4 FromXm(const DirectX::XMFLOAT4X4& matrix)
        {
            Matrix4x4 result;
            std::memcpy(&result, &matrix, sizeof(result));
            return result;
        }

        Float3 Row(const Matrix4x4& matrix, int32_t row)
        {
            return {matrix.m[row][0], matrix.m[row][1], matrix.m[row][2]};
        }

        Float3 Add(const Float3& a, const Float3& b)
        {
            return {a.x + b.x, a.y + b.y, a.z + b.z};
        }
        Float3 Subtract(const Float3& a, const Float3& b)
        {
            return {a.x - b.x, a.y - b.y, a.z - b.z};
        }
        Float3 Scale(const Float3& a, float s)
        {
            return {a.x * s, a.y * s, a.z * s};
        }
        float Dot(const Float3& a, const Float3& b)
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }
        float Length(const Float3& a)
        {
            return std::sqrt(Dot(a, a));
        }
        Float3 Normalized(const Float3& a)
        {
            const float length = Length(a);
            return length > 1e-12f ? Scale(a, 1.0f / length) : Float3{0, 0, 0};
        }

        // 回転の向きだけを取り出した行列（行を正規化する）。無効な行は、単位の軸にする。
        Matrix4x4 MakeGizmoMatrix(const Float3& position, const Matrix4x4* orientation)
        {
            Matrix4x4 result;
            if (orientation != nullptr)
            {
                for (int32_t row = 0; row < 3; ++row)
                {
                    Float3 axis = Normalized(Row(*orientation, row));
                    if (Length(axis) < 0.5f)
                    {
                        axis = {row == 0 ? 1.0f : 0.0f, row == 1 ? 1.0f : 0.0f, row == 2 ? 1.0f : 0.0f};
                    }
                    result.m[row][0] = axis.x;
                    result.m[row][1] = axis.y;
                    result.m[row][2] = axis.z;
                }
            }
            result.m[3][0] = position.x;
            result.m[3][1] = position.y;
            result.m[3][2] = position.z;
            return result;
        }

        // クリップ空間の座標（w で割る）。w が 0 に近いときは割らない（ImGuizmo と同じ）。
        struct Clip
        {
            float x = 0;
            float y = 0;
            float w = 0;
        };

        Clip ToClip(const Matrix4x4& view_projection, const Float3& world)
        {
            const auto& m = view_projection.m;
            Clip clip;
            clip.x = world.x * m[0][0] + world.y * m[1][0] + world.z * m[2][0] + m[3][0];
            clip.y = world.x * m[0][1] + world.y * m[1][1] + world.z * m[2][1] + m[3][1];
            clip.w = world.x * m[0][3] + world.y * m[1][3] + world.z * m[2][3] + m[3][3];
            return clip;
        }

        // 世界の点の画面の座標（物理ピクセル。左上が原点）。カメラの後ろ（w <= 0）は false。
        bool ToScreen(const Matrix4x4& view_projection, uint32_t width, uint32_t height, const Float3& world,
                      Float2& screen)
        {
            const Clip clip = ToClip(view_projection, world);
            if (clip.w <= 1e-6f)
            {
                return false;
            }
            screen.x = (clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(width);
            screen.y = (0.5f - clip.y / clip.w * 0.5f) * static_cast<float>(height);
            return true;
        }

        float DistanceToSegment(const Float2& point, const Float2& a, const Float2& b)
        {
            const float abx = b.x - a.x;
            const float aby = b.y - a.y;
            const float length_squared = abx * abx + aby * aby;
            float t = 0.0f;
            if (length_squared > 1e-12f)
            {
                t = std::clamp(((point.x - a.x) * abx + (point.y - a.y) * aby) / length_squared, 0.0f, 1.0f);
            }
            const float dx = point.x - (a.x + abx * t);
            const float dy = point.y - (a.y + aby * t);
            return std::sqrt(dx * dx + dy * dy);
        }

        // ワールド行列。LocalToWorld が無ければ、Transform を親へたどって求める（システムが回る前）。
        Matrix4x4 GetWorld(Scene::Scene& scene, const Scene::Entity& entity, int32_t depth = 0)
        {
            if (entity.Has<Scene::LocalToWorld>())
            {
                return FromXm(entity.Read<Scene::LocalToWorld>().matrix);
            }
            Matrix4x4 local;
            if (entity.Has<Scene::Transform>())
            {
                const auto& transform = entity.Read<Scene::Transform>();
                local = FromXm(Scene::ComposeLocalMatrix(transform.local_scale, transform.local_rotation,
                                                         transform.local_position));
            }
            if (depth < 64 && entity.Has<Scene::Parent>())
            {
                if (const auto parent = scene.FindEntity(entity.Read<Scene::Parent>().parent))
                {
                    return Multiply(local, GetWorld(scene, *parent, depth + 1));
                }
            }
            return local;
        }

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
    }

    float GizmoController::ComputeScreenFactor(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height,
                                               const Float3& position)
    {
        if (width == 0 || height == 0)
        {
            return 1.0f;
        }
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view_projection = camera.GetViewProjectionMatrix(aspect);
        const Matrix4x4 rotation = MakeRotation(camera.rotation);
        const Float3 right = Row(rotation, 0);
        Clip start = ToClip(view_projection, position);
        Clip end = ToClip(view_projection, Add(position, right));
        const auto divide = [](Clip& clip) {
            if (std::abs(clip.w) > FLT_EPSILON)
            {
                clip.x /= clip.w;
                clip.y /= clip.w;
            }
        };
        divide(start);
        divide(end);
        float dx = end.x - start.x;
        float dy = end.y - start.y;
        if (aspect < 1.0f)
        {
            dx *= aspect;
        }
        else
        {
            dy /= aspect;
        }
        const float length = std::sqrt(dx * dx + dy * dy);
        return length > 1e-12f ? GIZMO_SIZE_CLIP_SPACE / length : 1.0f;
    }

    GizmoController::GizmoController(SendFunction send_, SceneFunction scene_, MeshBoundsFunction mesh_bounds_)
        : send(std::move(send_)), get_scene(std::move(scene_)), mesh_bounds(std::move(mesh_bounds_))
    {
        this->pending_input.reserve(256);
        this->targets.reserve(RESERVED_TARGETS);
        this->center_cache_worlds.reserve(RESERVED_TARGETS);
        this->selection.reserve(RESERVED_TARGETS);
    }

    GizmoController::~GizmoController() = default;

    void GizmoController::SetSnap(const SnapSettings& new_snap)
    {
        const SnapSettings defaults;
        const auto valid = [](float step, float fallback) {
            return std::isfinite(step) && step > 0.0f ? step : fallback;
        };
        this->snap = {.move = valid(new_snap.move, defaults.move),
                      .rotate = valid(new_snap.rotate, defaults.rotate),
                      .scale = valid(new_snap.scale, defaults.scale)};
    }

    void GizmoController::SetTool(GizmoTool new_tool, GizmoPivot new_pivot, GizmoSpace new_space)
    {
        if (new_tool == this->tool && new_pivot == this->pivot && new_space == this->space)
        {
            return;
        }
        this->tool = new_tool;
        this->pivot = new_pivot;
        this->space = new_space;
        this->selection_dirty = true;
        // ドラッグの途中で変わったら、取りやめる（次のフレームで開始の値に戻す）。
        this->RequestCancel();
    }

    void GizmoController::SetSelection(std::span<const Guid> new_selection, const std::optional<Guid>& new_primary)
    {
        const bool same = std::ranges::equal(this->selection, new_selection) && this->primary == new_primary;
        if (same)
        {
            return;
        }
        this->selection.assign(new_selection.begin(), new_selection.end());
        this->primary = new_primary;
        this->selection_dirty = true;
        this->RequestCancel();
    }

    void GizmoController::RequestCancel()
    {
        if (this->dragging)
        {
            this->cancel_requested = true;
        }
    }

    bool GizmoController::HandleMessage(const Envelope& envelope, const RenderPipeline::Camera& camera, uint32_t width,
                                        uint32_t height)
    {
        if (envelope.type == EditorLink::SetTool::TYPE_NAME)
        {
            if (const auto message = ReadMessage<EditorLink::SetTool>(envelope))
            {
                this->SetTool(message->tool, message->pivot, message->space);
            }
            return true;
        }
        if (envelope.type == EditorLink::SetViewOptions::TYPE_NAME)
        {
            // カメラの速度などは ViewCameraService が受ける。ここは刻みだけを使う。
            if (const auto message = ReadMessage<EditorLink::SetViewOptions>(envelope);
                message && message->view_id == SCENE_VIEW_ID)
            {
                this->SetSnap(
                    {.move = message->snap.move, .rotate = message->snap.rotate, .scale = message->snap.scale});
            }
            return true;
        }
        if (envelope.type == EditorLink::SetSelection::TYPE_NAME)
        {
            if (const auto message = ReadMessage<EditorLink::SetSelection>(envelope))
            {
                std::vector<Guid> guids;
                guids.reserve(message->ids.size());
                for (const std::string& id : message->ids)
                {
                    if (const auto guid = Guid::Parse(id))
                    {
                        guids.push_back(*guid);
                    }
                }
                this->SetSelection(guids, Guid::Parse(message->primary));
            }
            return true;
        }
        if (envelope.type == QueryGizmo::TYPE_NAME)
        {
            const GizmoScreenPoints points = this->GetScreenPoints(camera, width, height);
            QueryGizmoResult result;
            result.visible = points.visible;
            result.center = {points.center.x, points.center.y};
            result.x_axis = {points.axes[0].x, points.axes[0].y};
            result.y_axis = {points.axes[1].x, points.axes[1].y};
            result.z_axis = {points.axes[2].x, points.axes[2].y};
            Envelope response = MakeEnvelope(result);
            response.corr = envelope.corr;
            response.ok = true;
            this->SendEnvelope(response);
            return true;
        }
        return false;
    }

    void GizmoController::HandleInput(const InputEvent& event)
    {
        switch (event.type)
        {
        case InputEventType::MouseMove:
        case InputEventType::MouseDown:
        case InputEventType::MouseUp:
        case InputEventType::KeyDown:
        case InputEventType::KeyUp:
        case InputEventType::Reset:
            break;
        default:
            return;
        }
        if (this->pending_input.size() >= MAX_PENDING_INPUT)
        {
            // ImGui のフレームが来ない（描かない）あいだにたまり続けないように、古いものを捨てる。
            this->pending_input.clear();
        }
        this->pending_input.push_back(event);
    }

    void GizmoController::BeforeFrame(uint32_t, uint32_t)
    {
        ImGuiIO& io = ImGui::GetIO();
        if (this->force_release)
        {
            // 取りやめたドラッグを、ImGuizmo の側でも終える。
            io.AddMouseButtonEvent(0, false);
            this->left_down_fed = false;
            this->force_release = false;
        }
        for (const InputEvent& event : this->pending_input)
        {
            // Ctrl の状態は、その入力の時点のもの（Reset は、押している状態をすべて捨てる）。
            this->ctrl_down = event.type != InputEventType::Reset && event.ctrl;
            switch (event.type)
            {
            case InputEventType::MouseMove:
                io.AddMousePosEvent(event.x, event.y);
                break;
            case InputEventType::MouseDown:
                if (event.button == MouseButton::Left && !event.alt)
                {
                    io.AddMousePosEvent(event.x, event.y);
                    io.AddMouseButtonEvent(0, true);
                    this->left_down_fed = true;
                }
                break;
            case InputEventType::MouseUp:
                if (event.button == MouseButton::Left && this->left_down_fed)
                {
                    io.AddMousePosEvent(event.x, event.y);
                    io.AddMouseButtonEvent(0, false);
                    this->left_down_fed = false;
                }
                break;
            case InputEventType::KeyDown:
                if (event.key == KEY_ESCAPE && this->dragging)
                {
                    this->cancel_requested = true;
                }
                break;
            case InputEventType::Reset:
                // フォーカスを失った。押したままのボタンを離し、ドラッグ中なら取りやめる。
                if (this->left_down_fed)
                {
                    io.AddMouseButtonEvent(0, false);
                    this->left_down_fed = false;
                }
                this->RequestCancel();
                break;
            default:
                break;
            }
        }
        this->pending_input.clear();
    }

    void GizmoController::Draw(const RenderPipeline::RenderScene& scene, uint32_t width, uint32_t height)
    {
        if (!scene.camera)
        {
            return;
        }
        this->DrawGizmo(scene.camera->camera, width, height);
    }

    bool GizmoController::UsesLocalAxes() const noexcept
    {
        // 拡大縮小は、ImGuizmo が常に Local で動く（Global だと、斜めの行列が歪むため）。
        return this->space == GizmoSpace::Local || this->tool == GizmoTool::Scale;
    }

    bool GizmoController::CollectTargets(Scene::Scene& scene)
    {
        this->targets.clear();
        for (const Guid& guid : this->selection)
        {
            auto entity = scene.FindEntity(guid);
            if (!entity || !entity->Has<Scene::Transform>())
            {
                continue;
            }
            // ほかの選択の子孫は動かさない（親が動けば、ワールドで一緒に動く）。
            bool has_selected_ancestor = false;
            Scene::Entity current = *entity;
            for (int32_t depth = 0; depth < 64 && current.Has<Scene::Parent>(); ++depth)
            {
                const Guid parent_guid = current.Read<Scene::Parent>().parent;
                if (std::ranges::find(this->selection, parent_guid) != this->selection.end())
                {
                    has_selected_ancestor = true;
                    break;
                }
                const auto parent = scene.FindEntity(parent_guid);
                if (!parent)
                {
                    break;
                }
                current = *parent;
            }
            if (has_selected_ancestor)
            {
                continue;
            }
            Target target;
            target.guid = guid;
            target.world = GetWorld(scene, *entity);
            this->targets.push_back(target);
        }
        return !this->targets.empty();
    }

    Matrix4x4 GizmoController::ComputeGizmoMatrix(Scene::Scene& scene)
    {
        // 主の選択（無い、または対象でないときは、最初の対象）。
        const Target* main_target = &this->targets.front();
        if (this->primary)
        {
            for (const Target& target : this->targets)
            {
                if (target.guid == *this->primary)
                {
                    main_target = &target;
                    break;
                }
            }
        }
        Float3 position = Row(main_target->world, 3);
        if (this->pivot == GizmoPivot::Center)
        {
            // 選択物の箱の中心。メッシュの頂点を毎フレーム調べないよう、選択と位置が変わるまで使い回す。
            bool valid = this->center_valid && !this->selection_dirty &&
                         this->center_cache_worlds.size() == this->targets.size();
            for (size_t index = 0; valid && index < this->targets.size(); ++index)
            {
                valid =
                    std::memcmp(&this->center_cache_worlds[index], &this->targets[index].world, sizeof(Matrix4x4)) == 0;
            }
            if (!valid)
            {
                const Bounds bounds = ComputeSelectionBounds(scene, this->selection, this->mesh_bounds);
                this->center_cache = bounds.IsEmpty() ? position
                                                      : Float3{(bounds.min.x + bounds.max.x) * 0.5f,
                                                               (bounds.min.y + bounds.max.y) * 0.5f,
                                                               (bounds.min.z + bounds.max.z) * 0.5f};
                this->center_cache_worlds.clear();
                for (const Target& target : this->targets)
                {
                    this->center_cache_worlds.push_back(target.world);
                }
                this->center_valid = true;
                this->selection_dirty = false;
            }
            position = this->center_cache;
        }
        return MakeGizmoMatrix(position, this->UsesLocalAxes() ? &main_target->world : nullptr);
    }

    void GizmoController::DrawGizmo(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0)
        {
            return;
        }
        Scene::Scene& scene = this->get_scene();
        const bool cancel = this->cancel_requested;
        this->cancel_requested = false;
        bool visible = this->tool != GizmoTool::Hand;
        if (this->dragging && (cancel || !visible))
        {
            this->CancelDrag(scene);
            visible = false;
        }
        else if (!this->dragging)
        {
            visible = visible && this->CollectTargets(scene);
        }

        ImGuizmo::BeginFrame();
        ImGuizmo::SetOrthographic(false);
        ImGuizmo::SetRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
        ImGuizmo::AllowAxisFlip(false);
        if (this->reset_imguizmo)
        {
            // 操作の種類を変えたあとは、前の操作を終える処理が走らない。使用中の印を、ここで消す。
            this->reset_imguizmo = false;
            ImGuizmo::Enable(false);
            ImGuizmo::Enable(true);
        }
        if (!visible)
        {
            return;
        }

        const ImGuizmo::OPERATION operation = this->tool == GizmoTool::Rotate  ? ImGuizmo::ROTATE
                                              : this->tool == GizmoTool::Scale ? ImGuizmo::SCALE
                                                                               : ImGuizmo::TRANSLATE;
        const ImGuizmo::MODE mode = this->space == GizmoSpace::Local ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
        const Matrix4x4 input = this->dragging ? this->gizmo_current : this->ComputeGizmoMatrix(scene);
        Matrix4x4 matrix = input;
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view = camera.GetViewMatrix();
        const Matrix4x4 projection = camera.GetProjectionMatrix(aspect);
        // グリッドスナップ（FR-PLC-04）: Ctrl を押しているあいだだけ、今のツールの刻みを渡す（スナップは ImGuizmo
        // の機能）。
        float snap_values[3] = {this->snap.move, this->snap.move, this->snap.move};
        if (this->tool == GizmoTool::Rotate)
        {
            snap_values[0] = snap_values[1] = snap_values[2] = this->snap.rotate;
        }
        else if (this->tool == GizmoTool::Scale)
        {
            snap_values[0] = snap_values[1] = snap_values[2] = this->snap.scale;
        }
        ImGuizmo::Manipulate(&view.m[0][0], &projection.m[0][0], operation, mode, &matrix.m[0][0], nullptr,
                             this->ctrl_down ? snap_values : nullptr);

        const bool using_now = ImGuizmo::IsUsing();
        if (this->ignore_using)
        {
            // 取りやめたドラッグが、ImGuizmo の側で終わるのを待つ。
            this->ignore_using = using_now;
            return;
        }
        if (!this->dragging && using_now)
        {
            this->BeginDrag(scene, input);
        }
        if (this->dragging)
        {
            this->gizmo_current = matrix;
            this->ApplyDrag(scene);
            this->SendState(!using_now);
            if (!using_now)
            {
                this->dragging = false;
                this->targets.clear();
            }
        }
    }

    void GizmoController::BeginDrag(Scene::Scene& scene, const Matrix4x4& gizmo_start_matrix)
    {
        ++this->session;
        this->dragging = true;
        this->gizmo_start = gizmo_start_matrix;
        this->gizmo_start_inverse = Inverse(gizmo_start_matrix);
        this->gizmo_current = gizmo_start_matrix;

        GizmoBegin begin;
        begin.session = this->session;
        begin.tool = this->tool;
        begin.space = this->space;
        begin.entities.reserve(this->targets.size());
        for (Target& target : this->targets)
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
                    target.parent_inverse = Inverse(GetWorld(scene, *parent));
                }
            }
            begin.entities.push_back(
                MakeState(target.guid, target.start_position, target.start_rotation, target.start_scale));
        }
        this->SendEnvelope(MakeEnvelope(begin));
    }

    void GizmoController::ApplyDrag(Scene::Scene& scene)
    {
        // ドラッグの開始のギズモから今のギズモへの変換を、世界で全員に掛ける。
        const Matrix4x4 delta = Multiply(this->gizmo_start_inverse, this->gizmo_current);
        for (Target& target : this->targets)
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
            target.position = ToVector3(local_position);
            if (this->tool == GizmoTool::Rotate)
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
            else if (this->tool == GizmoTool::Scale)
            {
                target.scale = ToVector3(local_scale);
            }
        }
        this->WriteTransforms(scene);
    }

    void GizmoController::WriteTransforms(Scene::Scene& scene)
    {
        for (const Target& target : this->targets)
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

    void GizmoController::SendState(bool end)
    {
        // 値が変わっていなければ、Update は送らない（End は、いつも送る）。
        bool changed = false;
        for (const Target& target : this->targets)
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
        states.reserve(this->targets.size());
        for (Target& target : this->targets)
        {
            states.push_back(MakeState(target.guid, target.position, target.rotation, target.scale));
            target.last_position = target.position;
            target.last_rotation = target.rotation;
            target.last_scale = target.scale;
        }
        if (end)
        {
            this->SendEnvelope(MakeEnvelope(GizmoEnd{.session = this->session, .entities = std::move(states)}));
        }
        else
        {
            this->SendEnvelope(MakeEnvelope(GizmoUpdate{.session = this->session, .entities = std::move(states)}));
        }
    }

    void GizmoController::CancelDrag(Scene::Scene& scene)
    {
        for (Target& target : this->targets)
        {
            target.position = target.start_position;
            target.rotation = target.start_rotation;
            target.scale = target.start_scale;
        }
        this->WriteTransforms(scene);
        this->SendEnvelope(MakeEnvelope(GizmoCancel{.session = this->session}));
        this->dragging = false;
        this->targets.clear();
        // マウスのボタンを離した扱いにして、ImGuizmo の操作を終える。実際のボタンを離すまでは、新しい操作を始めない。
        this->force_release = true;
        this->ignore_using = true;
        this->reset_imguizmo = true;
    }

    void GizmoController::SendEnvelope(const Envelope& envelope) const
    {
        if (this->send)
        {
            this->send(envelope);
        }
    }

    bool GizmoController::PrepareGizmo(Matrix4x4& gizmo)
    {
        if (this->tool == GizmoTool::Hand)
        {
            return false;
        }
        if (this->dragging)
        {
            gizmo = this->gizmo_current;
            return true;
        }
        Scene::Scene& scene = this->get_scene();
        if (!this->CollectTargets(scene))
        {
            return false;
        }
        gizmo = this->ComputeGizmoMatrix(scene);
        return true;
    }

    GizmoScreenPoints GizmoController::GetScreenPoints(const RenderPipeline::Camera& camera, uint32_t width,
                                                       uint32_t height)
    {
        GizmoScreenPoints points;
        Matrix4x4 gizmo;
        if (width == 0 || height == 0 || !this->PrepareGizmo(gizmo))
        {
            return points;
        }
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view_projection = camera.GetViewProjectionMatrix(aspect);
        const Float3 position = Row(gizmo, 3);
        if (!ToScreen(view_projection, width, height, position, points.center))
        {
            return points;
        }
        const float factor = ComputeScreenFactor(camera, width, height, position);
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            // Global の移動と回転は、世界の軸。ほかは、ギズモの行列の軸（拡大縮小は、いつも Local）。
            const Float3 direction = this->UsesLocalAxes() ? Normalized(Row(gizmo, axis))
                                                           : Float3{axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f,
                                                                    axis == 2 ? 1.0f : 0.0f};
            if (!ToScreen(view_projection, width, height, Add(position, Scale(direction, factor * AXIS_GRAB_FRACTION)),
                          points.axes[axis]))
            {
                return points;
            }
        }
        points.visible = true;
        return points;
    }

    bool GizmoController::IsOverHandle(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height, float x,
                                       float y)
    {
        Matrix4x4 gizmo;
        if (width == 0 || height == 0 || !this->PrepareGizmo(gizmo))
        {
            return false;
        }
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view_projection = camera.GetViewProjectionMatrix(aspect);
        const Float3 position = Row(gizmo, 3);
        Float2 center;
        if (!ToScreen(view_projection, width, height, position, center))
        {
            return false;
        }
        const Float2 mouse = {x, y};
        const float factor = ComputeScreenFactor(camera, width, height, position);
        Float3 axes[3];
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            axes[axis] = this->UsesLocalAxes()
                             ? Normalized(Row(gizmo, axis))
                             : Float3{axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f, axis == 2 ? 1.0f : 0.0f};
        }

        if (this->tool == GizmoTool::Rotate)
        {
            // 画面に向く輪。
            const float screen_distance = std::hypot(x - center.x, y - center.y);
            const float ring = SCREEN_RING_HEIGHT_FACTOR * static_cast<float>(height);
            if (std::abs(screen_distance - ring) < 4.0f)
            {
                return true;
            }
            // 軸ごとの輪。マウスの光線が輪の平面に当たる点を、輪の上の最も近い点（理想の位置）に寄せ、画面で近いか見る。
            float ray_origin[3];
            float ray_direction[3];
            const Matrix4x4 view = camera.GetViewMatrix();
            const Matrix4x4 projection = camera.GetProjectionMatrix(aspect);
            ImGuizmo::ComputeMouseRay(&view.m[0][0], &projection.m[0][0], ImVec2(x, y), ImVec2(0.0f, 0.0f),
                                      ImVec2(static_cast<float>(width), static_cast<float>(height)), ray_origin,
                                      ray_direction);
            const Float3 origin = {ray_origin[0], ray_origin[1], ray_origin[2]};
            const Float3 direction = {ray_direction[0], ray_direction[1], ray_direction[2]};
            const Float3 forward = Row(MakeRotation(camera.rotation), 2);
            const float center_depth = Dot(Subtract(position, camera.position), forward);
            for (int32_t axis = 0; axis < 3; ++axis)
            {
                const float denominator = Dot(direction, axes[axis]);
                if (std::abs(denominator) < FLT_EPSILON)
                {
                    continue;
                }
                const float t = Dot(Subtract(position, origin), axes[axis]) / denominator;
                const Float3 hit = Add(origin, Scale(direction, t));
                // 輪の手前の半分だけ（ImGuizmo と同じ）。
                if (std::abs(center_depth) - std::abs(Dot(Subtract(hit, camera.position), forward)) < -FLT_EPSILON)
                {
                    continue;
                }
                const Float3 offset = Normalized(Subtract(hit, position));
                Float2 ideal;
                if (ToScreen(view_projection, width, height,
                             Add(position, Scale(offset, factor * ROTATION_RING_FACTOR)), ideal) &&
                    std::hypot(ideal.x - x, ideal.y - y) < RING_HIT_PIXELS)
                {
                    return true;
                }
            }
            return false;
        }

        // 移動と拡大縮小。中心の四角、軸。
        if (std::abs(x - center.x) <= CENTER_SQUARE_HALF_PIXELS && std::abs(y - center.y) <= CENTER_SQUARE_HALF_PIXELS)
        {
            return true;
        }
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            Float2 from;
            Float2 to;
            if (ToScreen(view_projection, width, height, Add(position, Scale(axes[axis], factor * AXIS_HIT_START)),
                         from) &&
                ToScreen(view_projection, width, height, Add(position, Scale(axes[axis], factor)), to) &&
                DistanceToSegment(mouse, from, to) < HANDLE_RADIUS_PIXELS)
            {
                return true;
            }
        }
        if (this->tool != GizmoTool::Move)
        {
            return false;
        }
        // 移動の平面（軸 i に直角な平面の、四角）。
        float ray_origin[3];
        float ray_direction[3];
        const Matrix4x4 view = camera.GetViewMatrix();
        const Matrix4x4 projection = camera.GetProjectionMatrix(aspect);
        ImGuizmo::ComputeMouseRay(&view.m[0][0], &projection.m[0][0], ImVec2(x, y), ImVec2(0.0f, 0.0f),
                                  ImVec2(static_cast<float>(width), static_cast<float>(height)), ray_origin,
                                  ray_direction);
        const Float3 origin = {ray_origin[0], ray_origin[1], ray_origin[2]};
        const Float3 direction = {ray_direction[0], ray_direction[1], ray_direction[2]};
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            const float denominator = Dot(direction, axes[axis]);
            if (std::abs(denominator) < FLT_EPSILON)
            {
                continue;
            }
            const float t = Dot(Subtract(position, origin), axes[axis]) / denominator;
            const Float3 offset = Scale(Subtract(Add(origin, Scale(direction, t)), position), 1.0f / factor);
            const float dx = Dot(axes[(axis + 1) % 3], offset);
            const float dy = Dot(axes[(axis + 2) % 3], offset);
            if (dx >= PLANE_QUAD_MIN && dx <= PLANE_QUAD_MAX && dy >= PLANE_QUAD_MIN && dy <= PLANE_QUAD_MAX)
            {
                return true;
            }
        }
        return false;
    }

    bool GizmoController::ConsumesForPicking(const InputEvent& event, const RenderPipeline::Camera& camera,
                                             uint32_t width, uint32_t height)
    {
        if (event.type == InputEventType::Reset)
        {
            this->press_on_gizmo = false;
            return false;
        }
        if (event.button != MouseButton::Left)
        {
            return false;
        }
        if (event.type == InputEventType::MouseDown)
        {
            // Alt を押した左ボタンは、カメラの回転。
            this->press_on_gizmo = !event.alt && this->IsOverHandle(camera, width, height, event.x, event.y);
            return this->press_on_gizmo;
        }
        if (event.type == InputEventType::MouseUp)
        {
            const bool consumed = this->press_on_gizmo;
            this->press_on_gizmo = false;
            return consumed;
        }
        return false;
    }
}
