#pragma once

// Jolt の型を使う。このヘッダは Jolt を include しない。読む .cpp が、先に Jolt のヘッダを include する。
// Jolt を読むファイルを、この層の .cpp だけにするため。

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

#include "Physics/CharacterMover.h"
#include "Physics/PhysicsQuery.h"
#include "Physics/PhysicsWorldImpl.h"

namespace SDEngine::Physics
{
    // レイヤーと Trigger を、末端の形ごとに見る。1 つの体に、違うレイヤーの形が混ざるため。
    class LeafFilter final : public JPH::ShapeFilter
    {
      public:
        // どの引数も、このクラスより長く生きていること。more_ignored_shapes は、検索の途中で伸びてよい。
        LeafFilter(const JPH::PhysicsSystem& system, const ShapeDataTable& shape_data, const QueryFilter& filter,
                   std::span<const IgnoredShape> ignored_shapes = {},
                   const std::vector<IgnoredShape>* more_ignored_shapes = nullptr)
            : system(system), shape_data(shape_data), filter(filter), ignored_shapes(ignored_shapes),
              more_ignored_shapes(more_ignored_shapes)
        {
        }

        bool ShouldCollide(const JPH::Shape* shape, const JPH::SubShapeID& sub_shape) const override
        {
            return this->Passes(shape, sub_shape);
        }

        bool ShouldCollide(const JPH::Shape*, const JPH::SubShapeID&, const JPH::Shape* shape,
                           const JPH::SubShapeID& sub_shape) const override
        {
            return this->Passes(shape, sub_shape);
        }

      private:
        [[nodiscard]] bool Passes(const JPH::Shape* shape, const JPH::SubShapeID& sub_shape) const
        {
            // Jolt が、形を調べる前に、相手の体の番号を mBodyID2 に入れる。
            const JPH::Body* const body = this->system.GetBodyLockInterfaceNoLock().TryGetBody(this->mBodyID2);
            if (body == nullptr)
            {
                return false;
            }
            const JPH::uint64 full_data = FindShapeData(this->shape_data, *body, shape->GetUserData(), sub_shape);
            const uint32_t data = static_cast<uint32_t>(full_data);
            // 形をまとめる形。末端の形で、もう一度呼ばれる。
            if (data == 0)
            {
                return true;
            }
            if ((data & SHAPE_TRIGGER_FLAG) != 0 && !this->filter.hits_triggers)
            {
                return false;
            }
            if (((this->filter.layer_mask >> ((data & SHAPE_LAYER_MASK) - 1)) & 1u) == 0)
            {
                return false;
            }
            const uint32_t body_value = this->mBodyID2.GetIndexAndSequenceNumber();
            const uint32_t shape_index = static_cast<uint32_t>(full_data >> 32);
            const auto is_same = [&](const IgnoredShape& ignored) {
                return ignored.body.value == body_value && ignored.shape_index == shape_index;
            };
            return !std::ranges::any_of(this->ignored_shapes, is_same) &&
                   (this->more_ignored_shapes == nullptr || !std::ranges::any_of(*this->more_ignored_shapes, is_same));
        }

        const JPH::PhysicsSystem& system;
        const ShapeDataTable& shape_data;
        const QueryFilter& filter;
        std::span<const IgnoredShape> ignored_shapes;
        const std::vector<IgnoredShape>* more_ignored_shapes;
    };

    [[nodiscard]] inline uint32_t GetShapeIndex(const ShapeDataTable& shape_data, const JPH::Body& body,
                                                const JPH::SubShapeID& sub_shape)
    {
        return static_cast<uint32_t>(
            FindShapeData(shape_data, body, body.GetShape()->GetSubShapeUserData(sub_shape), sub_shape) >> 32);
    }
}
