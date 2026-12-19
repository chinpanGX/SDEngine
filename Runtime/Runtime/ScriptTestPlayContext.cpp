#include "Runtime/ScriptTestPlayContext.h"

#include <utility>

#include "Core/TaskScheduler.h"
#include "Scene/PlayController.h"
#include "Scene/TransformSystem.h"

namespace SDEngine
{
    RuntimePlayContext::RuntimePlayContext(std::filesystem::path project_directory,
                                           const Scene::SystemSchedule& schedule,
                                           const Asset::PrefabTextSource& prefabs,
                                           const Asset::ScriptTypeSource& scripts)
        : project_directory(std::move(project_directory)), prefabs(prefabs), scripts(scripts), runner(schedule)
    {
    }

    Result<void, Scene::SceneLoadError> RuntimePlayContext::LoadScene(std::string_view path)
    {
        auto loaded = Testing::LoadSceneFile(this->scene, this->project_directory, path, this->prefabs, this->scripts);
        if (loaded)
        {
            // エディタでは、再生の前からワールドの行列がある。そろえないと、行列を作るシステムより前に動く
            // システムが、最初のフレームで単位行列を読む。
            Scene::UpdateTransforms(this->scene);
        }
        return loaded;
    }

    void RuntimePlayContext::Step(uint32_t frame_count)
    {
        for (uint32_t index = 0; index < frame_count; ++index)
        {
            TaskScheduler::GetCurrent().BeginFrame();
            // 経過時間を渡さない Run は実時間を測るので、結果が毎回変わる。
            this->runner.Run(this->scene, Scene::FrameAdvance{.run_play_only = true}, Scene::STEP_DELTA_SECONDS);
            this->scene.FlushEntityCommands(this->prefabs, this->scripts);
            ++this->stepped_frames;
        }
    }

    Scene::Scene& RuntimePlayContext::GetScene()
    {
        return this->scene;
    }

    uint32_t RuntimePlayContext::GetFrameCount() const
    {
        return this->stepped_frames;
    }
}
