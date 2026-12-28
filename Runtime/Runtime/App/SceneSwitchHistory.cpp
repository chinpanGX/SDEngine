#include "Runtime/App/SceneSwitchHistory.h"

#include "Runtime/App/SceneView.h"

namespace SDEngine::App
{
    bool DiscardHistoryAfterSwitch(SceneView& view, uint32_t switch_count, uint32_t& seen_switch_count)
    {
        if (switch_count == seen_switch_count)
        {
            return false;
        }
        seen_switch_count = switch_count;
        // 描画の一式をまだ作っていなければ、捨てる物が無い。
        if (view.deferred != nullptr)
        {
            view.deferred->DiscardHistory(view.game_view_state.get());
        }
        view.main_history.Discard();
        view.game_history.Discard();
        return true;
    }
}
