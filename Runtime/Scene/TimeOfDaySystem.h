#pragma once

#include <optional>
#include <vector>

#include "Core/Guid.h"
#include "Scene/Entity.h"
#include "Scene/SunLight.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // Hierarchy の順で最初の Time Of Day を持つエンティティ。stack は走査用の使い回しの置き場。
    std::optional<Entity> FindFirstTimeOfDay(Scene& scene, std::vector<Guid>& stack);

    // Time Of Day の時刻を進め、Sun Source の Directional Light の向きを時刻に合わせる（FR-TOD-02。D-TOD-03）。
    // 再生中だけ時刻を進め、停止中は今の時刻に向きだけ合わせる（D-ECS-09）。
    // Time Of Day が 2 つ以上あるときは Hierarchy の順で最初の 1 つだけを使い、Sun Source が Directional
    // Light でないときは向きを変えない。どちらも状態が続くあいだは警告を 1 回だけ出す。
    // 走査用のスタックはメンバに持って使い回し、定常状態ではヒープを確保しない（D-ENG-37）。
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
