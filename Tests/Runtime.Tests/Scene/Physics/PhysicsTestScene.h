#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <DirectXMath.h>
#include <doctest/doctest.h>

#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "Core/TaskScheduler.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CapsuleCollider.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/Physics/SphereCollider.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Tests
{
    inline constexpr float PHYSICS_STEP_SECONDS = 0.02f;
    // 重力 -9.81 が 1 刻みで足す速さ。
    inline constexpr float GRAVITY_STEP_SPEED = 0.1962f;

    [[nodiscard]] inline bool IsNear(float a, float b, float tolerance)
    {
        return std::abs(a - b) <= tolerance;
    }

    [[nodiscard]] inline bool IsNear(const Vector3& a, const Vector3& b, float tolerance)
    {
        return IsNear(a.x, b.x, tolerance) && IsNear(a.y, b.y, tolerance) && IsNear(a.z, b.z, tolerance);
    }

    // q と -q は同じ回転として比べる。
    [[nodiscard]] inline bool IsNearRotation(const Quaternion& a, const Quaternion& b, float tolerance)
    {
        const float sign = (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) < 0.0f ? -1.0f : 1.0f;
        return IsNear(a.x, sign * b.x, tolerance) && IsNear(a.y, sign * b.y, tolerance) &&
               IsNear(a.z, sign * b.z, tolerance) && IsNear(a.w, sign * b.w, tolerance);
    }

    template <typename T> [[nodiscard]] bool IsSameBits(const T& a, const T& b)
    {
        return std::memcmp(&a, &b, sizeof(T)) == 0;
    }

    [[nodiscard]] inline Quaternion AxisAngle(const Vector3& axis, float degrees)
    {
        DirectX::XMFLOAT4 stored;
        DirectX::XMStoreFloat4(&stored,
                               DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(axis.x, axis.y, axis.z, 0.0f),
                                                                 DirectX::XMConvertToRadians(degrees)));
        return {stored.x, stored.y, stored.z, stored.w};
    }

    [[nodiscard]] inline Vector3 GetSize(const Bounds& bounds)
    {
        return {bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y, bounds.max.z - bounds.min.z};
    }

    [[nodiscard]] inline Vector3 GetCenter(const Bounds& bounds)
    {
        return {(bounds.max.x + bounds.min.x) * 0.5f, (bounds.max.y + bounds.min.y) * 0.5f,
                (bounds.max.z + bounds.min.z) * 0.5f};
    }

    [[nodiscard]] inline float GetLength(const Vector3& value)
    {
        return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    }

    // Physics の警告とエラーのログを集める。
    class PhysicsLogCapture
    {
      public:
        PhysicsLogCapture()
        {
            this->handle = AddLogSink([this](const LogEntry& entry) {
                if (entry.category != "Physics")
                {
                    return;
                }
                if (entry.level == LogLevel::Warning)
                {
                    this->warnings.push_back(entry.message);
                }
                else if (entry.level == LogLevel::Error)
                {
                    this->errors.push_back(entry.message);
                }
            });
        }

        ~PhysicsLogCapture()
        {
            RemoveLogSink(this->handle);
        }

        PhysicsLogCapture(const PhysicsLogCapture&) = delete;
        PhysicsLogCapture& operator=(const PhysicsLogCapture&) = delete;

        // 両方の言葉を含む警告の数。
        [[nodiscard]] uint32_t Count(std::string_view first, std::string_view second = "") const
        {
            uint32_t count = 0;
            for (const std::string& message : this->warnings)
            {
                if (message.find(first) != std::string::npos && message.find(second) != std::string::npos)
                {
                    ++count;
                }
            }
            return count;
        }

        std::vector<std::string> warnings;
        std::vector<std::string> errors;

      private:
        LogSinkHandle handle = 0;
    };

    // Scene と、登録済みのシステムから作った SystemRunner。どのテストも、本番と同じ SystemRunner::Run を通す。
    class PhysicsTestScene
    {
      public:
        // extra_systems は、登録済みのシステムに足すテスト用のシステム。
        explicit PhysicsTestScene(std::vector<Scene::SystemDesc> extra_systems = {})
            : schedule(Scene::BuildSchedule(AddRegisteredSystems(std::move(extra_systems)))),
              scene(std::make_unique<Scene::Scene>())
        {
            REQUIRE(this->schedule.has_value());
            this->runner = std::make_unique<Scene::SystemRunner>(*this->schedule);
        }

        [[nodiscard]] Scene::Entity Create(const std::string& name, const Vector3& position,
                                           const Quaternion& rotation = {}, const Vector3& scale = {1.0f, 1.0f, 1.0f})
        {
            std::array<uint8_t, Guid::BYTE_COUNT> bytes{};
            ++this->next_guid;
            std::memcpy(bytes.data(), &this->next_guid, sizeof(this->next_guid));
            const auto entity = this->scene->CreateEntity(Guid(bytes));
            REQUIRE(entity.has_value());
            Scene::EntityInfo info;
            info.name = name;
            entity->Add(info);
            entity->Add(Scene::Transform{position, rotation, scale});
            return *entity;
        }

        [[nodiscard]] Scene::Entity CreateChild(Scene::Entity parent, const std::string& name, const Vector3& position,
                                                const Quaternion& rotation = {},
                                                const Vector3& scale = {1.0f, 1.0f, 1.0f})
        {
            const Scene::Entity entity = this->Create(name, position, rotation, scale);
            REQUIRE(this->scene->SetParent(entity, parent, 0xffffffffu).has_value());
            return entity;
        }

        // 大きさ 1 の Box Collider と、既定の Rigidbody を持つ箱。
        [[nodiscard]] Scene::Entity AddBox(const std::string& name, const Vector3& position)
        {
            const Scene::Entity entity = this->Create(name, position);
            entity.Add(Scene::BoxCollider{});
            entity.Add(Scene::Rigidbody{});
            return entity;
        }

        // 上面が y = 0 の床。
        [[nodiscard]] Scene::Entity AddFloor()
        {
            const Scene::Entity entity = this->Create("Floor", {0.0f, -0.5f, 0.0f});
            Scene::BoxCollider collider;
            collider.size = {20.0f, 1.0f, 20.0f};
            entity.Add(collider);
            return entity;
        }

        // 0.02 秒のフレームを count 回、再生中として回す。0.02 秒ちょうどの 1 フレームは 1 刻みになる。
        void Step(int count = 1)
        {
            for (int index = 0; index < count; ++index)
            {
                this->RunFrame(PHYSICS_STEP_SECONDS);
            }
        }

        // 経過時間が seconds の 1 フレームを回す。刻む回数は、ためた時間で決まる。
        // is_playing が偽なら、再生していないフレームとして回す。
        void RunFrame(float seconds, bool is_playing = true)
        {
            this->scheduler.BeginFrame();
            this->runner->Run(
                *this->scene,
                Scene::FrameAdvance{.run_play_only = is_playing, .restarts_play = is_playing && !this->has_run},
                seconds);
            this->has_run = this->has_run || is_playing;
        }

        // 親をたどって求めたワールドの行列。
        [[nodiscard]] DirectX::XMFLOAT4X4 WorldMatrix(Scene::Entity entity)
        {
            const Scene::Transform& transform = entity.Read<Scene::Transform>();
            DirectX::XMFLOAT4X4 matrix =
                Scene::ComposeLocalMatrix(transform.local_scale, transform.local_rotation, transform.local_position);
            if (entity.Has<Scene::Parent>())
            {
                const auto parent = this->scene->FindEntity(entity.Read<Scene::Parent>().parent);
                REQUIRE(parent.has_value());
                matrix = Scene::MultiplyMatrices(matrix, this->WorldMatrix(*parent));
            }
            return matrix;
        }

        [[nodiscard]] Vector3 World(Scene::Entity entity)
        {
            const DirectX::XMFLOAT4X4 matrix = this->WorldMatrix(entity);
            return {matrix._41, matrix._42, matrix._43};
        }

        [[nodiscard]] Scene::Transform& Local(Scene::Entity entity)
        {
            return entity.Get<Scene::Transform>();
        }

        [[nodiscard]] Physics::PhysicsWorld& GetWorld()
        {
            REQUIRE(this->scene->GetPhysicsScene() != nullptr);
            return this->scene->GetPhysicsScene()->GetWorld();
        }

        [[nodiscard]] std::optional<Physics::BodyId> FindBody(Scene::Entity entity)
        {
            REQUIRE(this->scene->GetPhysicsScene() != nullptr);
            return this->scene->GetPhysicsScene()->FindBody(entity.GetGuid());
        }

        [[nodiscard]] Physics::BodyId Body(Scene::Entity entity)
        {
            const std::optional<Physics::BodyId> body = this->FindBody(entity);
            REQUIRE(body.has_value());
            return *body;
        }

        [[nodiscard]] Bounds GetBounds(Scene::Entity entity)
        {
            return this->GetWorld().GetBodyBounds(this->Body(entity));
        }

        [[nodiscard]] Physics::BodyVelocity GetVelocity(Scene::Entity entity)
        {
            return this->GetWorld().GetBodyVelocity(this->Body(entity));
        }

        void SetVelocity(Scene::Entity entity, const Vector3& linear, const Vector3& angular = {})
        {
            this->GetWorld().SetBodyVelocity(this->Body(entity), Physics::BodyVelocity{linear, angular});
        }

        [[nodiscard]] Scene::Scene& GetScene()
        {
            return *this->scene;
        }

        [[nodiscard]] Scene::SystemRunner& GetRunner()
        {
            return *this->runner;
        }

      private:
        [[nodiscard]] static std::vector<Scene::SystemDesc> AddRegisteredSystems(std::vector<Scene::SystemDesc> systems)
        {
            const auto registered = Scene::SystemRegistry::Get().GetSystems();
            systems.insert(systems.end(), registered.begin(), registered.end());
            return systems;
        }

        TaskScheduler scheduler;
        decltype(Scene::BuildSchedule(Scene::SystemRegistry::Get().GetSystems())) schedule;
        std::unique_ptr<Scene::Scene> scene;
        std::unique_ptr<Scene::SystemRunner> runner;
        uint64_t next_guid = 0;
        bool has_run = false;
    };
}
