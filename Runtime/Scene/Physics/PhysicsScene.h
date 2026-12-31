#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

#include <DirectXMath.h>

#include "Asset/PhysicsManagerFile.h"
#include "Core/Guid.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Physics/PhysicsHierarchy.h"

namespace SDEngine::Scene
{
    class FixedStepClock;
    class Scene;

    enum class RigidbodyWarning : uint8_t
    {
        InvalidValue,
        KinematicVelocity
    };

    struct RigidbodyBody
    {
        Physics::BodyId id;
        // 世界の今の動き方。
        Physics::BodyMotion motion = Physics::BodyMotion::Dynamic;
    };

    // 体がまだ無いエンティティへの命令。次の刻みで体ができたら渡す。
    struct EarlyMotion
    {
        // 最後に書いたときの is_kinematic。
        bool is_kinematic = false;
        // AddForce と AddTorque の合計。
        Physics::BodyForces forces;
        // AddForceAtPosition の合計。重心がまだ決まらないので、angular は原点のまわりのモーメント。
        Physics::BodyForces point_forces;
        std::optional<Vector3> linear_velocity;
        std::optional<Vector3> angular_velocity;
        // Kinematic でないときの MovePosition と MoveRotation。すぐ移した先。
        std::optional<Vector3> placed_position;
        std::optional<Quaternion> placed_rotation;
        // Kinematic のときの MovePosition と MoveRotation。次の刻みの行き先。
        std::optional<Vector3> target_position;
        std::optional<Quaternion> target_rotation;
        bool is_asleep = false;
    };

    // 物理の世界 1 つと、エンティティと体の対応。Scene が 1 つ持ち、Scene と一緒に捨てる。
    // 毎刻み、階層の全体を回って世界と合わせる。部品の変更の知らせは使わない（Entity::Get は変わった型を教えず、
    // 親の変更は子に伝わらないため）。並びと表をメンバに持って使い回し、定常状態ではヒープを確保しない。
    class PhysicsScene
    {
      public:
        PhysicsScene();
        ~PhysicsScene();
        PhysicsScene(const PhysicsScene&) = delete;
        PhysicsScene& operator=(const PhysicsScene&) = delete;

        // 階層と世界を合わせ、1 刻み進め、動いた体を Transform に書く。
        // 使えない部品（0 以下の大きさ、数でない値など）は、その部品だけを使わず、部品ごとに 1 回だけ警告を出す。
        void Step(Scene& scene, const Asset::PhysicsManagerSettings& settings, float delta_seconds);

        // 補間する体の、このフレームに見せる姿勢を Transform に書く。補間する体の子孫の体も、ワールドの位置を
        // 保つように書き直す。刻みのないフレームも含めて、毎フレーム呼ぶ。
        void WriteDisplayPoses(const FixedStepClock& clock);

        // WriteDisplayPoses が書いた Transform を、最後の刻みの値に戻す。刻みごとに、FixedUpdate のコルーチンと
        // システムより先に呼ぶ。補間のずれを読んで書き戻す処理が、物理の結果を変えないようにするため。
        void RestoreStepPoses();

        // scene から GUID で引けなくなったエンティティの体と記録を消す。シーンを切り替えるときに、消してから作る
        // あいだに呼ぶ。次の刻みを待たずに消すので、同じ GUID で作り直したエンティティは、新しい体から始まる。
        void RemoveDestroyedBodies(Scene& scene);

        [[nodiscard]] Physics::PhysicsWorld& GetWorld();

        // Rigidbody のエンティティか、Rigidbody の無い Collider のエンティティの体。無ければ nullopt。
        // 祖先の Rigidbody にまとまった Collider のエンティティは、nullopt。
        [[nodiscard]] std::optional<Physics::BodyId> FindBody(const Guid& entity) const;

        // ここから下の公開の関数は、RigidbodyControl だけが使う。
        // Rigidbody の体だけを返す。Collider だけの体と、体がまだ無いときは nullopt。
        [[nodiscard]] std::optional<RigidbodyBody> FindRigidbody(const Guid& entity) const;
        // 体の動き方が is_kinematic と違えば、次の刻みを待たずに合わせる。FindRigidbody
        // が体を返すエンティティだけに使う。
        void SyncMotion(const Guid& entity, bool is_kinematic);
        // 行が無ければ nullptr。
        [[nodiscard]] const EarlyMotion* FindEarlyMotion(const Guid& entity) const;
        // 行が無ければ作る。行の is_kinematic が違えば、placed の 2 つを残し、ほかを空にしてから返す。
        [[nodiscard]] EarlyMotion& GetEarlyMotion(const Guid& entity, bool is_kinematic);
        // この種類の警告が初めてなら真を返し、印を付ける。
        [[nodiscard]] bool MarkWarning(RigidbodyWarning warning);

      private:
        struct BodyRecord
        {
            Physics::BodyId id;
            // 使える Rigidbody の体か。偽なら、Collider だけの動かない体。
            bool is_rigidbody = false;
            Physics::BodyDesc desc;
            // 最後に世界と合わせたときの、階層から求めた姿勢。違えば、スクリプトが体か親を動かした。
            Physics::BodyPose synced;
            // 最後に世界から読んだ姿勢。違えば、物理が動かした。
            Physics::BodyPose seen;
            // 最後の刻みの直前の姿勢。スクリプトが動かした体では、動かした先の姿勢なので、前の位置との間を補間しない。
            Physics::BodyPose previous_pose;
            // 刻みのあとの、Transform のローカルの位置と回転。
            Physics::BodyPose step_transform;
            // 最後に書いた、Transform のローカルの位置と回転。違えば、スクリプトが書き換えた。
            Physics::BodyPose written_transform;
            // スクリプトが書き換えたので、次の刻みまで Transform を書かない。
            bool is_released = false;
            std::vector<Physics::ShapeDesc> shapes;
            // 形ごとの Material の参照。並びは shapes と同じ。値は shapes の surface に持つ。
            std::vector<AssetRef> materials;
            uint64_t stamp = 0;
        };

        // この刻みに要る体。並びは階層の順。
        struct BodySlot
        {
            uint32_t node = 0;
            bool is_rigidbody = false;
            BodyRecord* record = nullptr;
            uint32_t shape_begin = 0;
            uint32_t shape_count = 0;
            // 体の拡大とゆがみ。Collider から体への行列の、いちばん外側に掛ける。
            DirectX::XMFLOAT4X4 body_scale;
        };

        struct PendingShape
        {
            uint32_t slot = 0;
            Physics::ShapeDesc shape;
            AssetRef material;
        };

        // 警告を出した部品の印。部品が直るか消えるまで、もう出さない。
        struct Report
        {
            uint8_t mask = 0;
            uint64_t stamp = 0;
        };

        void ApplySettings(const Asset::PhysicsManagerSettings& settings);
        void CollectBodies();
        template <typename Collider>
        void CollectCollider(uint32_t node_index, uint8_t bit, uint8_t& problems, PhysicsProblem& reason);
        void UpdateReports(const PhysicsNode& node, uint8_t problems, std::span<const PhysicsProblem> reasons);
        void SortShapes();
        void RemoveStaleBodies();
        // Material の参照から、形ごとの表面の値を入れる。版も参照も前と同じ形は、引き直さない。
        void ResolveSurfaces();
        void UpdateBodies();
        void AddBodies();
        // 質量などの値と動き方を世界に入れる。Kinematic に変わる体の速度は 0 にする。
        void ChangeProperties(BodyRecord& record, const Physics::BodyDesc& desc);
        // 体ができたエンティティの行を世界に渡し、全部の行を捨てる。
        void ApplyEarlyMotion();
        void ApplyEarlyPose(const BodyRecord& record, EarlyMotion& motion);
        void ApplyEarlyForces(const BodyRecord& record, const EarlyMotion& motion);
        void WriteTransforms();
        // 刻みのあとの Transform の値を、補間の比べる元として覚える。
        void RecordStepTransforms();
        // このフレームに見せるワールドの姿勢。最後の刻みの姿勢のままなら nullopt。
        [[nodiscard]] std::optional<Physics::BodyPose> FindDisplayPose(const Entity& entity, const BodyRecord& record,
                                                                       const FixedStepClock& clock) const;
        [[nodiscard]] std::span<const Physics::ShapeDesc> GetShapes(const BodySlot& slot) const;

        Physics::PhysicsWorld world;
        PhysicsHierarchy hierarchy;
        std::unordered_map<Guid, BodyRecord, GuidHash> records;
        std::unordered_map<Guid, Report, GuidHash> reports;
        std::unordered_map<Guid, EarlyMotion, GuidHash> early_motions;
        // 警告を出した RigidbodyWarning のビット。
        uint8_t reported_warnings = 0;
        std::vector<BodySlot> slots;
        // ノードの添字から、そのエンティティが体になるスロットの添字。無ければ -1。
        std::vector<int32_t> node_slots;
        std::vector<PendingShape> pending_shapes;
        std::vector<Physics::ShapeDesc> sorted_shapes;
        // 並びは sorted_shapes と同じ。
        std::vector<AssetRef> sorted_materials;
        std::vector<Physics::SurfaceMaterial> surface_buffer;
        std::vector<uint32_t> shape_cursors;
        // 前の刻みで見た、Material の入口の版。入口が無いときは 0。
        uint64_t material_revision = 0;
        uint64_t stamp = 0;
        Vector3 applied_gravity;
        std::array<uint32_t, Asset::LAYER_COUNT> applied_matrix{};
        bool has_applied_settings = false;
    };
}
