#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/SelectionBounds.h"

namespace SDEngine::Scene
{
    class Entity;
    class Scene;
}

namespace SDEngine::EditorLink
{
    // ドラッグの対象 1 つ。
    struct GizmoTarget
    {
        Guid guid;
        // 今のワールド行列（ドラッグが始まるまでは、毎フレーム読み直す。始まったら開始の値）。
        Matrix4x4 world;
        // 親のワールド行列の逆（根は単位）。ドラッグの開始に決める。
        Matrix4x4 parent_inverse;
        // UI（配置を持つエンティティ）。world は UI の行列で、ドラッグで位置を変えない。
        // 根の World Space の Canvas は、Transform がそのまま置き場所なので、UI にせず 3D の物として扱う。
        bool is_ui = false;
        // World Space の Canvas の下の UI。world は Canvas の実際の位置の行列で、板の平面（z = 0）に寄せない。
        bool is_world_ui = false;
        // ドラッグの開始のローカル Transform。
        Vector3 start_position;
        Quaternion start_rotation;
        Vector3 start_scale{1.0f, 1.0f, 1.0f};
        // 今のローカル Transform（Scene に書く値）。
        Vector3 position;
        Quaternion rotation;
        Vector3 scale{1.0f, 1.0f, 1.0f};
        // 最後に送ったローカル Transform。
        Vector3 last_position;
        Quaternion last_rotation;
        Vector3 last_scale{1.0f, 1.0f, 1.0f};
    };

    // ドラッグの対象の収集と、ギズモの行列（GizmoController の部品）。
    // 道具の状態（選択、主の選択、Pivot、軸の向き）は、GizmoController が引数で渡す。
    struct GizmoTargets
    {
        // ワールド行列。LocalToWorld が無ければ、Transform を親へたどって求める（システムが回る前）。
        [[nodiscard]] static Matrix4x4 GetWorld(Scene::Scene& scene, const Scene::Entity& entity, int32_t depth = 0);
        // Scene View の板の上の行列（左下が原点の px）。配置があれば、その行列に Canvas の倍率を掛ける。
        // World Space の Canvas の下では、Canvas の実際の位置の行列も掛ける。
        // 無ければ、Transform を親へたどって、UI の配置と同じ積み方で求める。
        // LocalToWorld を使わないのは、UI の位置が Rect Transform から決まり、LocalToWorld に入らないため。
        [[nodiscard]] static Matrix4x4 GetUiWorld(Scene::Scene& scene, const Scene::Entity& entity, int32_t depth = 0);

        // 根の World Space の Canvas か（自分が根の Canvas で、UiWorldCanvas を持つ）。
        [[nodiscard]] static bool IsWorldRootCanvas(const Scene::Entity& entity);

        // 選択から、ドラッグの対象（ほかの選択の子孫でないもの）を集める。1 つも無ければ false。
        [[nodiscard]] bool CollectTargets(Scene::Scene& scene, std::span<const Guid> selection);
        // 対象（targets）から、ギズモの行列（Pivot か Center の位置と、local_axes のときの向き）を作る。
        // Center の箱を求め直したら、selection_dirty を false にする。
        [[nodiscard]] Matrix4x4 ComputeGizmoMatrix(Scene::Scene& scene, std::span<const Guid> selection,
                                                   const std::optional<Guid>& primary, GizmoPivot pivot,
                                                   bool local_axes, bool& selection_dirty,
                                                   const MeshBoundsFunction& mesh_bounds);

        std::vector<GizmoTarget> targets;
        // Center の箱の中心のキャッシュ（メッシュの頂点を毎フレーム調べないため）。
        bool center_valid = false;
        Float3 center_cache;
        std::vector<Matrix4x4> center_cache_worlds;
    };
}
