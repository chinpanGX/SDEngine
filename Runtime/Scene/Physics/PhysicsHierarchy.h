#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <DirectXMath.h>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Physics/PhysicsBody.h"
#include "Scene/Entity.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    class Scene;

    // 物理の部品を使わない理由。
    enum class PhysicsProblem : uint8_t
    {
        None,
        NotPositive,
        NotFinite,
        MassNotPositive,
        ParentScaleZero,
        // Convex がオフの Mesh Collider を、Trigger にした。
        TriangleTrigger,
        // Convex がオフの Mesh Collider を、Is Kinematic がオフの Rigidbody の体に付けた。
        TriangleOnDynamic
    };

    // 逆行列があるか。拡大が 0 の親の下では、ワールドの姿勢を親から見た値に直せない。
    [[nodiscard]] bool IsInvertible(const DirectX::XMFLOAT4X4& matrix);

    struct Rigidbody;
    // 自分か、いちばん近い祖先の、使える Rigidbody。無ければ nullptr。PhysicsNode::owner と同じ決め方。
    // 行列は LocalToWorld から読む。LocalToWorld の無いエンティティでは、それを持ついちばん近い祖先の行列を使う。
    // 返すポインタは、部品を足すか消すまで使える。
    [[nodiscard]] const Rigidbody* FindOwnerRigidbody(Scene& scene, Entity entity);

    // 階層の 1 つのエンティティ。並びは、根から深さ優先で、Children の順。親は、いつも自分より前にある。
    class PhysicsScene;

    struct PhysicsNode
    {
        // 並びは次の刻みまで持つ。そのあいだに消えたエンティティは IsValid で分かる。
        Entity entity;
        // エンティティが消えたあとも読めるように、写しを持つ。
        Guid guid;
        // 親の添字。根は -1。
        int32_t parent = -1;
        // TransformSystem と同じ計算のワールドの行列。
        DirectX::XMFLOAT4X4 world;
        // 自分から、持ち主の体のすぐ下までの、ローカルの行列の積。持ち主の体と、持ち主の無いエンティティは単位行列。
        DirectX::XMFLOAT4X4 chain;
        // 行列から取り出さずに、長さ 1 のクォータニオンの積で求めたワールドの回転。
        Quaternion world_rotation;
        // 自分と祖先の拡大の符号の積（1 か -1）。子の回転を鏡写しに合わせるために使う。
        Vector3 sign{1.0f, 1.0f, 1.0f};
        // 自分か、いちばん近い祖先の、使える Rigidbody のエンティティの添字。無ければ -1。
        int32_t owner = -1;
        // 祖先を含めてアクティブか。
        bool is_active = true;
        // 自分と祖先の is_active が、最後に変わったときの番号のうち、いちばん新しいもの。
        uint64_t active_revision = 0;
        // ワールドの行列と回転に、数でない値も無限大も無いか。
        bool is_finite = true;
        // 使える Rigidbody を持つか。
        bool has_rigidbody = false;
        // Rigidbody を持つが使えないときの理由。
        PhysicsProblem rigidbody_problem = PhysicsProblem::None;
        // 1 刻みの終わりに、自分か祖先の Transform を書き直したか。
        bool is_dirty = false;
        // 姿勢を求めたときの Transform の写し。Transform が無ければ変換なし。
        Transform local;
        // このフレームに見せるワールドの行列と回転。補間を書くときだけ使う。
        DirectX::XMFLOAT4X4 display_matrix{};
        Quaternion display_rotation;
        // display_matrix が、最後の刻みの world と違うか。
        bool is_displaced = false;
    };

    // 体の拡大とゆがみ。ワールドの行列から、平行移動とワールドの回転を取り除く。
    // Collider と体のワールドの行列の差からは作らない。原点から遠いと、誤差が増えるため。
    [[nodiscard]] DirectX::XMFLOAT4X4 MakeBodyScale(const PhysicsNode& node);

    // 階層を 1 回回り、ワールドの姿勢と持ち主の体を求める。
    // 並びと走査用のスタックをメンバに持って使い回し、定常状態ではヒープを確保しない。
    class PhysicsHierarchy
    {
      public:
        // kept_bodies を渡すと、値が使えなくなった Rigidbody でも、kept_bodies に Rigidbody の体が残っていれば、
        // 使える Rigidbody として扱う。検索の前に合わせるときに、体を作り直して速度を消さないため。
        void Build(Scene& scene, const PhysicsScene* kept_bodies = nullptr);

        [[nodiscard]] std::span<PhysicsNode> GetNodes() noexcept;

        // 親の今の姿勢と自分の Transform から、ワールドの行列、回転、符号を求め直す。
        void UpdatePose(uint32_t index);

        // ワールドの姿勢を、親から見た値に直して Transform に書く。拡大は変えない。Transform が無ければ何もしない。
        void WriteLocalPose(uint32_t index, const Physics::BodyPose& world_pose);

        // 見せる姿勢を、最後の刻みの姿勢に戻す。
        void ResetDisplayPose(uint32_t index);

        // 親の見せる姿勢の下で、ローカルの位置と回転が local_pose のときの、見せる姿勢を求める。拡大は最後の刻みの値。
        void SetDisplayPose(uint32_t index, const Physics::BodyPose& local_pose);

        // ワールドの姿勢を、親の見せる姿勢から見たローカルの位置と回転に直す。
        [[nodiscard]] Physics::BodyPose ToDisplayLocalPose(uint32_t index, const Physics::BodyPose& world_pose) const;

        // 体に渡すワールドの姿勢。
        [[nodiscard]] Physics::BodyPose GetWorldPose(uint32_t index) const;

      private:
        struct Pending
        {
            Guid guid;
            int32_t parent = -1;
        };

        // 求めたローカルの行列を返す。
        DirectX::XMFLOAT4X4 ComputePose(PhysicsNode& node) const;

        std::vector<PhysicsNode> nodes;
        std::vector<Pending> stack;
    };
}
