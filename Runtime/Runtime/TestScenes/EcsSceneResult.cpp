#include "Runtime/TestScenes/EcsSceneRun.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>
#include <vector>

#include "Core/Log.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/LightingStats.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "Runtime/DemoRunStats.h"
#include "Runtime/ScriptTimeOfDayFields.h"
#include "Runtime/TestScenes/SceneReadback.h"
#include "Scene/AnimatorPlaybackState.h"
#include "Scene/NamedFieldAccess.h"
#include "Scene/Transform.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // character の Animator が動かすボーンのローカル回転の、first と比べた最大の角度（度）。
        // first が空なら今の回転を入れて 0 を返す（ボーンを結び付けた最初のフレームが基準になる）。
        // first は先に確保しておき、容量を超えて足さない（フレームの途中で確保しない）。
        float MeasureBoneChange(Scene::Scene& scene, Scene::Entity character, std::vector<Quaternion>& first)
        {
            if (!character.Has<Scene::AnimatorPlaybackState>())
            {
                return 0.0f;
            }
            const auto& targets = character.Read<Scene::AnimatorPlaybackState>().targets;
            const bool capture = first.empty();
            float max_degrees = 0.0f;
            for (size_t index = 0; index < targets.size(); ++index)
            {
                const auto bone = scene.FindEntity(targets[index].entity);
                const Quaternion rotation = bone && bone->Has<Scene::Transform>()
                                                ? bone->Read<Scene::Transform>().local_rotation
                                                : Quaternion{};
                if (capture)
                {
                    if (first.size() < first.capacity())
                    {
                        first.push_back(rotation);
                    }
                }
                else if (index < first.size())
                {
                    max_degrees = std::max(max_degrees, RotationChangeDegrees(first[index], rotation));
                }
            }
            return max_degrees;
        }
    } // namespace

    Result<TestSceneImage> RenderEcsScene(Rhi::Device& device, const TestSceneRequest& request,
                                          const EcsSceneOptions& options)
    {
        EcsSceneRun run(device, request, options);
        // どの段の失敗も、ログを足さずにそのまま返す。ログは、各段が書く。
        if (const auto loaded = run.Load(); !loaded)
        {
            return std::unexpected(loaded.error());
        }
        if (const auto created = run.CreateRenderer(); !created)
        {
            return std::unexpected(created.error());
        }
        if (const auto created = run.CreateReadbacks(); !created)
        {
            return std::unexpected(created.error());
        }
        if (const auto prepared = run.PrepareFrames(); !prepared)
        {
            return std::unexpected(prepared.error());
        }
        for (uint32_t frame = 0; frame < request.frame_count; ++frame)
        {
            // 1 フレームの 3 つの段の全体を囲む。
            PixFrameScope pix_frame(request.pix_capture, frame == request.pix_capture_frame);
            AllocationCountingFrameScope allocation_counting(request.count_allocations, frame);
            if (const auto advanced = run.AdvanceScene(frame); !advanced)
            {
                return std::unexpected(advanced.error());
            }
            if (const auto recorded = run.RecordFrame(frame); !recorded)
            {
                return std::unexpected(recorded.error());
            }
            if (const auto collected = run.CollectFrame(frame); !collected)
            {
                return std::unexpected(collected.error());
            }
        }
        return run.Finish();
    }

    bool EcsSceneRun::KeepsLinearFrame(uint32_t frame) const
    {
        return this->request.indirect_diffuse_frames > 0 &&
               frame + this->request.indirect_diffuse_frames >= this->request.frame_count;
    }

    Result<void> EcsSceneRun::CollectFrame(uint32_t frame)
    {
        // RecordFrame が通ったあとにだけ呼ばれるので、成功から始める。
        Result<void> recorded;
        if (recorded && this->averager)
        {
            // 測るときは、フレームごとに GPU
            // の完了を待ち、そのフレームの結果を読む（平均するフレームがそろう）。
            recorded = this->frames->WaitIdle();
            if (recorded)
            {
                recorded = this->timer->CollectLatest();
            }
            if (recorded && frame >= this->request.pass_timings->discard_frames)
            {
                this->averager->AddFrame(this->timer->GetTimingsFrame(), this->timer->GetPassTimings(),
                                         this->timer->GetFrameMilliseconds());
                this->request.pass_timings->queue_overlap_us +=
                    RenderGraph::MeasureQueueOverlap(this->timer->GetPassTimings());
                this->request.pass_timings->clock_calibrated = this->timer->IsClockCalibrated();
            }
        }
        if (recorded && this->frame_statistics)
        {
            recorded = this->frames->WaitIdle();
            if (recorded)
            {
                const auto counted = Report(this->frame_statistics->Read(), "フレームの統計を読み戻せない");
                if (!counted)
                {
                    return std::unexpected(counted.error());
                }
                DemoFrameRecord record{.frame = frame,
                                       .nan_count = counted->nan_count,
                                       .inf_count = counted->inf_count,
                                       .mean_luminance = counted->mean_luminance};
                if (this->counts_time_of_day && !this->day_start_times.empty())
                {
                    // シーンの値は 1 日の終わりで 0 に戻るので、数え直した時刻を書く。
                    record.time = DemoRunFrameTime(this->day_start_times.front(), frame, *this->request.fixed_delta,
                                                   this->request.day_length);
                }
                else
                {
                    Scene::CollectWithComponent(this->scene, TimeOfDayFields::COMPONENT, this->clocks);
                    if (!this->clocks.empty())
                    {
                        record.time = Scene::ReadFloatField(this->clocks.front(), TimeOfDayFields::COMPONENT,
                                                            TimeOfDayFields::TIME)
                                          .value_or(record.time);
                    }
                }
                if (this->demo_character)
                {
                    record.bone_change_degrees =
                        MeasureBoneChange(this->scene, *this->demo_character, this->first_bone_rotations);
                }
                this->request.demo_run_stats->frames.push_back(record);
            }
        }
        if (recorded && this->KeepsLinearFrame(frame))
        {
            recorded = this->frames->WaitIdle();
            if (recorded)
            {
                const auto state_bytes = Report(this->exposure_state_readback->Read(), "露出のバッファを読み戻せない");
                if (!state_bytes)
                {
                    return std::unexpected(state_bytes.error());
                }
                const auto color_bytes = Report(this->exposure_color_readback->Read(), "Scene Color を読み戻せない");
                if (!color_bytes)
                {
                    return std::unexpected(color_bytes.error());
                }
                const bool has_exposure = this->deferred->GetExposureState() != nullptr;
                this->linear_frames.push_back(
                    DecodeSceneColor(*state_bytes, *color_bytes, this->width, this->height, has_exposure));
            }
        }
        if (!recorded)
        {
            LogError(std::format("フレーム {} を描けない: 0x{:08X}", frame, static_cast<uint32_t>(recorded.error())));
            return std::unexpected(recorded.error());
        }
        return {};
    }

    Result<TestSceneImage> EcsSceneRun::Finish()
    {
        if (this->averager)
        {
            const auto averages = this->averager->GetAverages();
            this->request.pass_timings->result.passes.assign(averages.begin(), averages.end());
            this->request.pass_timings->result.frame_milliseconds = this->averager->GetFrameMilliseconds();
            // Reflection Probe の撮影は、最初のフレームだけ。パスの合計と比べないので、別に持つ。
            this->request.pass_timings->capture_passes = this->deferred->CollectCaptureTimings();
            this->request.pass_timings->sample_count = this->averager->GetSampleCount();
            // 足した重なりを、平均したフレームの数で割る。
            this->request.pass_timings->queue_overlap_us /= std::max(this->request.pass_timings->sample_count, 1u);
            this->request.pass_timings->width = this->width;
            this->request.pass_timings->height = this->height;
        }
        if (const auto idle = this->frames->WaitIdle(); !idle)
        {
            LogError(std::format("GPU の完了を待てない: 0x{:08X}", static_cast<uint32_t>(idle.error())));
            return std::unexpected(idle.error());
        }
        if (const RenderPipeline::LightingStats stats = this->deferred->CollectLightingStats(); stats.is_valid)
        {
            LogInfo(std::format("クラスタードライト: 上限を超えて捨てた数 = {}", stats.dropped_light_count));
        }
        if (this->request.exposure_report)
        {
            // 露出の状態が無い（ポストプロセスを通らない）シーンは、報告を無効のままにする。
            if (const RenderPipeline::ExposureState* state = this->deferred->GetExposureState())
            {
                const auto state_bytes = Report(this->exposure_state_readback->Read(), "露出のバッファを読み戻せない");
                if (!state_bytes)
                {
                    return std::unexpected(state_bytes.error());
                }
                const auto color_bytes = Report(this->exposure_color_readback->Read(), "Scene Color を読み戻せない");
                if (!color_bytes)
                {
                    return std::unexpected(color_bytes.error());
                }
                *this->request.exposure_report =
                    MakeExposureReport(*state_bytes, *color_bytes, this->width, this->height, state->GetSettings());
            }
        }
        auto pixels = Report(this->readback->Read(), "描いた画像を読み戻せない");
        if (!pixels)
        {
            return std::unexpected(pixels.error());
        }
        if (this->motion_readback)
        {
            auto motion_bytes = Report(this->motion_readback->Read(), "モーションベクトルを読み戻せない");
            if (!motion_bytes)
            {
                return std::unexpected(motion_bytes.error());
            }
            *pixels = EncodeMotionVectors(*motion_bytes, this->width, this->height);
        }
        std::vector<float> linear_rgb;
        if (this->request.path_tracer)
        {
            // 上のループが取り出した最後のフレームのシーンを、パストレーサで目標の spp まで描く。
            auto traced = Report(RenderPathTraced(this->device, *this->heap, *this->frames, this->extract.scene,
                                                  this->library->GetGpuModels(), *this->material_cache, this->request,
                                                  this->width, this->height),
                                 "パストレーサで描けない");
            if (!traced)
            {
                return std::unexpected(traced.error());
            }
            linear_rgb.resize(static_cast<size_t>(this->width) * this->height * 3);
            // --path-tracer-display: Game View の既定の表示と同じく、カメラの物理露出を掛けて sRGB にする。
            // Volume の Exposure と Tonemapping は見ない（既定の Physical Camera と None のシーンだけに使える）。
            const bool display = this->request.path_tracer_display && this->extract.scene.camera.has_value();
            const float exposure =
                display ? RenderPipeline::ComputeExposureFromEv100(RenderPipeline::ComputeEv100(
                              this->extract.scene.camera->aperture, this->extract.scene.camera->shutter_speed,
                              this->extract.scene.camera->iso))
                        : 1.0f;
            for (size_t pixel = 0; pixel < static_cast<size_t>(this->width) * this->height; ++pixel)
            {
                for (size_t channel = 0; channel < 3; ++channel)
                {
                    const float value = (*traced)[pixel * 4 + channel];
                    linear_rgb[pixel * 3 + channel] = value;
                    // 既定の PNG は線形の値を 0〜1 に切って 8bit にするだけ（トーンマップなし）。
                    // 正解の値は .pfm。
                    float shown = std::clamp(value * exposure, 0.0f, 1.0f);
                    if (display)
                    {
                        // sRGB の OETF（IEC 61966-2-1）。
                        shown = shown <= 0.0031308f ? shown * 12.92f : 1.055f * std::pow(shown, 1.0f / 2.4f) - 0.055f;
                    }
                    (*pixels)[pixel * 4 + channel] = static_cast<uint8_t>(shown * 255.0f + 0.5f);
                }
                (*pixels)[pixel * 4 + 3] = 255;
            }
        }
        this->library->ReleaseAll(*this->uploader);
        this->uploader->Collect();
        this->textures->Collect();
        if (linear_rgb.empty() && !this->linear_frames.empty())
        {
            linear_rgb = this->linear_frames.back();
        }
        return TestSceneImage{.width = this->width,
                              .height = this->height,
                              .pixels = std::move(*pixels),
                              .linear_rgb = std::move(linear_rgb),
                              .linear_frames = std::move(this->linear_frames)};
    }
} // namespace SDEngine::TestScenes
