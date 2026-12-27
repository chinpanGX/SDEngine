#include "Runtime/App/UiRecord.h"

#include "Runtime/App/FrameContent.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/App/SceneViewTools.h"

namespace SDEngine::App
{
    void UpdateUiScreenSize(FrameContext& context)
    {
        RenderHardwareInterface::SwapChain& swap_chain = context.ActiveSwapChain();
        context.ui_screen_size = ChooseUiScreenSize({
            .has_game_surface = context.view_tools.game_surface.has_value(),
            .game_view = GetGameViewLayout(context),
            .back_buffer = {swap_chain.GetWidth(), swap_chain.GetHeight()},
            .last = context.ui_screen_size,
        });
        context.scene.scene_holder.Get().SetUiScreenSize(context.ui_screen_size);
    }
} // namespace SDEngine::App
