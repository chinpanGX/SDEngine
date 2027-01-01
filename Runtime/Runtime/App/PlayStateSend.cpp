#include "Runtime/App/PlayStateSend.h"

#include <optional>

#include "Runtime/App/AppCommon.h"
#include "Runtime/App/FrameLoop.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/ScriptTimeOfDayFields.h"
#include "Scene/NamedFieldAccess.h"
#include "Scene/PlayState.h"

namespace SDEngine::App
{
    namespace
    {
        // 再生中の時刻をエディタへ返す（Inspector の表示だけに使う）。停止と一時停止では送らない。
        void SendPlayValues(FrameContext& context)
        {
            auto& sender = context.debug.play_values_sender;
            if (!sender)
            {
                return;
            }
            Scene::Scene& scene = context.scene.scene_holder.Get();
            if (context.scene.play_controller.GetState() != Scene::PlayState::Playing)
            {
                sender->Reset();
                return;
            }
            using namespace TimeOfDayFields;
            const auto clock = Scene::FindFirstWithComponent(scene, COMPONENT, context.debug.play_values_stack);
            if (const auto time = clock ? Scene::ReadFloatField(*clock, COMPONENT, TIME) : std::nullopt)
            {
                sender->Update(FrameClock::now(), clock->GetGuid(), *time);
            }
        }
    } // namespace

    void SendPlayStateToEditor(FrameContext& context)
    {
        SendPlayValues(context);
        if (auto& sender = context.debug.play_hierarchy_sender)
        {
            sender->Update(FrameClock::now(), context.scene.scene_holder.Get(), context.scene.scene_manager,
                           context.scene.play_controller.GetState());
        }
        if (auto& sender = context.debug.play_entity_sender)
        {
            sender->Update(FrameClock::now(), context.scene.scene_holder.Get(), GetRenderExtractContext().selection,
                           context.scene.play_controller.GetState());
        }
    }
} // namespace SDEngine::App
