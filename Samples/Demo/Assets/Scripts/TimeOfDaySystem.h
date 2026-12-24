#pragma once

#include <optional>
#include <vector>

#include "Core/Guid.h"
#include "Scene/Entity.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // CheckSunSourceMismatch
    // の状態。警告を出したか（同じ状態が続くあいだ繰り返さない）と、走査用のスタック（使い回す）。
    struct SunSourceMismatchState
    {
        bool warned = false;
        std::vector<Guid> stack;
    };

    // Lighting の Sun Source（ResolveSunLight の結果）と、Hierarchy の順で最初の Time Of Day の Sun Source が別の
    // ライトを指すとき、Console に警告を 1 回出す。直るまで繰り返さない。定常状態ではヒープを確保しない。
    void CheckSunSourceMismatch(Scene& scene, SunSourceMismatchState& state);

    // Hierarchy の順で最初の Time Of Day を持つエンティティ。stack は走査用の使い回しの置き場。
    std::optional<Entity> FindFirstTimeOfDay(Scene& scene, std::vector<Guid>& stack);

    // すべての Time Of Day の時刻を time（0〜1）にして、固定する（FR-DEMO-02）。固定中の TimeOfDaySystem は、
    // 再生中も時刻を進めず、停止中も太陽の向きを時刻に合わせる。
    void SetFixedTimeOfDay(Scene& scene, float time);

    // Time Of Day の時刻を進め、Sun Source の Directional Light の向きを時刻に合わせる。
    // 再生中だけ時刻を進め、停止中は今の時刻に向きだけ合わせる。
    // Time Of Day が 2 つ以上あるときは Hierarchy の順で最初の 1 つだけを使い、Sun Source が Directional
    // Light でないときは向きを変えない。どちらも状態が続くあいだは警告を 1 回だけ出す。
    // 走査用のスタックはメンバに持って使い回し、定常状態ではヒープを確保しない。
    class TimeOfDaySystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        std::vector<Guid> stack;
        SunSourceMismatchState sun_mismatch;
        bool warned_multiple = false;
        bool warned_not_directional = false;
    };
}
