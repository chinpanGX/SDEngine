#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // 番号は Unity と同じ。
    enum class ForceMode : int32_t
    {
        // 続けて加える力。質量で割り、1 刻みの時間を掛ける。
        Force = 0,
        // 一度に加える力。質量で割る。
        Impulse = 1,
        // 速度をそのまま足す。
        VelocityChange = 2,
        // 続けて加える加速度。1 刻みの時間を掛ける。
        Acceleration = 5
    };

    // Rigidbody の体を 1 つ動かす入口。値を持たないので、その場で作って使う。覚えておかない。
    // メインスレッドで、システムの Update から呼ぶ。どの値もワールドの座標。単位は N、m、s、rad。
    // エンティティが無い、Rigidbody が無い、非アクティブなら、何もしない。読む関数は、偽か 0 を返す。
    // 数でない値と無限大は使わず、警告を 1 回だけ出す。
    class RigidbodyControl
    {
      public:
        RigidbodyControl(Scene& target_scene, Entity target_entity);

        // 加えた分をためて、次の刻みで使う。Kinematic の体では、何もしない。0 でない力は、眠った体をすぐ起こす。
        void AddForce(const Vector3& force, ForceMode mode = ForceMode::Force);
        void AddTorque(const Vector3& torque, ForceMode mode = ForceMode::Force);
        void AddForceAtPosition(const Vector3& force, const Vector3& position, ForceMode mode = ForceMode::Force);

        [[nodiscard]] Vector3 GetLinearVelocity() const;
        // すぐ変わり、体を起こす。Kinematic の体では何もせず、警告を 1 回だけ出す。
        void SetLinearVelocity(const Vector3& velocity);
        [[nodiscard]] Vector3 GetAngularVelocity() const;
        void SetAngularVelocity(const Vector3& velocity);

        // Kinematic の体は、次の刻みで着くように、速度を持って動く。上の物も一緒に動く。
        // Kinematic でない体は、すぐ移る。速度は残る。
        void MovePosition(const Vector3& position);
        void MoveRotation(const Quaternion& rotation);

        // 速度と、ためた力を捨てる。Sleep と WakeUp は、Kinematic の体では何もしない。
        void Sleep();
        void WakeUp();
        // Kinematic の体は、動かすとき以外は真。
        [[nodiscard]] bool IsSleeping() const;

      private:
        Scene& scene;
        Entity entity;
    };
}
