#pragma once

// Jolt の型を持つ。このヘッダは Jolt を include しない。読む .cpp が、先に Jolt のヘッダを include する。
// Jolt を読むファイルを、この層の .cpp だけにするため。

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "Physics/ContactCollector.h"
#include "Physics/JoltRuntime.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/ShapeData.h"

namespace SDEngine::Physics
{
    inline constexpr uint32_t LAYER_COUNT = 32;
    // ObjectLayer の下の 6 ビットに入れる値。0〜31 はレイヤー。1 つの体に違うレイヤーの形が混ざるときは 32。
    inline constexpr JPH::ObjectLayer MIXED_LAYER = 32;
    inline constexpr JPH::ObjectLayer LAYER_MASK = 0x3f;
    // 動く体（Jolt の Dynamic と Kinematic）の印。
    inline constexpr JPH::ObjectLayer MOVING_FLAG = 0x40;
    // 末端の形の UserData の下の 32 ビットから、「レイヤー + 1」を取り出す。
    inline constexpr uint32_t SHAPE_LAYER_MASK = 0xff;
    // 末端の形の UserData の下の 32 ビットに立てる、Trigger の印。
    inline constexpr uint32_t SHAPE_TRIGGER_FLAG = 0x100;

    // メートル毎秒。Dynamic でない体の回る速さの上限にも使う。2 乗しても float に収まる。
    inline constexpr float MAX_LINEAR_VELOCITY = 1.0e16f;
    // ラジアン毎秒。
    inline constexpr float MAX_ANGULAR_VELOCITY = 50.0f;

    using LayerMatrix = std::array<uint32_t, LAYER_COUNT>;

    // 末端の形の UserData と、体ごとの表に入れる値。
    [[nodiscard]] inline JPH::uint64 MakeShapeData(const ShapeDesc& desc, size_t shape_index)
    {
        return (static_cast<JPH::uint64>(shape_index) << 32) | (desc.layer + 1) |
               (desc.is_trigger ? SHAPE_TRIGGER_FLAG : 0u);
    }

    [[nodiscard]] inline bool LayersCollide(const LayerMatrix& matrix, uint32_t a, uint32_t b)
    {
        return ((matrix[a] >> b) & 1u) != 0 && ((matrix[b] >> a) & 1u) != 0;
    }

    [[nodiscard]] inline JPH::Vec3 ToJolt(const Vector3& value)
    {
        return JPH::Vec3(value.x, value.y, value.z);
    }

    [[nodiscard]] inline Vector3 FromJolt(JPH::Vec3Arg value)
    {
        return {value.GetX(), value.GetY(), value.GetZ()};
    }

    [[nodiscard]] inline bool IsFinite(const Vector3& value)
    {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    }

    [[nodiscard]] inline bool IsFinite(const Quaternion& value)
    {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) && std::isfinite(value.w);
    }

    // 長さが 1 でない回転を、長さで割る。全部が 0 なら、回転なしにする。描くときの Transform の扱いに合わせるため。
    [[nodiscard]] JPH::Quat ToNormalizedJolt(const Quaternion& rotation);

    // scale を掛け、長さを limit までにする。無限大の成分も受ける。Jolt は、2 乗の和が float に収まらない速度を、
    // assert で止めるため。
    [[nodiscard]] JPH::Vec3 ScaleWithLimit(JPH::Vec3Arg value, double scale, double limit);

    // 動かない体と動く体の 2 つに分ける。32 のレイヤーごとには分けない。
    class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface
    {
      public:
        JPH::uint GetNumBroadPhaseLayers() const override
        {
            return 2;
        }

        JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
        {
            return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>((layer & MOVING_FLAG) != 0 ? 1 : 0));
        }
    };

    // 動かない体どうしは調べない。
    class ObjectVersusBroadPhaseFilter final : public JPH::ObjectVsBroadPhaseLayerFilter
    {
      public:
        bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer broad_phase_layer) const override
        {
            return (layer & MOVING_FLAG) != 0 || broad_phase_layer == JPH::BroadPhaseLayer(1);
        }
    };

    class ObjectPairFilter final : public JPH::ObjectLayerPairFilter
    {
      public:
        explicit ObjectPairFilter(const LayerMatrix& matrix) : matrix(matrix)
        {
        }

        bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override
        {
            if (((a | b) & MOVING_FLAG) == 0)
            {
                return false;
            }
            const uint32_t layer_a = a & LAYER_MASK;
            const uint32_t layer_b = b & LAYER_MASK;
            // レイヤーが混ざる体は、いったん通す。形ごとの判定で分ける。
            if (layer_a == MIXED_LAYER || layer_b == MIXED_LAYER)
            {
                return true;
            }
            return LayersCollide(this->matrix, layer_a, layer_b);
        }

      private:
        const LayerMatrix& matrix;
    };

    // 末端の形の UserData は、下の 32 ビットが「レイヤー + 1」と Trigger の印、上の 32 ビットが体の中の形の番号。
    // 0 は、形をまとめる形。共有する形の値は、体ごとの表から FindShapeData で引く。
    // Trigger は、ここで接触を作らせない。Jolt の sensor は体ごとの設定で、Trigger とほかの形が 1 つの体に
    // 混ざると分けられないため。
    class ShapePairFilter final : public JPH::SimShapeFilter
    {
      public:
        // matrix と shape_data は、このクラスより長く生きていること。
        ShapePairFilter(const LayerMatrix& matrix, const ShapeDataTable& shape_data)
            : matrix(matrix), shape_data(shape_data)
        {
        }

        bool ShouldCollide(const JPH::Body& body_a, const JPH::Shape* shape_a, const JPH::SubShapeID& sub_shape_a,
                           const JPH::Body& body_b, const JPH::Shape* shape_b,
                           const JPH::SubShapeID& sub_shape_b) const override
        {
            const uint32_t data_a =
                static_cast<uint32_t>(FindShapeData(this->shape_data, body_a, shape_a->GetUserData(), sub_shape_a));
            const uint32_t data_b =
                static_cast<uint32_t>(FindShapeData(this->shape_data, body_b, shape_b->GetUserData(), sub_shape_b));
            if (data_a == 0 || data_b == 0)
            {
                return true;
            }
            if (((data_a | data_b) & SHAPE_TRIGGER_FLAG) != 0)
            {
                return false;
            }
            return LayersCollide(this->matrix, (data_a & SHAPE_LAYER_MASK) - 1, (data_b & SHAPE_LAYER_MASK) - 1);
        }

      private:
        const LayerMatrix& matrix;
        const ShapeDataTable& shape_data;
    };

    class SurfaceContactListener;

    class PhysicsWorld::Impl
    {
      public:
        struct CreatedShape
        {
            JPH::RefConst<JPH::Shape> shape;
            // 0〜31 か MIXED_LAYER。
            JPH::ObjectLayer layer = 0;
            // 形が 1 個以上あり、全部が Trigger。
            bool is_trigger_only = false;
        };

        struct BodyRecord
        {
            uint32_t id = 0xffffffffu;
            // 前に渡された値。違いがあるときだけ体を起こすために持つ。
            BodyDesc desc;
            // 次の Step で使う力。
            BodyForces forces;
            // 次の Step で着く先。rotation は長さ 1。
            std::optional<Vector3> target_position;
            std::optional<Quaternion> target_rotation;
            // 起きているとみなす残りの刻み。Kinematic の体だけが使う。
            uint8_t awake_steps = 0;
            // 前の Step で行き先へ動かした。次の Step の始めに速度を 0 にする。
            bool is_moving = false;
            // 位置と回転を全部固定した Dynamic の体を、眠らせたか。Jolt では Static なので、Jolt の眠りを使えない。
            bool is_frozen_asleep = false;
            // active_records にあるか。
            bool is_listed = false;
            // 形が Trigger だけの体。慣性の決め方と、周りを起こすかが変わる。
            bool is_trigger_only = false;
            // Trigger の形が 1 個以上ある。刻みの前に、触れている相手を調べる体。
            bool has_trigger = false;
        };

        explicit Impl(const PhysicsWorldDesc& desc);
        // SurfaceContactListener の定義が見える .cpp に置く。
        ~Impl();

        // レイヤーが 32 以上の形は Check で止める。長さ、position、rotation の誤りは InvalidShape を返す。
        [[nodiscard]] static Result<CreatedShape, PhysicsError> CreateShape(std::span<const ShapeDesc> shapes);
        // 位置と回転の 6 つを全部固定した Dynamic の体は、Static にする。Jolt は、自由度 0 の動く体を受けないため。
        [[nodiscard]] static JPH::EMotionType GetJoltMotionType(const BodyDesc& desc);
        [[nodiscard]] static JPH::ObjectLayer MakeObjectLayer(JPH::ObjectLayer layer, JPH::EMotionType motion_type);
        // 固定した回転の軸（体のローカル）の成分を消す。
        [[nodiscard]] static JPH::Vec3 RemoveFrozenAngularVelocity(const BodyDesc& desc, JPH::QuatArg rotation,
                                                                   JPH::Vec3Arg angular_velocity);

        // 固定した位置の軸（ワールド）の成分を、replacement の成分に替える。
        [[nodiscard]] static JPH::Vec3 ReplaceFrozenPosition(const BodyDesc& desc, JPH::Vec3Arg value,
                                                             JPH::Vec3Arg replacement);

        // 動き方、減衰、重力、速い物の判定、質量、固定を体に入れる。
        void ApplyMotion(const JPH::BodyID& id, const BodyDesc& desc);
        static void ApplyForces(JPH::Body& body, const BodyDesc& desc, const BodyForces& forces, float delta_seconds);
        // ためた力と行き先を体に入れる。
        void ApplyCommands(float delta_seconds);
        // 動かした体の、固定した軸の回る速さを消し、起きている残りの刻みを減らす。
        void FinishCommands();
        // 全部の体を調べずに、力か行き先のある体だけを次の Step で見るため。
        void ListRecord(BodyRecord& record, uint32_t index);
        // 質量と固定を入れ直す。形の変更と質量の変更は、逆慣性を上書きするため。
        // is_trigger_only の体と、形に質量の無い体は、慣性を質量に関係なく (1,1,1) にする。
        static void ApplyMass(JPH::Body& body, const BodyDesc& desc, bool is_trigger_only);

        // 無効な値は Check で止める。
        [[nodiscard]] JPH::BodyID Resolve(BodyId body) const;
        [[nodiscard]] JPH::Body& GetBody(const JPH::BodyID& id) const;
        // 箱を少し広げて、中の眠った体を起こす。Jolt
        // は、体を消したときと動かない体を移したときに、周りを起こさないため。
        void WakeAround(JPH::AABox box);
        void WakeAllMoving();
        [[nodiscard]] PhysicsError ReportBodyLimit();
        void ReportStepErrors(JPH::EPhysicsUpdateError errors);
        // Trigger の組と、6 つを固定した Dynamic の体の組を調べて、contact_collector に足す。
        void CollectQueriedContacts();

        // physics_system が使うものは、physics_system より先に作り、あとに壊す。
        StepAllocationCache step_cache;
        // Jolt の型は整列が大きいので、ヒープに置く。この型の中に置くと、詰め物の警告が出る。
        std::unique_ptr<JPH::TempAllocatorImplWithMallocFallback> temp_allocator;
        std::unique_ptr<JPH::JobSystemSingleThreaded> job_system;
        LayerMatrix matrix;
        // 形ごとの番号、レイヤー、Trigger の印。共有する形は、体ごとの値を持てないため。
        // shape_pair_filter、contact_collector、contact_listener が読むので、それらより先に置く。
        ShapeDataTable shape_data;
        BroadPhaseLayers broad_phase_layers;
        ObjectVersusBroadPhaseFilter object_versus_broad_phase_filter;
        ObjectPairFilter object_pair_filter;
        ShapePairFilter shape_pair_filter;
        // 体の番号（BodyID の index）、形の番号の順で引く。contact_listener が読む。
        std::vector<std::vector<SurfaceMaterial>> surfaces;
        // contact_listener が書く。
        ContactCollector contact_collector;
        std::unique_ptr<SurfaceContactListener> contact_listener;
        std::unique_ptr<JPH::PhysicsSystem> physics_system;
        // 体の番号（BodyID の index）で引く。
        std::vector<BodyRecord> records;
        // 力、行き先、起きている残りの刻みのどれかを持つ体の番号。
        std::vector<uint32_t> active_records;
        // WakeAround が見つけた体。Jolt の ActivateBodiesInAABox は呼ぶたびに並びを確保するので、ここで使い回す。
        std::vector<JPH::BodyID> wake_hits;
        uint32_t max_bodies = 0;
        // 上限のエラーは、種類ごとに 1 回だけログに出す。毎刻み出すと、文字列の確保が続くため。
        bool is_body_limit_reported = false;
        uint32_t reported_step_errors = 0;
        bool is_contact_drop_reported = false;
    };
}
