#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "Core/Guid.h"
#include "Core/Input.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/SelectionBounds.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine::EditorLink
{
    // ギズモの軸の画面上の位置（QueryGizmo の答え）。座標は、ビューの物理ピクセル（左上が原点）。
    struct GizmoScreenPoints
    {
        bool visible = false;
        Float2 center;
        // X、Y、Z の順。軸の上の、つかめる位置（軸の長さの AXIS_GRAB_FRACTION のところ）。
        Float2 axes[3];
    };

    // グリッドスナップの刻み（FR-PLC-04、Q-PLC-02）。move はメートル、rotate は度、scale は拡大の倍率。
    struct SnapSettings
    {
        float move = 0.25f;
        float rotate = 15.0f;
        float scale = 0.1f;
    };

    // Move / Rotate / Scale のギズモの操作（FR-SV-05。D-ENG-52、D-EDT-10、Q-EDT-14、Q-VP-06）。
    // ImGuizmo（RenderPipeline がビルドする）を、ビューポートの ImGui のフレームの中で動かし、ドラッグを Transform
    // に反映する。
    //
    // 選択（SetSelection）と SetTool（Move / Rotate / Scale、Local / Global、Pivot / Center）で、ギズモの行列を決める。
    // Pivot は主の選択の位置、Center
    // は選択物の箱（ComputeSelectionBounds）の中心。ほかの選択の子孫になっているエンティティは、
    // 動かさない（親が動けば、子はワールドで一緒に動くため）。
    //
    // ドラッグが始まると GizmoBegin{session, tool, space, entities}（開始のローカル
    // Transform）を送る。ドラッグ中は、ランタイムが 先に Transform を動かして見せ、GizmoUpdate（ローカル Transform
    // の絶対値）を 1 フレームに 1 回まで送る。離したら GizmoEnd。
    // Esc、フォーカスを失う（Reset）、ツールか選択の変更は、開始の値に戻して GizmoCancel を送る。エディタが 1 回の Undo
    // にする。
    // グリッドスナップ（FR-PLC-04）: Ctrl を押しながらのドラッグで、ImGuizmo の snap に今のツールの刻みを渡す。
    // 刻みは SetViewOptions で受けた SnapSettings。Ctrl の状態は、HandleInput で受ける入力の ctrl（最後に受けた値）。
    // 押していなければ渡さない。値を丸める処理は、ImGuizmo の外に持たない（D-EDT-12）。
    // 拡大は、始めの拡大に対する倍率が刻みの倍数になる（始めの拡大が 1 のときは、動いた量が刻みの倍数）。
    // ドラッグ中のマウスのキャプチャは、描画先のウィンドウ（Core/Window）が、ボタンを押しているあいだ行う（Q-VP-06）。
    //
    // 入力は HandleInput でためて、フレームの先頭の BeforeFrame で ImGui の io
    // へ渡す。毎フレームの処理（Draw）は、ドラッグが
    // 始まっていない定常状態で、ヒープを確保しない（D-ENG-37。ドラッグ中のメッセージの組み立ては確保する）。
    // メインスレッドだけが使う。
    class GizmoController final : public RenderPipeline::IImGuiClient
    {
      public:
        using SendFunction = std::function<void(const Envelope&)>;
        using SceneFunction = std::function<Scene::Scene&()>;

        // QueryGizmo が返す、軸の上の位置（軸の長さに対する割合。ImGuizmo の軸の当たりは 0.1 から 1.0）。
        static constexpr float AXIS_GRAB_FRACTION = 0.8f;
        // ImGuizmo の、軸の当たりの太さ（ピクセル）。IsOverHandle もこれを使う。
        static constexpr float HANDLE_RADIUS_PIXELS = 12.0f;

        // ギズモの 1 単位が、世界でどれだけの長さか（ImGuizmo の mScreenFactor と同じ式:
        // カメラの右向きの単位ベクトルが、 画面の（縦横比を補正した）クリップ空間で、0.1
        // の長さに見える大きさ）。軸の先と、回転の輪の位置を求めるのに使う。
        [[nodiscard]] static float ComputeScreenFactor(const RenderPipeline::Camera& camera, uint32_t width,
                                                       uint32_t height, const Float3& position);

        // scene は、そのときの Scene を返す（Scene が入れ替わるため、持ち続けない）。mesh_bounds は、Center
        // の箱に使う。
        GizmoController(SendFunction send, SceneFunction scene, MeshBoundsFunction mesh_bounds = {});
        ~GizmoController() override;
        GizmoController(const GizmoController&) = delete;
        GizmoController& operator=(const GizmoController&) = delete;

        void SetTool(GizmoTool tool, GizmoPivot pivot, GizmoSpace space);
        // スナップの刻み。0 以下と有限でない値は、既定値に戻す（ImGuizmo は 0 以下の刻みではスナップしない）。
        void SetSnap(const SnapSettings& snap);
        [[nodiscard]] const SnapSettings& GetSnap() const noexcept
        {
            return this->snap;
        }
        // primary は、Pivot のときにギズモを置く主の選択。無い、または選択の外なら、最初のエンティティ。
        void SetSelection(std::span<const Guid> selection, const std::optional<Guid>& primary);

        // SetTool、SetSelection、SetViewOptions（刻みだけを使う）、QueryGizmo（camera と大きさで答えを作って送る）
        // は、処理して true。ほかは何もせず false。
        bool HandleMessage(const Envelope& envelope, const RenderPipeline::Camera& camera, uint32_t width,
                           uint32_t height);

        // 入力 1 件（InputQueue から取り出したもの）。左ボタンとマウスの位置を ImGui へ渡すためにためる。
        void HandleInput(const InputEvent& event);

        // 入力 1
        // 件が、ギズモの操作の一部で、クリック選択（Picking）に渡さないものか。ギズモの上で押した左ボタンと、その
        // ボタンを離す入力（ドラッグが始まらなくても）が対象。Alt を押しているときは、カメラの回転なので対象にしない。
        [[nodiscard]] bool ConsumesForPicking(const InputEvent& event, const RenderPipeline::Camera& camera,
                                              uint32_t width, uint32_t height);

        // 画面の点（物理ピクセル）が、ギズモのつかめる所（軸、中心の四角、平面、回転の輪）の上か。
        [[nodiscard]] bool IsOverHandle(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height, float x,
                                        float y);

        // ギズモの中心と軸の画面位置。ドラッグ中は、ドラッグ中のギズモの位置。
        [[nodiscard]] GizmoScreenPoints GetScreenPoints(const RenderPipeline::Camera& camera, uint32_t width,
                                                        uint32_t height);

        [[nodiscard]] bool IsDragging() const noexcept
        {
            return this->dragging;
        }
        // 今のドラッグ（なければ、最後のドラッグ）の番号。1 から。
        [[nodiscard]] int32_t GetSession() const noexcept
        {
            return this->session;
        }

        // IImGuiClient。BeforeFrame は ImGui のフレームの前、Draw はフレームの中。
        void BeforeFrame(uint32_t width, uint32_t height) override;
        void Draw(const RenderPipeline::RenderScene& scene, uint32_t width, uint32_t height) override;

        // Draw の本体。ImGui のフレームの中で呼ぶ（テストは、描画なしの ImGui の文脈で直接呼ぶ）。
        void DrawGizmo(const RenderPipeline::Camera& camera, uint32_t width, uint32_t height);

      private:
        // ドラッグの対象 1 つ。
        struct Target
        {
            Guid guid;
            // 今のワールド行列（ドラッグが始まるまでは、毎フレーム読み直す。始まったら開始の値）。
            Matrix4x4 world;
            // 親のワールド行列の逆（根は単位）。ドラッグの開始に決める。
            Matrix4x4 parent_inverse;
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

        // 選択から、ドラッグの対象（ほかの選択の子孫でないもの）を集める。1 つも無ければ false。
        [[nodiscard]] bool CollectTargets(Scene::Scene& scene);
        // 対象（targets）から、ギズモの行列（Pivot か Center の位置と、Local のときの向き）を作る。
        [[nodiscard]] Matrix4x4 ComputeGizmoMatrix(Scene::Scene& scene);
        // 今のギズモの行列。出ていなければ false（Hand ツール、対象が無い）。
        [[nodiscard]] bool PrepareGizmo(Matrix4x4& gizmo);
        void BeginDrag(Scene::Scene& scene, const Matrix4x4& gizmo_start);
        void ApplyDrag(Scene::Scene& scene);
        void CancelDrag(Scene::Scene& scene);
        // 値が変わっていれば GizmoUpdate、end なら GizmoEnd を送る。
        void SendState(bool end);
        void WriteTransforms(Scene::Scene& scene);
        void RequestCancel();
        [[nodiscard]] bool UsesLocalAxes() const noexcept;
        void SendEnvelope(const Envelope& envelope) const;

        SendFunction send;
        SceneFunction get_scene;
        MeshBoundsFunction mesh_bounds;

        GizmoTool tool = GizmoTool::Move;
        GizmoPivot pivot = GizmoPivot::Pivot;
        GizmoSpace space = GizmoSpace::Global;
        SnapSettings snap;
        // 最後に受けた入力の Ctrl の状態（Reset で false）。
        bool ctrl_down = false;
        std::vector<Guid> selection;
        std::optional<Guid> primary;
        // 選択が変わった、ツールが変わった。Center の箱を求め直す。
        bool selection_dirty = true;

        std::vector<InputEvent> pending_input;
        // ImGui に左ボタンの押下を渡したか（離すまで、位置と一緒に渡す）。
        bool left_down_fed = false;
        // 押した左ボタンが、ギズモの上だったか（Picking に渡さない）。
        bool press_on_gizmo = false;
        bool cancel_requested = false;
        // 取りやめたあとに、ImGui のボタンを離した扱いにする（ImGuizmo の操作を終えるため）。
        bool force_release = false;
        // 取りやめたドラッグが、ImGuizmo の側で終わるまで、新しいドラッグを始めない。
        bool ignore_using = false;
        // 取りやめたドラッグの ImGuizmo
        // の状態（使用中の印）を、次のフレームで消す（ツールを変えたときに、別の操作が残らない）。
        bool reset_imguizmo = false;

        std::vector<Target> targets;
        // Center の箱の中心のキャッシュ（メッシュの頂点を毎フレーム調べないため）。
        bool center_valid = false;
        Float3 center_cache;
        std::vector<Matrix4x4> center_cache_worlds;

        bool dragging = false;
        int32_t session = 0;
        Matrix4x4 gizmo_start;
        Matrix4x4 gizmo_start_inverse;
        Matrix4x4 gizmo_current;
    };
}
