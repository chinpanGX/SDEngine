#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // スクリプトが is_on を書き換えたあとに、グループの中のオンを 1 つに整えて、印の UiGraphicTint に見え方を書く。
    // グループを整えるのは再生中だけ。停止中は、編集した値を変えずに、印だけを合わせる。
    class UiToggleVisualSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // Hierarchy をたどるときの積み場所。使い回す。
        std::vector<Guid> walk_stack;
    };
}
