#pragma once

#include <cstdint>
#include <span>

#include "Scene/Entity.h"
#include "Scene/Particles/ParticleSimulation.h"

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

        // 粒を、古い順に写す。写した数を返す。particles より粒が多ければ、先頭から入る分だけ。
        // 位置と速度は、Simulation Space の値。Local なら部品から見た値で、拡大を掛ける前。
        // velocity に、Velocity over Lifetime と Noise の分は入らない。
        // 残りの寿命は lifetime - age。今の大きさと色は、GetParticleSize と GetParticleColor で求める。
        uint32_t GetParticles(std::span<Particle> particles) const;

        // 粒を、渡したものに全部置き換える。並びは渡した順。空なら、全部消える。再生の状態は変えない。
        // Max Particles を超えても全部入る。超えているあいだは、新しい粒が出ない。
        // age が lifetime 以上の粒は入れない。lifetime が 0 の粒は入り、次の更新で消える。
        // 有限でない値の粒も入る。age か lifetime が NaN の粒と、lifetime が正の無限大の粒は、寿命では消えない。
        // 有限でない値の粒は描かない。lifetime が正の無限大の粒は描く。
        void SetParticles(std::span<const Particle> particles);

      private:
        Scene& scene;
        Entity entity;
    };
}
