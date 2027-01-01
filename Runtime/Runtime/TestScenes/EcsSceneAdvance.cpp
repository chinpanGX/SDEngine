#include "Runtime/TestScenes/EcsSceneRun.h"

#include <array>

#include "Core/Log.h"
#include "Runtime/DemoRunStats.h"
#include "Runtime/ScriptTimeOfDayFields.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/MainCamera.h"
#include "Scene/NamedFieldAccess.h"
#include "Scene/SystemRunner.h"
#include "Scene/Transform.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // --camera-motion。描くカメラ（RenderExtractSystem と同じ選び方: Tag が MainCamera のカメラ、
        // 無ければ最初の有効でアクティブなカメラ）の位置に motion を足す。
        // ローカルの位置に足すので、親の無いカメラでだけ世界の移動量と一致する。親付きのカメラを動かす
        // テストシーンができたら、親の行列で戻して足す。
        void MoveDrawnCamera(Scene::Scene& scene, const std::array<float, 3>& motion)
        {
            const auto is_drawable = [](Scene::Entity entity) {
                return entity.Read<Scene::Camera>().enabled &&
                       (!entity.Has<Scene::EntityInfo>() || entity.Read<Scene::EntityInfo>().is_active);
            };
            std::optional<Scene::Entity> target = Scene::FindMainCamera(scene);
            if (!target)
            {
                scene.ForEach<Scene::Camera>([&](Scene::Entity entity) {
                    if (!target && is_drawable(entity))
                    {
                        target = entity;
                    }
                });
            }
            if (!target || !target->Has<Scene::Transform>())
            {
                return;
            }
            Scene::Transform& transform = target->Get<Scene::Transform>();
            transform.local_position.x += motion[0];
            transform.local_position.y += motion[1];
            transform.local_position.z += motion[2];
        }
    }

    Result<void> EcsSceneRun::AdvanceScene(uint32_t frame)
    {
        // システムの実行: Transform の計算（Simulation）のあと、描画データの取り出し（Presentation）。
        const bool playing = this->is_playing || (this->play_after_pose && frame >= 1);
        // 最初のフレームは保存したシーンの位置で描き、2 フレーム目から動かす（前のフレームとの差が motion
        // になる）。
        if (this->request.camera_motion && frame >= 1)
        {
            auto motion = *this->request.camera_motion;
            // 長時間の確保計測でも被写体を視野に保つため、画像テストの最初の2位置を往復する。
            if (this->request.count_allocations && frame % 2 == 0)
            {
                for (float& component : motion)
                {
                    component = -component;
                }
            }
            MoveDrawnCamera(this->scene, motion);
        }
        // アップスケール中も、UI は内部解像度でなく出力の大きさに置く。
        this->scene.SetUiScreenSize(this->options.ui_as_board ? Scene::UiScreenSize{}
                                                              : Scene::UiScreenSize{this->width, this->height});
        Scene::PlayInput* input = nullptr;
        if (!this->options.play_events.empty())
        {
            input = &this->play_input;
            if (frame == 0)
            {
                this->play_input.collector.Collect(this->options.play_events);
            }
        }
        const uint32_t switches_before = this->scene_manager.GetSwitchCount();
        if (this->request.fixed_delta)
        {
            float delta = static_cast<float>(*this->request.fixed_delta);
            if (this->counts_time_of_day && frame == 0)
            {
                delta = 0.0f;
            }
            else if (this->counts_time_of_day)
            {
                // 1 つ前のフレームの時刻に戻してから、システムに 1 回分だけ進めさせる。
                Scene::CollectWithComponent(this->scene, TimeOfDayFields::COMPONENT, this->clocks);
                for (size_t index = 0; index < this->clocks.size(); ++index)
                {
                    const float previous = DemoRunFrameTime(this->day_start_times[index], frame - 1,
                                                            *this->request.fixed_delta, this->request.day_length);
                    Scene::WriteFloatField(this->clocks[index], TimeOfDayFields::COMPONENT, TimeOfDayFields::TIME,
                                           previous >= 1.0f ? 0.0f : previous);
                }
            }
            // ワーカーが読み終えた音を受け取る。ヘッドレスの実行は、ファイルの変更を見張らない。
            this->audio_clip_library->Update({});
            this->system_runner->Run(this->scene, Scene::FrameAdvance{.run_play_only = playing}, delta, input);
        }
        else
        {
            // ワーカーが読み終えた音を受け取る。ヘッドレスの実行は、ファイルの変更を見張らない。
            this->audio_clip_library->Update({});
            this->system_runner->Run(this->scene, Scene::FrameAdvance{.run_play_only = playing}, input);
        }
        this->switched_this_frame = this->scene_manager.GetSwitchCount() != switches_before;
        // シーンを足すか閉じただけのフレームでも、控えを捨てる。足したシーンに Time Of Day があると、clocks が
        // day_start_times より多くなる。閉じると、控えたエンティティが無くなる。
        if (!this->scene_manager.GetSceneEvents().empty())
        {
            this->ResetSwitchedState();
        }
        const bool has_camera = static_cast<bool>(this->extract.scene.camera);
        if (this->extract.ui.IsEmpty())
        {
            if (this->extract.scene.meshes.empty() || !has_camera)
            {
                LogError("シーンから描くものを取り出せなかった（メッシュかカメラが無い）");
                return std::unexpected(E_FAIL);
            }
        }
        // UI だけの絵には、シーンの色、モーションベクトル、後処理の入力が無い。
        else if (!has_camera && (this->request.capture_motion_vectors || this->request.exposure_report ||
                                 this->request.indirect_diffuse_frames > 0 || this->frame_statistics))
        {
            LogError("カメラが無いので、シーンの絵を読む検査を実行できない");
            return std::unexpected(E_FAIL);
        }
        return {};
    }
}
