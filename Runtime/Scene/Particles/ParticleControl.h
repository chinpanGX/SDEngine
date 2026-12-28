#pragma once

#include <cstdint>

#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    enum class ParticleStopMode : uint8_t
    {
        // 出すのをやめる。残った粒は、寿命で消える。
        StopEmitting,
        // 出すのをやめて、粒もすぐ全部消す。
        StopEmittingAndClear,
    };

    enum class ParticleTargets : uint8_t
    {
        SelfOnly,
        // 自分と、階層の下の全部。間に Particle System の無いエンティティがあっても、その下まで効く。
        WithChildren,
    };

    // Particle System を 1 つ動かす入口。値を持たないので、その場で作って使う。覚えておかない。
    // メインスレッドで、システムの Update から呼ぶ。ParticleSystemSystem より前に呼べば、同じフレームに効く。
    // エンティティが無い、部品が無い、部品が無効なら、何もせず、子にも効かせない。読む関数は、偽か 0 を返す。
    // このとき、どの関数も、同じ相手と同じ理由の警告を、合わせて 1 回だけ出す。
    class ParticleControl
    {
      public:
        ParticleControl(Scene& target_scene, Entity target_entity);

        // 一時停止からは続きを出す。ほかは、粒を残して時刻 0 から出し直す。
        void Play(ParticleTargets targets = ParticleTargets::WithChildren);
        void Pause(ParticleTargets targets = ParticleTargets::WithChildren);
        void Stop(ParticleTargets targets = ParticleTargets::WithChildren,
                  ParticleStopMode mode = ParticleStopMode::StopEmitting);
        // 粒だけを消す。出しているなら、出し続ける。
        void Clear(ParticleTargets targets = ParticleTargets::WithChildren);
        // 粒をその場で出す。Max Particles は超えない。止まっているか一時停止なら、時間では出さずに動かす。
        void Emit(uint32_t count);

        // 出すのをやめても、粒が残っていれば真。一時停止では偽。
        [[nodiscard]] bool IsPlaying() const;
        [[nodiscard]] bool IsEmitting() const;
        // 再生中か、一時停止か、粒が残っていれば真。
        [[nodiscard]] bool IsAlive(ParticleTargets targets = ParticleTargets::WithChildren) const;
        [[nodiscard]] uint32_t GetParticleCount() const;

      private:
        Scene& scene;
        Entity entity;
    };
}
