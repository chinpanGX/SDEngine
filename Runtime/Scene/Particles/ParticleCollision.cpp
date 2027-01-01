#include "pch.h"
#include "Scene/Particles/ParticleCollision.h"

#include "Scene/Particles/ParticleEvaluate.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Particles/ParticleSimulation.h"

namespace SDEngine::Scene
{
    namespace
    {
        // World の当たりで、面から離す長さ（m）。次の検索で、始めから重なっていると見なされないようにするため。
        constexpr float COLLISION_OFFSET = 0.001f;

        [[nodiscard]] bool IsFinite(const Vector3& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        [[nodiscard]] Float3 ToFloat3(const Vector3& value)
        {
            return {value.x, value.y, value.z};
        }

        // from から direction の向きに、amount 倍だけ進めた点。
        [[nodiscard]] Vector3 MoveAlong(const Vector3& from, const Vector3& direction, float amount)
        {
            return {from.x + direction.x * amount, from.y + direction.y * amount, from.z + direction.z * amount};
        }

        [[nodiscard]] float GetRadius(const ParticleSystem& system, const Particle& particle)
        {
            return GetParticleSize(system, particle) * 0.5f *
                   LimitParticleValue(system.collision_radius_scale, PARTICLE_COLLISION_RADIUS_SCALE);
        }

        // 粒の空間と世界の、位置と速度の変換。
        class SpaceConverter
        {
          public:
            explicit SpaceConverter(const ParticleCollider& collider)
                : to_world(collider.to_world), rotation(collider.to_world), scale(collider.scale)
            {
                this->rotation.m[3][0] = 0.0f;
                this->rotation.m[3][1] = 0.0f;
                this->rotation.m[3][2] = 0.0f;
            }

            [[nodiscard]] Vector3 ToWorldPoint(const Vector3& value) const
            {
                return ToVector3(TransformPoint(this->ApplyScale(value), this->to_world));
            }

            [[nodiscard]] Vector3 ToWorldVelocity(const Vector3& value) const
            {
                return ToVector3(TransformPoint(this->ApplyScale(value), this->rotation));
            }

            // 拡大が 0 に近い軸は戻せないので、fallback の値にする。その軸の値は、世界の位置に効かない。
            [[nodiscard]] Vector3 ToParticlePoint(const Vector3& value, const Vector3& fallback) const
            {
                return this->ToParticleVelocity({value.x - this->to_world.m[3][0], value.y - this->to_world.m[3][1],
                                                 value.z - this->to_world.m[3][2]},
                                                fallback);
            }

            [[nodiscard]] Vector3 ToParticleVelocity(const Vector3& value, const Vector3& fallback) const
            {
                const Float3 local = TransformPoint(ToFloat3(value), Transpose(this->rotation));
                const auto divide = [](float divided, float divisor, float replacement) {
                    return std::abs(divisor) < MIN_POSITION_SCALE ? replacement : divided / divisor;
                };
                return {divide(local.x, this->scale.x, fallback.x), divide(local.y, this->scale.y, fallback.y),
                        divide(local.z, this->scale.z, fallback.z)};
            }

          private:
            [[nodiscard]] Float3 ApplyScale(const Vector3& value) const
            {
                return {value.x * this->scale.x, value.y * this->scale.y, value.z * this->scale.z};
            }

            Matrix4x4 to_world;
            Matrix4x4 rotation;
            Vector3 scale;
        };

        struct CollisionRatios
        {
            float dampen = 0.0f;
            float bounce = 1.0f;
            float lifetime_loss = 0.0f;
        };

        // 年齢を種に混ぜて、当たるたびに割合を変える。曲線は、寿命の進みによらず初めの値を使う。
        [[nodiscard]] CollisionRatios EvaluateRatios(const ParticleSystem& system, const Particle& particle)
        {
            const uint32_t seed = MakeParticleSeed(particle.seed, std::bit_cast<uint32_t>(particle.age));
            return {.dampen = EvaluateParticleCurve(system.collision_dampen, 0.0f, seed,
                                                    ParticleRandomItem::CollisionDampen, PARTICLE_COLLISION_DAMPEN),
                    .bounce = EvaluateParticleCurve(system.collision_bounce, 0.0f, seed,
                                                    ParticleRandomItem::CollisionBounce, PARTICLE_COLLISION_BOUNCE),
                    .lifetime_loss = EvaluateParticleCurve(system.collision_lifetime_loss, 0.0f, seed,
                                                           ParticleRandomItem::CollisionLifetimeLoss,
                                                           PARTICLE_COLLISION_LIFETIME_LOSS)};
        }

        void LoseLifetime(float ratio, Particle& particle)
        {
            if (ratio > 0.0f && std::isfinite(particle.lifetime))
            {
                particle.age = std::min(particle.age + ratio * particle.lifetime, particle.lifetime);
            }
        }

        void SetVelocity(const Vector3& total, Particle& particle)
        {
            particle.velocity = {total.x - particle.added_velocity.x, total.y - particle.added_velocity.y,
                                 total.z - particle.added_velocity.z};
        }

        // 当たらなければ、粒を変えずに偽を返す。
        [[nodiscard]] bool HitPlanes(const ParticleSystem& system, const ParticleCollider& collider,
                                     const Vector3& velocity, float seconds, float radius, Particle& particle)
        {
            for (const ParticlePlane& plane : collider.planes)
            {
                const float approach = Dot(ToFloat3(velocity), ToFloat3(plane.normal));
                const float begin = Dot({particle.position.x - plane.point.x, particle.position.y - plane.point.y,
                                         particle.position.z - plane.point.z},
                                        ToFloat3(plane.normal));
                const float touch_seconds = (radius - begin) / approach;
                if (!(begin + approach * seconds < radius) || approach == 0.0f || !std::isfinite(touch_seconds))
                {
                    continue;
                }
                const Vector3 contact = MoveAlong(particle.position, velocity, touch_seconds);
                if (collider.on_hit)
                {
                    const SpaceConverter space(collider);
                    collider.on_hit({.point = space.ToWorldPoint(contact),
                                     .normal = plane.world_normal,
                                     .velocity = space.ToWorldVelocity(velocity),
                                     .entity = plane.entity,
                                     .collider = plane.entity});
                }
                const CollisionRatios ratios = EvaluateRatios(system, particle);
                LoseLifetime(ratios.lifetime_loss, particle);
                const Vector3 reflected = ReflectParticleVelocity(velocity, plane.normal, ratios.dampen, ratios.bounce);
                particle.position = MoveAlong(contact, reflected, seconds - touch_seconds);
                SetVelocity(reflected, particle);
                return true;
            }
            return false;
        }

        struct WorldContact
        {
            ParticleSweepHit hit;
            Vector3 point;
            float seconds = 0.0f;
        };

        [[nodiscard]] std::optional<WorldContact> FindWorldContact(const ParticleSystem& system,
                                                                   const ParticleSweep& sweep, const Vector3& origin,
                                                                   const Vector3& velocity, float seconds, float radius)
        {
            const float speed = Length(ToFloat3(velocity));
            if (!(speed > 0.0f) || !std::isfinite(speed))
            {
                return std::nullopt;
            }
            if (const auto hit = sweep(origin, radius, MoveAlong({}, velocity, seconds)))
            {
                const float touch_seconds = std::min(hit->distance / speed, seconds);
                return WorldContact{
                    .hit = *hit, .point = MoveAlong(origin, velocity, touch_seconds), .seconds = touch_seconds};
            }
            if (!system.size_over_lifetime_enabled || radius <= 0.0f)
            {
                return std::nullopt;
            }
            // 大きくなって面に重なった粒は、検索で見つからない。半分の大きさの球で探し直す。
            const float core_radius = radius * 0.5f;
            const auto hit =
                sweep(origin, core_radius, MoveAlong({}, velocity, (speed * seconds + core_radius) / speed));
            if (!hit.has_value())
            {
                return std::nullopt;
            }
            const float gap =
                -hit->distance * (Dot(ToFloat3(velocity), ToFloat3(hit->normal)) / speed) - (radius - core_radius);
            if (gap >= 0.0f)
            {
                return std::nullopt;
            }
            return WorldContact{.hit = *hit, .point = MoveAlong(origin, hit->normal, -gap)};
        }

        // 当たらなければ、粒を変えずに偽を返す。
        [[nodiscard]] bool HitWorld(const ParticleSystem& system, const ParticleCollider& collider,
                                    const Vector3& velocity, float seconds, float radius, Particle& particle)
        {
            const SpaceConverter space(collider);
            const Vector3 world_velocity = space.ToWorldVelocity(velocity);
            const std::optional<WorldContact> contact = FindWorldContact(
                system, collider.sweep, space.ToWorldPoint(particle.position), world_velocity, seconds, radius);
            if (!contact.has_value())
            {
                return false;
            }
            if (collider.on_hit)
            {
                collider.on_hit({.point = contact->point,
                                 .normal = contact->hit.normal,
                                 .velocity = world_velocity,
                                 .entity = contact->hit.entity,
                                 .collider = contact->hit.collider});
            }
            const CollisionRatios ratios = EvaluateRatios(system, particle);
            LoseLifetime(ratios.lifetime_loss, particle);

            // 次の刻みまでに増える半径の分も離す。離さないと、次の検索で面を抜ける。
            Particle next = particle;
            next.age = std::min(next.age + seconds, next.lifetime);
            const float offset = COLLISION_OFFSET + std::max(GetRadius(system, next) - radius, 0.0f);
            const auto separate = [&](const Vector3& point, const Vector3& normal) {
                float distance = offset;
                // 年齢が飛ぶと離す長さが大きくなり、反対側の Collider へ入ることがある。
                if (ratios.lifetime_loss > 0.0f && offset > COLLISION_OFFSET)
                {
                    if (const auto blocked = collider.sweep(point, radius, MoveAlong({}, normal, offset)))
                    {
                        distance = std::max(blocked->distance - COLLISION_OFFSET, 0.0f);
                    }
                }
                return MoveAlong(point, normal, distance);
            };

            Vector3 position = separate(contact->point, contact->hit.normal);
            const Vector3 reflected =
                ReflectParticleVelocity(world_velocity, contact->hit.normal, ratios.dampen, ratios.bounce);
            const Vector3 rest = MoveAlong({}, reflected, seconds - contact->seconds);
            const float rest_length = Length(ToFloat3(rest));
            if (rest_length > 0.0f)
            {
                const auto blocked = collider.sweep(position, radius, rest);
                position = blocked.has_value()
                               ? separate(MoveAlong(position, rest, blocked->distance / rest_length), blocked->normal)
                               : MoveAlong(position, rest, 1.0f);
            }
            particle.position = space.ToParticlePoint(position, MoveAlong(particle.position, velocity, seconds));
            SetVelocity(space.ToParticleVelocity(reflected, velocity), particle);
            return true;
        }
    }

    Vector3 ReflectParticleVelocity(const Vector3& velocity, const Vector3& normal, float dampen, float bounce)
    {
        const Vector3 reflected =
            MoveAlong(velocity, normal, -(1.0f + bounce) * Dot(ToFloat3(velocity), ToFloat3(normal)));
        return MoveAlong({}, reflected, 1.0f - dampen);
    }

    bool MoveWithCollision(const ParticleSystem& system, const ParticleCollider& collider,
                           const Vector3& total_velocity, float seconds, Particle& particle)
    {
        if (seconds <= 0.0f)
        {
            return false;
        }
        const float radius = GetRadius(system, particle);
        // 壊れた値の粒は、当てずに動かす。検索に渡すことも、捨てることもしない。
        if (IsFinite(particle.position) && IsFinite(total_velocity) && std::isfinite(radius))
        {
            const bool has_hit = collider.sweep
                                     ? HitWorld(system, collider, total_velocity, seconds, radius, particle)
                                     : HitPlanes(system, collider, total_velocity, seconds, radius, particle);
            if (has_hit)
            {
                return true;
            }
        }
        particle.position = MoveAlong(particle.position, total_velocity, seconds);
        return false;
    }
}
