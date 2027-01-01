#include "pch.h"

#include "Scene/Physics/PhysicsEvents.h"

#include <algorithm>
#include <tuple>

#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] Vector3 Subtract(const Vector3& a, const Vector3& b)
        {
            return {a.x - b.x, a.y - b.y, a.z - b.z};
        }

        [[nodiscard]] bool IsPointLess(const Vector3& a, const Vector3& b)
        {
            return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z);
        }

        // 一覧の中の順。enum の番号の順ではない。組が替わる刻みに、前の組の Exit を先に読めるようにするため。
        [[nodiscard]] uint32_t GetTypeOrder(PhysicsEventType type)
        {
            switch (type)
            {
            case PhysicsEventType::Exit:
                return 0;
            case PhysicsEventType::Enter:
                return 1;
            case PhysicsEventType::Stay:
                break;
            }
            return 2;
        }

        [[nodiscard]] bool IsFreeDynamic(const Physics::BodyDesc& desc)
        {
            const auto is_frozen = [](bool value) { return value; };
            return desc.motion == Physics::BodyMotion::Dynamic &&
                   !(std::ranges::all_of(desc.freeze_position, is_frozen) &&
                     std::ranges::all_of(desc.freeze_rotation, is_frozen));
        }
    }

    std::span<const CollisionEvent> GetCollisionEvents(Scene& scene)
    {
        const PhysicsScene* const physics = scene.GetPhysicsScene();
        return physics != nullptr ? physics->GetEvents().GetCollisionEvents() : std::span<const CollisionEvent>();
    }

    std::span<const TriggerEvent> GetTriggerEvents(Scene& scene)
    {
        const PhysicsScene* const physics = scene.GetPhysicsScene();
        return physics != nullptr ? physics->GetEvents().GetTriggerEvents() : std::span<const TriggerEvent>();
    }

    ContactSide PhysicsScene::MakeContactSide(const Guid& entity, const BodyRecord& record, const ShapeSource& source)
    {
        return ContactSide{.entity = entity,
                           .collider = source.collider,
                           .type = source.type,
                           .shape_mark = source.mark,
                           .motion_mark = record.motion_mark,
                           .is_dynamic = record.desc.motion == Physics::BodyMotion::Dynamic,
                           .is_free_dynamic = IsFreeDynamic(record.desc),
                           .was_active = record.was_active,
                           .velocity = record.step_velocity};
    }

    std::optional<ContactSide> PhysicsScene::FindContactSide(Physics::BodyId body, uint32_t shape_index) const
    {
        const auto entity = this->body_entities.find(body.value);
        if (entity == this->body_entities.end())
        {
            return this->characters.FindContactSide(body);
        }
        const auto found = this->records.find(entity->second);
        if (found == this->records.end() || shape_index >= found->second.sources.size())
        {
            return std::nullopt;
        }
        return MakeContactSide(entity->second, found->second, found->second.sources[shape_index]);
    }

    std::optional<ContactSide> PhysicsScene::FindContactSide(const Guid& entity, const Guid& collider,
                                                             Physics::ShapeType type, bool is_character) const
    {
        if (is_character)
        {
            return this->characters.FindContactSide(entity);
        }
        const auto found = this->records.find(entity);
        if (found == this->records.end())
        {
            return std::nullopt;
        }
        const auto source = std::ranges::find_if(found->second.sources, [&collider, type](const ShapeSource& other) {
            return other.collider == collider && other.type == type;
        });
        if (source == found->second.sources.end())
        {
            return std::nullopt;
        }
        return MakeContactSide(entity, found->second, *source);
    }

    void PhysicsEventLists::BeginFrame()
    {
        this->frame_list.rows.clear();
        this->frame_list.points.clear();
        this->frame_list.collisions.clear();
        this->frame_list.triggers.clear();
        this->step_index = 0;
    }

    void PhysicsEventLists::SetInFixedUpdate(bool is_in_fixed_update_now)
    {
        this->is_in_fixed_update = is_in_fixed_update_now;
    }

    std::span<const CollisionEvent> PhysicsEventLists::GetCollisionEvents() const
    {
        return this->is_in_fixed_update ? this->step_list.collisions : this->frame_list.collisions;
    }

    std::span<const TriggerEvent> PhysicsEventLists::GetTriggerEvents() const
    {
        return this->is_in_fixed_update ? this->step_list.triggers : this->frame_list.triggers;
    }

    void PhysicsEventLists::CollectTouches(const PhysicsScene& physics, std::span<const Physics::ContactInfo> contacts)
    {
        const auto make_side = [](const ContactSide& side) {
            return Side{side.entity, side.collider, side.type, side.shape_mark, side.motion_mark, side.is_character};
        };
        this->touches.clear();
        for (const Physics::ContactInfo& contact : contacts)
        {
            const std::optional<ContactSide> side_a = physics.FindContactSide(contact.body_a, contact.shape_a);
            const std::optional<ContactSide> side_b = physics.FindContactSide(contact.body_b, contact.shape_b);
            if (!side_a.has_value() || !side_b.has_value())
            {
                continue;
            }
            // 世界は GUID を知らないので、ここで GUID の順に直す。
            // 同じエンティティの組は、Character Controller の体を 2 つ目にする。世界の渡す順で向きが替わると、
            // 触れたままでも Exit と Enter が出る。
            const bool is_swapped = side_b->entity < side_a->entity ||
                                    (side_b->entity == side_a->entity && side_a->is_character && !side_b->is_character);
            const ContactSide& first = is_swapped ? *side_b : *side_a;
            const ContactSide& second = is_swapped ? *side_a : *side_b;
            Touch touch;
            touch.pair = Pair{make_side(first), make_side(second), contact.is_trigger};
            touch.is_swapped = is_swapped;
            touch.penetration_depth = contact.penetration_depth;
            touch.relative_velocity = Subtract(second.velocity, first.velocity);
            if (!contact.is_trigger)
            {
                touch.normal = is_swapped ? Subtract({}, contact.normal) : contact.normal;
                // 点は、Dynamic でない側の面の上に置く。床に載せた箱で、床の面になる。両方が Dynamic なら b。
                const bool uses_first_face = second.is_dynamic && !first.is_dynamic;
                touch.points = uses_first_face != is_swapped ? contact.points_on_a : contact.points_on_b;
                touch.point_count = contact.point_count;
                // 体の順で変わらないように並べる。
                std::sort(touch.points.begin(), touch.points.begin() + touch.point_count, IsPointLess);
            }
            this->touches.push_back(touch);
        }
    }

    void PhysicsEventLists::AddRow(const Pair& pair, PhysicsEventType type, const Vector3& relative_velocity,
                                   std::span<const Touch> faces)
    {
        Row row{.pair = pair,
                .type = type,
                .step = this->step_index,
                .point_begin = static_cast<uint32_t>(this->step_list.points.size()),
                .relative_velocity = relative_velocity};
        for (const Touch& face : faces)
        {
            row.point_count += face.point_count;
            for (uint32_t i = 0; i < face.point_count; ++i)
            {
                this->step_list.points.push_back(ContactPoint{face.points[i], face.normal});
            }
        }
        this->step_list.rows.push_back(row);
    }

    void PhysicsEventLists::HandleGonePair(const PhysicsScene& physics, const Pair& pair)
    {
        const std::optional<ContactSide> side_a =
            physics.FindContactSide(pair.a.entity, pair.a.collider, pair.a.type, pair.a.is_character);
        const std::optional<ContactSide> side_b =
            physics.FindContactSide(pair.b.entity, pair.b.collider, pair.b.type, pair.b.is_character);
        // 形が無くなったか、切って戻した。離れたのではないので、知らせない。
        if (!side_a.has_value() || !side_b.has_value() || side_a->shape_mark != pair.a.shape_mark ||
            side_b->shape_mark != pair.b.shape_mark)
        {
            return;
        }
        // 世界は、どちらの体も動かしていない組の接触を調べない。眠った体は、離れていないので、組を残す。
        // 6 つを固定した体と動かない体だけの組は、毎刻み調べているので、ここには当てない。
        if (!pair.is_trigger && side_a->motion_mark == pair.a.motion_mark &&
            side_b->motion_mark == pair.b.motion_mark && !side_a->was_active && !side_b->was_active &&
            (side_a->is_free_dynamic || side_b->is_free_dynamic))
        {
            this->next.push_back(pair);
            return;
        }
        this->AddRow(pair, PhysicsEventType::Exit, Subtract(side_b->velocity, side_a->velocity), {});
    }

    void PhysicsEventLists::Step(const PhysicsScene& physics, std::span<const Physics::ContactInfo> contacts)
    {
        const auto get_side_key = [](const Side& side) { return std::tie(side.shape_mark, side.motion_mark); };
        const auto is_pair_less = [&get_side_key](const Pair& a, const Pair& b) {
            return std::tie(a.a.entity, a.b.entity, a.a.collider, a.b.collider, a.a.type, a.b.type, a.a.is_character,
                            a.b.is_character) < std::tie(b.a.entity, b.b.entity, b.a.collider, b.b.collider, b.a.type,
                                                         b.b.type, b.a.is_character, b.b.is_character) ||
                   (std::tie(a.a.entity, a.b.entity, a.a.collider, a.b.collider, a.a.type, a.b.type, a.a.is_character,
                             a.b.is_character) == std::tie(b.a.entity, b.b.entity, b.a.collider, b.b.collider, b.a.type,
                                                           b.b.type, b.a.is_character, b.b.is_character) &&
                    std::tuple(get_side_key(a.a), get_side_key(a.b), a.is_trigger) <
                        std::tuple(get_side_key(b.a), get_side_key(b.b), b.is_trigger));
        };

        this->CollectTouches(physics, contacts);
        // 同じ組は、めり込みの深いほうを前にする。向きの違う面に触れた組は、面の組ごとに接触が来る。
        // 6 つを固定した体どうしと、Trigger を持つ体どうしは、両方の側から調べるので 2 回来る。
        // 両方の側の点は混ぜずに、いちばん深い接触と同じ側のものだけを残す。
        std::sort(this->touches.begin(), this->touches.end(), [&is_pair_less](const Touch& a, const Touch& b) {
            if (is_pair_less(a.pair, b.pair) || is_pair_less(b.pair, a.pair))
            {
                return is_pair_less(a.pair, b.pair);
            }
            if (a.penetration_depth != b.penetration_depth)
            {
                return a.penetration_depth > b.penetration_depth;
            }
            // 角に同じ深さで触れた形は、2 つの面の先頭の点が同じ辺の上に来る。std::sort は、同じとみなした
            // ものの順を保たないので、法線まで比べる。
            if (IsPointLess(a.points[0], b.points[0]) || IsPointLess(b.points[0], a.points[0]))
            {
                return IsPointLess(a.points[0], b.points[0]);
            }
            return IsPointLess(a.normal, b.normal);
        });
        const auto is_same_pair = [&is_pair_less](const Touch& a, const Touch& b) {
            return !is_pair_less(a.pair, b.pair) && !is_pair_less(b.pair, a.pair);
        };
        size_t kept_count = 0;
        size_t head = 0;
        for (size_t i = 0; i < this->touches.size(); ++i)
        {
            if (kept_count == 0 || !is_same_pair(this->touches[head], this->touches[i]))
            {
                head = kept_count;
            }
            else if (this->touches[i].is_swapped != this->touches[head].is_swapped)
            {
                continue;
            }
            this->touches[kept_count] = this->touches[i];
            ++kept_count;
        }
        this->touches.resize(kept_count);

        this->step_list.rows.clear();
        this->step_list.points.clear();
        this->next.clear();
        size_t previous_index = 0;
        for (size_t begin = 0, end = 0; begin < this->touches.size(); begin = end)
        {
            end = begin + 1;
            while (end < this->touches.size() && is_same_pair(this->touches[begin], this->touches[end]))
            {
                ++end;
            }
            const std::span<const Touch> faces(this->touches.data() + begin, end - begin);
            const Touch& touch = faces[0];
            while (previous_index < this->previous.size() && is_pair_less(this->previous[previous_index], touch.pair))
            {
                this->HandleGonePair(physics, this->previous[previous_index]);
                ++previous_index;
            }
            const bool was_touching =
                previous_index < this->previous.size() && !is_pair_less(touch.pair, this->previous[previous_index]);
            if (was_touching)
            {
                ++previous_index;
            }
            else
            {
                this->AddRow(touch.pair, PhysicsEventType::Enter, touch.relative_velocity, faces);
            }
            // Trigger は、触れ始めた刻みにも Stay を出す。Collision は出さない。
            if (was_touching || touch.pair.is_trigger)
            {
                this->AddRow(touch.pair, PhysicsEventType::Stay, touch.relative_velocity, faces);
            }
            this->next.push_back(touch.pair);
        }
        for (; previous_index < this->previous.size(); ++previous_index)
        {
            this->HandleGonePair(physics, this->previous[previous_index]);
        }
        // 残した組は、後ろに足したので並べ直す。
        std::sort(this->next.begin(), this->next.end(), is_pair_less);
        this->previous.swap(this->next);

        // 並びの場所が変わるので、点を足し終えてから、知らせを作り直す。
        const uint32_t point_offset = static_cast<uint32_t>(this->frame_list.points.size());
        this->frame_list.points.insert(this->frame_list.points.end(), this->step_list.points.begin(),
                                       this->step_list.points.end());
        for (Row row : this->step_list.rows)
        {
            row.point_begin += point_offset;
            this->frame_list.rows.push_back(row);
        }
        Rebuild(this->step_list);
        Rebuild(this->frame_list);
        ++this->step_index;
    }

    void PhysicsEventLists::Rebuild(List& list)
    {
        const auto get_key = [](const Row& row) {
            return std::tuple(
                std::tie(row.pair.a.entity, row.pair.b.entity, row.pair.a.collider, row.pair.b.collider,
                         row.pair.a.type, row.pair.b.type, row.pair.a.is_character, row.pair.b.is_character, row.step),
                GetTypeOrder(row.type),
                std::tie(row.pair.a.shape_mark, row.pair.b.shape_mark, row.pair.a.motion_mark, row.pair.b.motion_mark));
        };
        // std::stable_sort は、ヒープを確保するので使わない。
        std::sort(list.rows.begin(), list.rows.end(),
                  [&get_key](const Row& a, const Row& b) { return get_key(a) < get_key(b); });
        list.collisions.clear();
        list.triggers.clear();
        for (const Row& row : list.rows)
        {
            if (row.pair.is_trigger)
            {
                list.triggers.push_back(TriggerEvent{row.type, row.pair.a.entity, row.pair.b.entity,
                                                     row.pair.a.collider, row.pair.b.collider, row.step});
                continue;
            }
            list.collisions.push_back(CollisionEvent{
                .type = row.type,
                .entity_a = row.pair.a.entity,
                .entity_b = row.pair.b.entity,
                .collider_a = row.pair.a.collider,
                .collider_b = row.pair.b.collider,
                .contacts = std::span<const ContactPoint>(list.points).subspan(row.point_begin, row.point_count),
                .relative_velocity = row.relative_velocity,
                .step = row.step});
        }
    }

    void PhysicsEventLists::RemoveDestroyed(Scene& scene)
    {
        const auto is_gone = [&scene](const Pair& pair) {
            return !scene.FindEntity(pair.a.entity).has_value() || !scene.FindEntity(pair.b.entity).has_value() ||
                   !scene.FindEntity(pair.a.collider).has_value() || !scene.FindEntity(pair.b.collider).has_value();
        };
        std::erase_if(this->previous, is_gone);
        for (List* const list : {&this->step_list, &this->frame_list})
        {
            std::erase_if(list->rows, [&is_gone](const Row& row) { return is_gone(row.pair); });
            Rebuild(*list);
        }
    }
}
