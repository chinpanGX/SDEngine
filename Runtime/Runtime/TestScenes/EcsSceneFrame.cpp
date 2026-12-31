#include "Runtime/TestScenes/EcsSceneRun.h"

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "Core/Log.h"
#include "RenderGraph/RenderGraphSnapshotJson.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/UI/UiRenderer.h"
#include "Runtime/App/FrameContent.h"
#include "Runtime/DemoRunStats.h"
#include "Runtime/ScriptTimeOfDayFields.h"
#include "Runtime/TestScenes/UiHandlesClient.h"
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
        // 板の絵には、World Space の UI を入れない。
        void SetUi(RenderPipeline::RenderView& view, const RenderPipeline::UiDrawList& ui,
                   const std::optional<RenderPipeline::RenderCamera>& camera, bool is_board)
        {
            view.ui = &ui;
            view.draw_world_ui = App::ShouldDrawWorldUi(camera, is_board);
        }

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
        if (this->switched_this_frame)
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

    Result<void> EcsSceneRun::BuildFrameGraph(uint32_t frame)
    {
        // グラフのラムダは、メンバではなく、ここのポインタを値で捕まえる。
        RenderPipeline::EditorMeshRenderer* renderer_pointer = this->renderer.get();
        Rhi::Texture* depth_pointer = this->depth.get();
        ModelLibrary* library_pointer = &*this->library;
        const RenderPipeline::RenderScene* scene_pointer = &this->extract.scene;
        // Profile の無いシーンには渡さない。渡すと、Render の中の既定の Volume ではなく、更新していない VolumeStack
        // で描く。
        const RenderPipeline::VolumeStack* volume_pointer =
            this->volume_profile || this->options.post_process_from_scene_volumes ? &this->volume_stack : nullptr;
        this->graph.Reset();
        // 出力は、グラフのあとで読み戻すので CopySource で終える。次のフレームは、その状態から始まる。
        const RenderGraph::TextureHandle output = this->graph.ImportTexture(
            "Output", {.width = this->width,
                       .height = this->height,
                       .format = Rhi::Format::Rgba8Unorm,
                       .initial_state = frame == 0 ? Rhi::ResourceState::RenderTarget : Rhi::ResourceState::CopySource,
                       .final_state = Rhi::ResourceState::CopySource});
        this->graph.SetImportedTexture(output, *this->target);
        this->graph.AddPass(
            "Clear", [output](RenderGraph::RenderGraphBuilder& builder) { builder.Write(output); },
            [output](RenderGraph::RenderGraphContext& context) {
                context.GetCommandList().ClearRenderTarget(context.GetTexture(output), DEFAULT_CLEAR_COLOR);
            });
        if (!scene_pointer->camera && !this->extract.ui.IsEmpty())
        {
            RenderPipeline::RenderView ui_view;
            ui_view.width = this->internal_size.x;
            ui_view.height = this->internal_size.y;
            if (this->upscaling)
            {
                ui_view.output_width = this->width;
                ui_view.output_height = this->height;
            }
            ui_view.ui = &this->extract.ui;
            // カメラが戻ったときに古い履歴を使わせないため、アンチエイリアスの種類によらず渡す。
            ui_view.temporal_history = &this->view_history;
            this->deferred->RenderUiOnly(this->graph, ui_view, *this->material_cache, output);
            // 深度をクリアしていないので、Editor Overlay と ImGui は足さない。
            return {};
        }
        // 描画のパス（Depth Prepass、GBuffer、Deferred Lighting、仮の出力）。
        RenderPipeline::RenderView render_view =
            RenderPipeline::MakeRenderView(*scene_pointer, this->internal_size.x, this->internal_size.y, depth_pointer);
        if (this->upscaling)
        {
            render_view.output_width = this->width;
            render_view.output_height = this->height;
            render_view.temporal_history = &this->view_history;
        }
        else if (this->request.render_scale ||
                 render_view.anti_aliasing != RenderPipeline::AntiAliasingMode::TemporalAntiAliasing)
        {
            // 履歴が無いと SSR のパスが足されない。倍率を指定しない TAA のカメラには渡さない（渡すと
            // TAA が掛かり、ヘッドレスの今までの絵が変わるため）。倍率を指定したときは 1 倍でも渡す
            // （アップスケールした絵と比べる 1 倍の絵に、同じく TAA を掛けるため）。
            render_view.temporal_history = &this->view_history;
        }
        render_view.draw_mode = this->request.draw_mode;
        render_view.debug_view_mode = this->request.debug_view_mode;
        render_view.overlay_exposure_histogram = true; // ヘッドレスの最終出力にも重ねる
        SetUi(render_view, this->extract.ui, scene_pointer->camera, this->options.ui_as_board);
        render_view.particle_materials = this->particle_materials.get();
        Matrix4x4 ui_board;
        if (this->options.ui_as_board && render_view.camera)
        {
            ui_board = RenderPipeline::MakeUiBoardMatrix(*render_view.camera, this->width, this->height,
                                                         this->scene.GetUiScreenSize().height);
            render_view.ui_pixel_to_clip = &ui_board;
        }
        if (this->options.post_process_from_scene_volumes && render_view.camera && scene_pointer->camera)
        {
            const auto& eye = render_view.camera->position;
            this->volume_manager.Update(this->volume_stack, scene_pointer->volumes, Vector3{eye.x, eye.y, eye.z},
                                        LayerMask{scene_pointer->camera->volume_mask});
        }
        else if (volume_pointer)
        {
            this->volume_manager.Update(this->volume_stack, {}, Vector3{}, LayerMask{});
        }
        this->deferred->Render(this->graph, *scene_pointer, render_view, this->library->GetGpuModels(),
                               *this->material_cache, output, volume_pointer);
        // アップスケール中は深度が内部解像度で出力と大きさが合わないため、Editor Overlay を描かない。
        // オーバーレイ付きのアップスケールの絵が要るようになったら、出力の大きさの深度を別に持つ。
        if (this->overlay && !this->upscaling)
        {
            // 描画の最後の Editor Overlay（グリッド、選択アウトライン）と ImGui（アイコン）のパス。
            RenderPipeline::EditorOverlay* overlay_pointer = this->overlay.get();
            const bool draw_volumes = this->options.draw_volume_gizmos;
            const bool draw_outline = this->options.draw_selection_outline;
            this->graph.AddPass(
                "Editor Overlay", [output](RenderGraph::RenderGraphBuilder& builder) { builder.Write(output); },
                [output, overlay_pointer, renderer_pointer, depth_pointer, library_pointer, scene_pointer, draw_volumes,
                 draw_outline](RenderGraph::RenderGraphContext& context) {
                    overlay_pointer->RenderOverlay(
                        *scene_pointer, library_pointer->GetGpuModels(), *renderer_pointer, context.GetTexture(output),
                        *depth_pointer, {.draw_selection_outline = draw_outline, .draw_volumes = draw_volumes});
                });
            RenderPipeline::IImGuiClient* client_pointer = GetUiHandlesClient(
                this->ui_handles_client, this->options.ui_handles, this->scene, this->extract.selection);
            this->graph.AddPass(
                "ImGui", [output](RenderGraph::RenderGraphBuilder& builder) { builder.Write(output); },
                [output, overlay_pointer, scene_pointer, client_pointer](RenderGraph::RenderGraphContext& context) {
                    overlay_pointer->RenderImGui(*scene_pointer, context.GetTexture(output),
                                                 {.imgui_client = client_pointer});
                });
        }
        if (this->motion_readback)
        {
            const RenderGraph::TextureHandle motion = this->deferred->GetGBufferTargets().motion_vectors;
            const Rhi::ReadbackBuffer* motion_target = this->motion_readback.get();
            this->graph.AddPass(
                "Readback Motion Vectors",
                [motion](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(motion, RenderGraph::Access::CopySource);
                    builder.AllowPassCulling(false);
                },
                [motion, motion_target](RenderGraph::RenderGraphContext& context) {
                    context.GetCommandList().CopyTextureRegionToReadback(context.GetTexture(motion), 0, 0,
                                                                         *motion_target);
                });
        }
        if (this->exposure_color_readback)
        {
            const RenderGraph::TextureHandle scene_color = this->deferred->GetSceneColor();
            const Rhi::ReadbackBuffer* color_target = this->exposure_color_readback.get();
            this->graph.AddPass(
                "Readback Scene Color",
                [scene_color](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(scene_color, RenderGraph::Access::CopySource);
                    builder.AllowPassCulling(false);
                },
                [scene_color, color_target](RenderGraph::RenderGraphContext& context) {
                    context.GetCommandList().CopyTextureRegionToReadback(context.GetTexture(scene_color), 0, 0,
                                                                         *color_target);
                });
        }
        if (this->frame_statistics)
        {
            const RenderGraph::TextureHandle final_input = this->deferred->GetFinalInput();
            if (!final_input.IsValid())
            {
                LogError("後処理を通らないシーンなので、フレームの統計を数えられない");
                return std::unexpected(E_FAIL);
            }
            RenderPipeline::AddFrameStatisticsPass(this->graph, *this->frame_statistics, *this->heap,
                                                   *this->statistics_root, final_input, this->width, this->height);
        }
        return {};
    }

    Result<void> EcsSceneRun::RecordFrame(uint32_t frame)
    {
        auto recorded = this->frames->BeginFrame();
        if (recorded)
        {
            this->textures->Collect();
            this->uploader->Collect();
            this->UpdateScenePreload();
            if (const auto uploaded = this->library->UploadPending(*this->uploader); !uploaded)
            {
                return std::unexpected(uploaded.error());
            }
            // 撮る画像に字の欠けを残さないよう、字がそろうまで待つ。失敗しても、文字が出ないだけで続ける
            // （ログは、描画の側が出す）。
            (void)this->deferred->PrepareUiGlyphs(this->extract.ui, RenderPipeline::GlyphWait::All);
            Rhi::CommandList& commands = this->frames->GetCommandList();
            // 前のシーンの履歴を、このフレームのどの描画にも使わせない。
            if (this->switched_this_frame)
            {
                this->deferred->DiscardHistory(nullptr);
                this->view_history.Discard();
                LogInfo(std::format("シーンを切り替えたので、描画の履歴を捨てた: {}",
                                    this->scene_manager.GetActiveScene().path));
            }
            // Reflection Probe は、変わったときだけ、メインの描画の前に 6 面を撮る。
            if (const auto captured = this->deferred->CaptureReflectionProbes(
                    commands, this->extract.scene, this->library->GetGpuModels(), *this->material_cache);
                !captured)
            {
                LogError(std::format("Reflection Probe を撮れない: 0x{:08X}", static_cast<uint32_t>(captured.error())));
                return std::unexpected(captured.error());
            }
            if (const auto built = this->BuildFrameGraph(frame); !built)
            {
                return std::unexpected(built.error());
            }
            const RenderGraph::CompiledGraph& compiled = this->graph.Compile();
            // パスの一覧は、平均する初めのフレームで取る。フレーム 0 は前のフレームの履歴が
            // 無く、履歴を読むパス（SSR など）がグラフに入らないため。
            if (this->averager &&
                frame == std::min(this->request.pass_timings->discard_frames, this->request.frame_count - 1))
            {
                std::vector<std::string> names;
                std::vector<std::string> culled_names;
                for (uint32_t pass = 0; pass < this->graph.GetPassCount(); ++pass)
                {
                    (compiled.IsCulled(pass) ? culled_names : names).push_back(this->graph.GetPass(pass).name);
                }
                this->averager->SetPasses(std::move(names), std::move(culled_names));
            }
            recorded = this->timer->BeginFrame(commands);
            if (recorded)
            {
                this->markers.ClearRecords();
                // Compute のパスは compute のキューへ出す（graphics の list は同じ commands のまま出し直す）。
                recorded = this->graph.Execute(*this->pool, *this->frames, this->markers, *this->timer);
            }
            if (recorded && this->request.render_graph_dump != nullptr && frame + 1 == this->request.frame_count)
            {
                *this->request.render_graph_dump = RenderGraph::ToJson(this->graph.CaptureSnapshot()).dump(2);
            }
            if (recorded && this->request.barrier_report != nullptr)
            {
                // Execute のあとの値は、CommandList が実際に出した本数。
                this->request.barrier_report->mode = compiled.barrier_mode;
                this->request.barrier_report->count = compiled.emitted_barrier_count;
                this->request.barrier_report->is_valid = true;
            }
            if (recorded)
            {
                // 読み戻しの複写はヘッドレスだけの作業なので、フレームの最後のタイムスタンプのあとに置く。
                this->timer->EndFrame(commands);
                commands.CopyTextureToReadback(*this->target, *this->readback);
                if (this->exposure_state_readback &&
                    (frame + 1 == this->request.frame_count || this->KeepsLinearFrame(frame)))
                {
                    if (RenderPipeline::ExposureState* state = this->deferred->GetExposureState())
                    {
                        state->RecordCopyToReadback(commands, *this->exposure_state_readback);
                    }
                }
                recorded = this->frames->EndFrame();
            }
        }
        if (!recorded)
        {
            LogError(std::format("フレーム {} を描けない: 0x{:08X}", frame, static_cast<uint32_t>(recorded.error())));
            return std::unexpected(recorded.error());
        }
        return {};
    }
}
