#include "pch.h"
#include "Scene/AnimatorSystem.h"

#include <array>
#include <cstddef>
#include <format>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "Core/Log.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/Animation/AnimatorBones.h"
#include "Scene/Animation/AnimatorControllerPlayback.h"
#include "Scene/Animation/ClipSampler.h"
#include "Scene/Animation/VrmConstraint.h"
#include "Scene/Animator.h"
#include "Scene/AnimatorPlaybackState.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    // 保存と digest の対象外。
    SDENGINE_RUNTIME_ONLY_COMPONENT(AnimatorPlaybackState, ClassId::Script)

    SDENGINE_SYSTEM(AnimatorSystem, FrameTiming::Simulation, .before = {"TransformSystem"})

    namespace
    {
        IAnimationProvider* provider = nullptr;

        const AssetRef* CurrentClipRef(const Animator& animator)
        {
            const int32_t index = animator.current_clip;
            if (index < 0 || static_cast<size_t>(index) >= animator.clips.size())
            {
                return nullptr;
            }
            return &animator.clips[static_cast<size_t>(index)];
        }

        void Bind(Scene& scene, Entity entity, const AssetRef& clip_ref, AnimatorPlaybackState& state)
        {
            state.bound = false;
            state.targets.clear();
            state.constraint_targets.clear();
            state.clip = nullptr;
            state.rest_pose = nullptr;
            if (provider == nullptr)
            {
                return;
            }
            state.clip = provider->FindClip(clip_ref);
            std::vector<AnimatorBone> bones;
            CollectAnimatorBones(scene, entity, bones);
            if (state.clip == nullptr || bones.empty())
            {
                return;
            }
            const AssetRef vrm = bones.front().reference.vrm;
            state.rest_pose = provider->FindRestPose(vrm);
            if (state.rest_pose == nullptr)
            {
                return;
            }
            const HumanoidRestPose& rest = *state.rest_pose;
            for (const AnimatorBone& bone : bones)
            {
                if (!(bone.reference.vrm == vrm) || bone.reference.node_index < 0)
                {
                    continue;
                }
                for (size_t r = 0; r < rest.bones.size(); ++r)
                {
                    if (rest.bones[r].node != static_cast<uint32_t>(bone.reference.node_index))
                    {
                        continue;
                    }
                    for (size_t t = 0; t < state.clip->tracks.size(); ++t)
                    {
                        if (state.clip->tracks[t].bone == rest.bones[r].bone)
                        {
                            state.targets.push_back({bone.entity, static_cast<uint32_t>(r), static_cast<uint32_t>(t),
                                                     rest.bones[r].bone == "hips"});
                            break;
                        }
                    }
                    break;
                }
            }
            BindVrmConstraints(bones, vrm, rest.constraints, state.constraint_targets);
            state.poses.assign(state.clip->tracks.size(), SampledTrackPose{});
            state.hips_scale = ComputeHipsScale(rest, *state.clip);
            state.bound_clip = clip_ref;
            state.bound = true;
        }

        // 再生位置の姿勢をボーンに書く。
        void Apply(Scene& scene, Entity entity, const Animator& animator, AnimatorPlaybackState& state)
        {
            const AssetRef* clip_ref = CurrentClipRef(animator);
            if (clip_ref == nullptr)
            {
                return;
            }
            if (!state.bound || !(state.bound_clip == *clip_ref))
            {
                if (state.bind_failed && state.failed_clip == *clip_ref && state.failed_provider == provider)
                {
                    return;
                }
                Bind(scene, entity, *clip_ref, state);
                state.bind_failed = !state.bound;
                state.failed_clip = *clip_ref;
                state.failed_provider = provider;
                if (!state.bound)
                {
                    return;
                }
            }
            const double time = WrapClipTime(state.position, state.clip->GetLength(), animator.loop);
            SampleClip(*state.clip, time, state.poses);
            for (const AnimatorPlaybackState::Target& target : state.targets)
            {
                const std::optional<Entity> bone = scene.FindEntity(target.entity);
                if (!bone || !bone->Has<Transform>())
                {
                    continue;
                }
                const SampledTrackPose& pose = state.poses[target.track];
                Transform& transform = bone->Get<Transform>();
                if (pose.has_rotation)
                {
                    const Float4 q = RetargetRotation(state.rest_pose->bones[target.rest], pose.rotation);
                    transform.local_rotation = {q.x, q.y, q.z, q.w};
                }
                if (target.is_hips && pose.has_translation)
                {
                    const Float3 p = RetargetHipsTranslation(pose.translation, state.hips_scale);
                    transform.local_position = {p.x, p.y, p.z};
                }
            }
            ApplyVrmConstraints(scene, entity, state.rest_pose->constraints, state.constraint_targets);
        }

        // 切り替え（情報）か、無効な番号（警告）を、カテゴリ Animation に 1 行出す。
        // 文は固定のバッファに作る。長い名前は名前の側を切り、番号を残す。
        void LogClip(Entity entity, const Animator& animator, bool invalid)
        {
            constexpr size_t MAX_NAME = 160;
            std::string_view name;
            if (entity.Has<EntityInfo>())
            {
                name = entity.Read<EntityInfo>().name;
            }
            if (name.size() > MAX_NAME)
            {
                size_t length = MAX_NAME;
                // UTF-8 の 1 文字の途中で切らない。
                while (length > 0 && (static_cast<unsigned char>(name[length]) & 0xC0) == 0x80)
                {
                    --length;
                }
                name = name.substr(0, length);
            }
            std::array<char, 256> buffer;
            const auto size = static_cast<std::ptrdiff_t>(buffer.size());
            if (invalid)
            {
                const char* end =
                    std::format_to_n(buffer.data(), size, "Animator: {} clip {} is not playable (clips: {})", name,
                                     animator.current_clip, animator.clips.size())
                        .out;
                LogWarning("Animation", std::string_view(buffer.data(), static_cast<size_t>(end - buffer.data())));
            }
            else
            {
                const char* end =
                    std::format_to_n(buffer.data(), size, "Animator: {} clip -> {}", name, animator.current_clip).out;
                LogInfo("Animation", std::string_view(buffer.data(), static_cast<size_t>(end - buffer.data())));
            }
        }

        // 状態を持たない Animator に足す（ForEach の中では足せないので、先に集める）。
        void EnsureStates(Scene& scene)
        {
            thread_local std::vector<Guid> missing;
            missing.clear();
            scene.ForEach<Animator>([&](Entity entity) {
                if (!entity.Has<AnimatorPlaybackState>())
                {
                    missing.push_back(entity.GetGuid());
                }
            });
            for (const Guid& guid : missing)
            {
                if (const std::optional<Entity> entity = scene.FindEntity(guid))
                {
                    entity->Add(AnimatorPlaybackState{});
                }
            }
        }
    }

    void SetAnimationProvider(IAnimationProvider* value) noexcept
    {
        provider = value;
    }

    IAnimationProvider* GetAnimationProvider() noexcept
    {
        return provider;
    }

    ClipSwitchResult ResolveClipSwitch(const Animator& animator, AnimatorPlaybackState& state)
    {
        const AssetRef* clip_ref = CurrentClipRef(animator);
        if (clip_ref == nullptr || *clip_ref == AssetRef{})
        {
            return ClipSwitchResult::Invalid;
        }
        const int32_t previous = std::exchange(state.played_clip, animator.current_clip);
        // 初めの再生は切り替えではない（位置を戻さない）。
        if (previous < 0 || previous == animator.current_clip)
        {
            return ClipSwitchResult::Unchanged;
        }
        state.position = 0.0;
        return ClipSwitchResult::Switched;
    }

    void AnimatorSystem::Update(SystemContext& context)
    {
        EnsureStates(context.scene);
        EnsureControllerPlayback(context.scene);
        const double delta = static_cast<double>(context.time.delta_seconds);
        context.scene.ForEach<Animator>([&](Entity entity) {
            const Animator& animator = entity.Read<Animator>();
            if (!(animator.controller == AssetRef{}))
            {
                UpdateControllerPlayback(context.scene, entity, animator, entity.Get<AnimatorControllerPlayback>(),
                                         delta);
                return;
            }
            if (entity.Has<AnimatorControllerPlayback>())
            {
                // 次に Controller を入れたときに、初めから動かす。
                AnimatorControllerPlayback& playback = entity.Get<AnimatorControllerPlayback>();
                playback.controller_ref = {};
                playback.controller.reset();
            }
            if (!animator.enabled)
            {
                return;
            }
            AnimatorPlaybackState& state = entity.Get<AnimatorPlaybackState>();
            const ClipSwitchResult result = ResolveClipSwitch(animator, state);
            if (result == ClipSwitchResult::Invalid)
            {
                // 姿勢も再生位置も変えない。番号は丸めない。同じ値のあいだ、警告は 1 回だけ。
                if (state.warned_clip != animator.current_clip)
                {
                    state.warned_clip = animator.current_clip;
                    LogClip(entity, animator, true);
                }
                return;
            }
            state.warned_clip.reset();
            if (result == ClipSwitchResult::Switched)
            {
                // 替えた更新は t = 0 の姿勢を出す（delta を足さない）。
                LogClip(entity, animator, false);
            }
            else
            {
                state.position += delta * static_cast<double>(animator.speed);
            }
            Apply(context.scene, entity, animator, state);
        });
    }

    void ApplyAnimatorPoses(Scene& scene, double time_seconds)
    {
        EnsureStates(scene);
        scene.ForEach<Animator>([&](Entity entity) {
            const Animator& animator = entity.Read<Animator>();
            // Controller で動く Animator の姿勢は、状態遷移が決める。時刻だけでは決まらない。
            if (!animator.enabled || !(animator.controller == AssetRef{}))
            {
                return;
            }
            AnimatorPlaybackState& state = entity.Get<AnimatorPlaybackState>();
            state.position = time_seconds;
            Apply(scene, entity, animator, state);
        });
    }
}
