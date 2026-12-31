#include "pch.h"
#include "Scene/Physics/CharacterControl.h"

#include "Scene/Physics/CharacterController.h"
#include "Scene/Physics/CharacterScene.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] bool HasController(const Entity& entity)
        {
            return entity.IsValid() && entity.Has<CharacterController>();
        }
    }

    CharacterControl::CharacterControl(Scene& target_scene, Entity target_entity)
        : scene(target_scene), entity(target_entity)
    {
    }

    CollisionSides CharacterControl::Move(const Vector3& motion)
    {
        if (!HasController(this->entity))
        {
            return {};
        }
        PhysicsScene* const physics = FindQueryScene(this->scene);
        return physics != nullptr ? physics->GetCharacters().Move(this->scene, *physics, this->entity, motion)
                                  : CollisionSides{};
    }

    bool CharacterControl::SimpleMove(const Vector3& speed)
    {
        if (!HasController(this->entity))
        {
            return false;
        }
        PhysicsScene* const physics = FindQueryScene(this->scene);
        return physics != nullptr && physics->GetCharacters().SimpleMove(this->scene, *physics, this->entity, speed);
    }

    bool CharacterControl::IsGrounded() const
    {
        PhysicsScene* const physics = this->scene.GetPhysicsScene();
        return physics != nullptr && HasController(this->entity) &&
               physics->GetCharacters().IsGrounded(this->entity.GetGuid());
    }

    std::span<const CharacterHit> CharacterControl::GetHits() const
    {
        PhysicsScene* const physics = this->scene.GetPhysicsScene();
        if (physics == nullptr || !HasController(this->entity))
        {
            return {};
        }
        return physics->GetCharacters().GetHits(this->scene, this->entity);
    }
}
