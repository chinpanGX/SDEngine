#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

#include <DirectXMath.h>

#include "Asset/PhysicsManagerFile.h"
#include "Core/Guid.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Physics/CharacterScene.h"
#include "Scene/Physics/PhysicsEvents.h"
#include "Scene/Physics/PhysicsHierarchy.h"

namespace SDEngine::Scene
{
    class FixedStepClock;
    class Scene;

    enum class RigidbodyWarning : uint8_t
    {
        InvalidValue,
        KinematicVelocity,
        // CharacterControl の Move と SimpleMove に、数でない値か無限大を渡した。
        InvalidCharacterMotion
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

    // 当たった形の持ち主。
    struct QueryTarget
    {
        // 体のエンティティ。
        Guid entity;
        // 当たった Collider のエンティティ。
        Guid collider;
        // Collider の部品の種類。並べる順に使う。
        Physics::ShapeType type = Physics::ShapeType::Box;
    };

    // 検索が使い回す並び。検索のたびにヒープを確保しないために、PhysicsScene が 1 つ持つ。
    struct QueryBuffers
    {
        struct Entry
        {
            QueryTarget target;
            Vector3 point;
            Vector3 normal;
            float distance = 0.0f;
        };

        std::vector<Physics::QueryHit> hits;
        std::vector<Physics::OverlapHit> overlaps;
        // 番号をエンティティに直したもの。ここで並べる。重なりの検索は distance を 0 のままにする。
        std::vector<Entry> entries;
    };

    class PhysicsScene;

    // 世界を作る条件（世界がもうあるか、Rigidbody か Collider か Character Controller が 1 つでもある）に合えば、
    // 作って設定を入れる。
    // 合わなければ nullptr。最初の刻みと、それより前の検索が、同じ条件と設定で世界を作るために使う。
    [[nodiscard]] PhysicsScene* PreparePhysicsScene(Scene& scene, const Asset::PhysicsManagerSettings& settings);

    // 検索と CharacterControl が調べる世界。無ければ nullptr。世界が無いか、設定をまだ入れていないときは、
    // 再生中だけ作る。返す前に、SyncForQuery で世界と合わせる。
    [[nodiscard]] PhysicsScene* FindQueryScene(Scene& scene);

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
        // 重力とレイヤーの組は、先に ApplySettings で入れる。
        void Step(Scene& scene, float delta_seconds);

        // 重力とレイヤーの組を世界に入れる。前と同じ値なら、何もしない。
        void ApplySettings(const Asset::PhysicsManagerSettings& settings);
        // RigidbodyControl が、設定を入れずに世界だけを作ることがある。
        [[nodiscard]] bool HasAppliedSettings() const;

        // 検索の前に呼ぶ。最後に合わせたあとで物理の部品が変わっていれば、階層を回って世界と合わせる。
        // 新しい Collider、有効に戻した Collider、大きさ、レイヤー、Is Trigger、Material の変更を、すぐ世界に入れる。
        // Transform の書き換えと、Rigidbody の値は入れない。次の刻みで効く。体も消さない。消えた Collider
        // は、FindQueryTarget が外す。使えない部品の警告は出さない。
        void SyncForQuery(Scene& scene);
        // SyncForQuery が階層を回った回数。
        [[nodiscard]] uint64_t GetQuerySyncCount() const;
        // 世界の検索が返した体と形の番号から、持ち主を引く。結果から外す Collider なら nullopt。
        [[nodiscard]] std::optional<QueryTarget> FindQueryTarget(Scene& scene, Physics::BodyId body,
                                                                 uint32_t shape_index) const;
        [[nodiscard]] QueryBuffers& GetQueryBuffers();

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

        // フレームの始めに呼ぶ。このフレームの知らせを空にする。
        void BeginFrame()
        {
            this->events.BeginFrame();
        }

        // 真のあいだ、知らせを読む関数は、直前の 1 刻みの分を返す。
        void SetInFixedUpdate(bool is_in_fixed_update)
        {
            this->events.SetInFixedUpdate(is_in_fixed_update);
        }

        [[nodiscard]] const PhysicsEventLists& GetEvents() const
        {
            return this->events;
        }

        // 下の 2 つは、PhysicsEventLists だけが使う。体か形が無ければ nullopt。
        [[nodiscard]] std::optional<ContactSide> FindContactSide(Physics::BodyId body, uint32_t shape_index) const;
        [[nodiscard]] std::optional<ContactSide> FindContactSide(const Guid& entity, const Guid& collider,
                                                                 Physics::ShapeType type, bool is_character) const;

        [[nodiscard]] CharacterScene& GetCharacters()
        {
            return this->characters;
        }
        // entity と子孫の Collider の形を、output の後ろに足す。CharacterScene だけが使う。
        // Collider は、いちばん近い祖先の Rigidbody の 1 つの体にまとまるので、体ではなく形ごとに足す。
        void CollectOwnShapes(Scene& scene, const Entity& entity, std::vector<Physics::IgnoredShape>& output);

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
        // 検索の並びが、初めに確保する数。
        static constexpr size_t QUERY_BUFFER_COUNT = 256;

        // 体の形 1 つの出どころ。並びは BodyRecord の shapes と同じ。
        struct ShapeSource
        {
            Guid collider;
            Physics::ShapeType type = Physics::ShapeType::Box;
            // 最後に合わせたときの、Collider から体への行列（拡大を含む）。
            DirectX::XMFLOAT4X4 matrix;
            // 偽なら、世界には前の形が残っているが、検索の結果から外す。
            bool is_usable = true;
            // Collider の enabled と、エンティティと祖先の is_active が、最後に変わったときの番号。
            uint64_t revision = 0;
            // 触れている組の鍵に使う番号。形を体に足したときと、切って戻したときに、新しくする。
            uint64_t mark = 0;
            // mark を付けたときの、TrackedBool の通し番号。これより新しい revision は、切って戻した印。
            uint64_t marked_revision = 0;
        };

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
            std::vector<ShapeSource> sources;
            uint64_t stamp = 0;
            // 検索の前に合わせているあいだだけ使う。この体のスロットがあったか。
            bool is_seen_by_query = false;
            // 触れている組の鍵に使う番号。Is Kinematic を変えたときに、新しくする。
            uint64_t motion_mark = 0;
            // 体を足したときの、TrackedBool の通し番号。
            uint64_t added_revision = 0;
            // 前の刻みで見た is_kinematic。部品をまるごと置き換えた変更は、番号では分からないので、値でも比べる。
            bool previous_is_kinematic = false;
            // 最後の刻みの始めの速度と、物理の計算が動かしていたか。
            Vector3 step_velocity;
            bool was_active = false;
            // キャラクターに最後に触れた刻みの番号と、その触れ方が、勢いで当たって始まったか。
            uint64_t character_touch_stamp = 0;
            bool has_hit_character_by_speed = false;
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
            ShapeSource source;
        };

        // 階層を回って作る並び。刻み用と検索用に 1 つずつ持つ。
        struct BodyLayout
        {
            PhysicsHierarchy hierarchy;
            std::vector<BodySlot> slots;
            // ノードの添字から、そのエンティティが体になるスロットの添字。無ければ -1。
            std::vector<int32_t> node_slots;
            std::vector<PendingShape> pending_shapes;
            std::vector<Physics::ShapeDesc> sorted_shapes;
            // 並びは sorted_shapes と同じ。
            std::vector<AssetRef> sorted_materials;
            std::vector<uint32_t> shape_cursors;
            // 並びは sorted_shapes と同じ。
            std::vector<ShapeSource> sorted_sources;
        };

        // 警告を出した部品の印。部品が直るか消えるまで、もう出さない。
        struct Report
        {
            uint8_t mask = 0;
            uint64_t stamp = 0;
        };

        // is_query が真なら、検索の前に合わせる決まりで集める。前からある Collider
        // は覚えた行列で作り、警告の印は動かさない。
        void CollectBodies(BodyLayout& layout, bool is_query);
        template <typename Collider>
        void CollectCollider(BodyLayout& layout, bool is_query, uint32_t node_index, uint8_t bit, uint8_t& problems,
                             PhysicsProblem& reason);
        void UpdateReports(const PhysicsNode& node, uint8_t problems, std::span<const PhysicsProblem> reasons);
        static void SortShapes(BodyLayout& layout);
        void RemoveStaleBodies(BodyLayout& layout);
        // Material の参照から、形ごとの表面の値を入れる。版も参照も前と同じ形は、引き直さない。
        void ResolveSurfaces(BodyLayout& layout, bool is_query);
        void UpdateBodies(BodyLayout& layout);
        void AddBodies(BodyLayout& layout);
        // 検索の前に、スロットと記録を結ぶ。体は、動く体と動かない体が入れ替わったときと、Collider
        // が祖先の体へ移って空になった動かない体だけを消す。
        void MatchQueryBodies(BodyLayout& layout);
        // 検索の前に、形だけを世界と合わせる。
        void UpdateQueryBodies(BodyLayout& layout);
        // body の記録にある、collider の type の形の出どころ。無ければ nullptr。
        [[nodiscard]] const ShapeSource* FindSource(const Guid& body, bool is_rigidbody, const Guid& collider,
                                                    Physics::ShapeType type) const;
        // 体と記録を消す。記録が無ければ何もしない。
        void EraseRecord(const Guid& entity);
        // 質量などの値と動き方を世界に入れる。Kinematic に変わる体の速度は 0 にする。
        void ChangeProperties(BodyRecord& record, const Physics::BodyDesc& desc);
        // 体ができたエンティティの行を世界に渡す。刻みでは、全部の行を捨てる。検索では、渡した行だけを捨てる。
        void ApplyEarlyMotion(BodyLayout& layout, bool is_query);
        void ApplyEarlyPose(const BodyRecord& record, EarlyMotion& motion);
        void ApplyEarlyForces(const BodyRecord& record, const EarlyMotion& motion);
        void WriteTransforms();
        // 刻みのすぐあとに呼ぶ。キャラクターの体に深く重なった Dynamic の体に、押し出された分の速度を付ける。
        void AddPushOutVelocity(float delta_seconds);
        // 刻みのあとの Transform の値を、補間の比べる元として覚える。
        void RecordStepTransforms();
        // このフレームに見せるワールドの姿勢。最後の刻みの姿勢のままなら nullopt。
        [[nodiscard]] std::optional<Physics::BodyPose> FindDisplayPose(const Entity& entity, const BodyRecord& record,
                                                                       const FixedStepClock& clock) const;
        [[nodiscard]] static std::span<const Physics::ShapeDesc> GetShapes(const BodyLayout& layout,
                                                                           const BodySlot& slot);
        // 新しい mark を付ける。
        void MarkSource(ShapeSource& source);
        [[nodiscard]] static ContactSide MakeContactSide(const Guid& entity, const BodyRecord& record,
                                                         const ShapeSource& source);

        Physics::PhysicsWorld world;
        // 補間は、この並びを最後の刻みの値として読む。
        BodyLayout step_layout;
        // 合わせ終わったら空にする。
        BodyLayout query_layout;
        std::unordered_map<Guid, BodyRecord, GuidHash> records;
        std::unordered_map<Guid, Report, GuidHash> reports;
        std::unordered_map<Guid, EarlyMotion, GuidHash> early_motions;
        // 警告を出した RigidbodyWarning のビット。
        uint8_t reported_warnings = 0;
        // 体の番号（BodyId の value）から、体のエンティティを引く。
        std::unordered_map<uint32_t, Guid> body_entities;
        std::vector<Physics::SurfaceMaterial> surface_buffer;
        // 検索の前に合わせるときに、体 1 つの形を組み直す作業用の並び。
        std::vector<Physics::ShapeDesc> merged_shapes;
        std::vector<AssetRef> merged_materials;
        std::vector<ShapeSource> merged_sources;
        // 検索の前に合わせるときに、Collider が祖先の体へ移ったエンティティ。
        std::vector<Guid> moved_bodies;
        // 最後に世界と合わせたときの、Scene の物理用の番号。0 は、まだ合わせていない。
        uint64_t synced_revision = 0;
        uint64_t query_sync_count = 0;
        PhysicsEventLists events;
        // 次に付ける、形と動き方の印。
        uint64_t next_mark = 1;
        // 前の刻みの終わりの、TrackedBool の通し番号。
        uint64_t step_end_revision = 0;
        QueryBuffers query_buffers;
        // 前の刻みで見た、Material の入口の版。入口が無いときは 0。
        uint64_t material_revision = 0;
        uint64_t stamp = 0;
        Vector3 applied_gravity;
        std::array<uint32_t, Asset::LAYER_COUNT> applied_matrix{};
        bool has_applied_settings = false;
        // CollectOwnShapes が、子孫をたどるのに使う並び。
        std::vector<Guid> walk_buffer;
        // world と next_mark を指すので、それらよりあとに置く。動かす物を、世界より先に捨てる。
        CharacterScene characters;
    };
}
