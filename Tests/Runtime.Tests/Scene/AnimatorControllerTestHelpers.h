#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AnimatorControllerFile.h"
#include "Asset/Vrm/VrmImporter.h"
#include "Asset/Vrm/VrmaImporter.h"
#include "Common/TestData.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/Animation/AnimatorControllerPlayback.h"
#include "Scene/Animator.h"
#include "Scene/AnimatorPlaybackState.h"
#include "Scene/AnimatorSystem.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/VrmNodeReference.h"

// Animator のテストが共用する、同梱のモデルと動きの入口と、1 体分のシーン。
namespace SDEngine::Tests::AnimatorTesting
{
    using namespace SDEngine::Scene;

    inline constexpr float FRAME = 1.0f / 60.0f;

    inline const AssetRef VRM_REF{TestGuid(900), 0};
    inline const AssetRef IDLE_REF{TestGuid(901), 0};
    inline const AssetRef WALK_REF{TestGuid(902), 0};
    inline const AssetRef CONTROLLER_REF{TestGuid(903), 9100000};

    // 同梱の VRM と、待機と歩行の .vrma を返す（AnimatorSystemTests の TestProvider はクリップが 1 つ）。
    class TwoClipProvider final : public IAnimationProvider
    {
      public:
        TwoClipProvider()
        {
            auto vrm = Asset::ImportVrm(
                AssetsPath("Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm"));
            auto idle_result = Asset::ImportVrma(AssetsPath("Motions/Idle/idle_loop.vrma"));
            auto walk_result = Asset::ImportVrma(AssetsPath("Motions/Walk/walk_normal_002.vrma"));
            REQUIRE(vrm.has_value());
            REQUIRE(idle_result.has_value());
            REQUIRE(walk_result.has_value());
            this->model = std::move(*vrm);
            this->idle = std::move(*idle_result);
            this->walk = std::move(*walk_result);
            this->rest = MakeHumanoidRestPose(this->model);
        }

        const HumanoidRestPose* FindRestPose(const AssetRef& ref) override
        {
            return ref == VRM_REF ? &this->rest : nullptr;
        }

        const Asset::AnimationClip* FindClip(const AssetRef& ref) override
        {
            return ref == IDLE_REF ? &this->idle : ref == WALK_REF ? &this->walk : nullptr;
        }

        Asset::VrmModel model;
        Asset::AnimationClip idle;
        Asset::AnimationClip walk;
        HumanoidRestPose rest;
    };

    // 読むだけなので、テストケースの間で使い回す（VRM を何度も読まない）。
    inline TwoClipProvider& Provider()
    {
        static TwoClipProvider provider;
        return provider;
    }

    // モデルの全ノードをエンティティにして、root の下に、モデルと同じ親子で置く。ノード i の GUID は
    // TestGuid(first_guid + i)。
    inline std::vector<Guid> AddCharacterNodes(SDEngine::Scene::Scene& scene, Entity root, uint32_t first_guid)
    {
        const auto& model_nodes = Provider().model.model.nodes;
        std::vector<Entity> entities;
        std::vector<Guid> guids;
        for (size_t i = 0; i < model_nodes.size(); ++i)
        {
            Entity e = *scene.CreateEntity(TestGuid(first_guid + static_cast<uint32_t>(i)));
            Transform transform;
            const auto& n = model_nodes[i];
            transform.local_position = {n.translation.x, n.translation.y, n.translation.z};
            transform.local_rotation = {n.rotation.x, n.rotation.y, n.rotation.z, n.rotation.w};
            transform.local_scale = {n.scale.x, n.scale.y, n.scale.z};
            e.Add(transform);
            e.Add(VrmNodeReference{VRM_REF, static_cast<int32_t>(i)});
            entities.push_back(e);
            guids.push_back(e.GetGuid());
        }
        std::vector<uint32_t> counts(model_nodes.size() + 1, 0);
        for (size_t i = 0; i < model_nodes.size(); ++i)
        {
            const int32_t parent = model_nodes[i].parent;
            const size_t slot = parent < 0 ? model_nodes.size() : static_cast<size_t>(parent);
            const Entity& parent_entity = parent < 0 ? root : entities[static_cast<size_t>(parent)];
            REQUIRE(scene.SetParent(entities[i], parent_entity, counts[slot]++).has_value());
        }
        return guids;
    }

    inline void RunAnimator(SDEngine::Scene::Scene& scene, int frames, float delta = FRAME)
    {
        AnimatorSystem system;
        for (int i = 0; i < frames; ++i)
        {
            SystemContext context{scene, FrameTime{delta, 0}};
            system.Update(context);
        }
    }

    // モデルの全ノードをエンティティにし、根（名前は Character）に Clips = {待機, 歩行} の Animator を付ける。
    struct ClipSwitchFixture
    {
        TwoClipProvider& provider = Provider();
        SDEngine::Scene::Scene scene;
        Entity root;
        std::vector<Guid> nodes;

        ClipSwitchFixture() : root(*scene.CreateEntity(TestGuid(1)))
        {
            SetAnimationProvider(&this->provider);
            root.Add(Transform{});
            root.Add(EntityInfo{.name = "Character"});
            Animator animator;
            animator.clips = {IDLE_REF, WALK_REF};
            root.Add(animator);
            this->nodes = AddCharacterNodes(this->scene, this->root, 1000);
        }

        ~ClipSwitchFixture()
        {
            SetAnimationProvider(nullptr);
        }

        void Update(int frames, float delta = FRAME)
        {
            RunAnimator(this->scene, frames, delta);
        }

        void SetClip(int32_t index)
        {
            this->root.Get<Animator>().current_clip = index;
        }

        double Position()
        {
            return this->root.Read<AnimatorPlaybackState>().position;
        }

        std::vector<Transform> CapturePose()
        {
            std::vector<Transform> pose;
            for (const Guid& guid : this->nodes)
            {
                pose.push_back(this->scene.FindEntity(guid)->Read<Transform>());
            }
            return pose;
        }
    };

    inline bool SamePose(const std::vector<Transform>& a, const std::vector<Transform>& b)
    {
        return std::ranges::equal(a, b, [](const Transform& x, const Transform& y) {
            return x.local_position == y.local_position && x.local_rotation == y.local_rotation &&
                   x.local_scale == y.local_scale;
        });
    }

    // カテゴリ Animation のログの文を、情報と警告に分けて集める。
    struct AnimationLog
    {
        std::vector<std::string> info;
        std::vector<std::string> warnings;
        LogSinkHandle handle = AddLogSink([this](const LogEntry& entry) {
            if (entry.category != "Animation")
            {
                return;
            }
            if (entry.level == LogLevel::Info)
            {
                this->info.push_back(entry.message);
            }
            else if (entry.level == LogLevel::Warning)
            {
                this->warnings.push_back(entry.message);
            }
        });

        AnimationLog() = default;
        AnimationLog(const AnimationLog&) = delete;
        AnimationLog& operator=(const AnimationLog&) = delete;
        ~AnimationLog()
        {
            RemoveLogSink(this->handle);
        }
    };

    // Provider() の VRM とクリップに、手で組んだクリップと Controller を足す入口。
    // Provider() を継承せずに包むのは、使い回す VRM とクリップを読み直さないため。どの Find も確保しない。
    class ControllerProvider final : public IAnimationProvider
    {
      public:
        const HumanoidRestPose* FindRestPose(const AssetRef& ref) override
        {
            return Provider().FindRestPose(ref);
        }

        const Asset::AnimationClip* FindClip(const AssetRef& ref) override
        {
            for (const auto& [key, clip] : this->clips)
            {
                if (key == ref)
                {
                    return clip.get();
                }
            }
            return Provider().FindClip(ref);
        }

        std::shared_ptr<const Asset::AnimatorControllerDesc> FindController(const AssetRef& ref) override
        {
            for (const auto& [key, controller] : this->controllers)
            {
                if (key == ref)
                {
                    return controller;
                }
            }
            return nullptr;
        }

        std::shared_ptr<const Asset::AvatarMaskData> FindMask(const AssetRef& ref) override
        {
            for (const auto& [key, mask] : this->masks)
            {
                if (key == ref)
                {
                    return mask;
                }
            }
            return nullptr;
        }

        // 同じ参照で呼ぶと、新しいポインタに替える。
        void AddMask(const AssetRef& ref, const Asset::AvatarMaskData& data)
        {
            std::erase_if(this->masks, [&ref](const auto& entry) { return entry.first == ref; });
            this->masks.emplace_back(ref, std::make_shared<const Asset::AvatarMaskData>(data));
        }

        // 返したポインタは、あとから足しても変わらない。
        void AddClip(const AssetRef& ref, Asset::AnimationClip clip)
        {
            this->clips.emplace_back(ref, std::make_unique<Asset::AnimationClip>(std::move(clip)));
        }

        // 新しい shared_ptr に替える。前のものを持つ側の中身は変わらない。
        void Replace(const AssetRef& ref, Asset::AnimatorControllerDesc desc)
        {
            auto controller = std::make_shared<const Asset::AnimatorControllerDesc>(std::move(desc));
            for (auto& [key, value] : this->controllers)
            {
                if (key == ref)
                {
                    value = std::move(controller);
                    return;
                }
            }
            this->controllers.emplace_back(ref, std::move(controller));
        }

      private:
        std::vector<std::pair<AssetRef, std::unique_ptr<Asset::AnimationClip>>> clips;
        std::vector<std::pair<AssetRef, std::shared_ptr<const Asset::AnimatorControllerDesc>>> controllers;
        std::vector<std::pair<AssetRef, std::shared_ptr<const Asset::AvatarMaskData>>> masks;
    };

    // ボーンごとに、同じ回転のキーを時刻 0 と 1 に置いたクリップ。長さは 1 秒。移動のキーは無い。
    inline Asset::AnimationClip MakeConstantClip(const std::vector<std::pair<std::string, Float4>>& bones)
    {
        Asset::AnimationClip clip;
        for (const auto& [bone, rotation] : bones)
        {
            Asset::BoneTrack track;
            track.bone = bone;
            track.rotation_keys = {{0.0f, rotation}, {1.0f, rotation}};
            clip.tracks.push_back(std::move(track));
        }
        return clip;
    }

    inline Asset::AnimatorTransitionDesc MakeBoolTransition(int32_t destination, int32_t parameter, bool value,
                                                            float duration)
    {
        Asset::AnimatorTransitionDesc transition;
        transition.destination = destination;
        transition.conditions = {
            {.parameter = parameter,
             .mode = value ? Asset::AnimatorConditionMode::If : Asset::AnimatorConditionMode::IfNot}};
        transition.has_exit_time = false;
        transition.duration = duration;
        return transition;
    }

    // 状態 Idle（0）と Walk（1）。Bool の Walk が真で Idle → Walk、偽で Walk → Idle。
    inline Asset::AnimatorControllerDesc MakeWalkController(float duration = 0.25f, const AssetRef& idle = IDLE_REF,
                                                            const AssetRef& walk = WALK_REF, int32_t default_state = 0,
                                                            bool default_walk = false)
    {
        Asset::AnimatorControllerDesc desc;
        desc.parameters.push_back(
            {.name = "Walk", .type = Asset::AnimatorParameterType::Bool, .default_bool = default_walk});
        desc.states.push_back(
            {.name = "Idle", .motion = idle, .transitions = {MakeBoolTransition(1, 0, true, duration)}});
        desc.states.push_back(
            {.name = "Walk", .motion = walk, .transitions = {MakeBoolTransition(0, 0, false, duration)}});
        desc.default_state = default_state;
        return desc;
    }

    // 遷移の無い状態が 1 つ。
    inline Asset::AnimatorControllerDesc MakeSingleStateController(const AssetRef& motion)
    {
        Asset::AnimatorControllerDesc desc;
        desc.states.push_back({.name = "Only", .motion = motion});
        desc.default_state = 0;
        return desc;
    }

    // Idle（0）→ FastIdle（2）の遷移に、Idle → Walk（1）が割り込める Controller。
    // 割り込む遷移を上に置く。Ordered Interruption がオンのとき、下の遷移は割り込まないため。
    inline Asset::AnimatorControllerDesc MakeInterruptController()
    {
        Asset::AnimatorControllerDesc desc;
        desc.parameters.push_back({.name = "Walk", .type = Asset::AnimatorParameterType::Bool});
        desc.parameters.push_back({.name = "Fast", .type = Asset::AnimatorParameterType::Bool});
        Asset::AnimatorTransitionDesc to_walk = MakeBoolTransition(1, 0, true, 0.25f);
        to_walk.interruption_source = Asset::TransitionInterruptionSource::CurrentState;
        to_walk.ordered_interruption = true;
        desc.states.push_back(
            {.name = "Idle", .motion = IDLE_REF, .transitions = {MakeBoolTransition(2, 1, true, 0.3f), to_walk}});
        desc.states.push_back({.name = "Walk", .motion = WALK_REF});
        desc.states.push_back({.name = "FastIdle", .motion = IDLE_REF, .speed = 2.0f});
        desc.default_state = 0;
        return desc;
    }

    // ClipSwitchFixture の Animator を、Clips を空にして Controller で動かす。
    struct ControllerFixture : ClipSwitchFixture
    {
        ControllerProvider controllers;

        explicit ControllerFixture(Asset::AnimatorControllerDesc desc = MakeWalkController())
        {
            this->controllers.Replace(CONTROLLER_REF, std::move(desc));
            SetAnimationProvider(&this->controllers);
            Animator& animator = this->root.Get<Animator>();
            animator.clips.clear();
            animator.controller = CONTROLLER_REF;
        }

        // 入口はプロセスに 1 つで、後に作った fixture が差し替え、先に壊した fixture が nullptr にする。
        // 進める前に自分の入口へ戻すので、2 つ以上を同時に作って比べてよい。
        void Update(int frames, float delta = FRAME)
        {
            SetAnimationProvider(&this->controllers);
            ClipSwitchFixture::Update(frames, delta);
        }

        AnimatorStateMachine& Machine()
        {
            return this->root.Get<AnimatorControllerPlayback>().machine;
        }

        const AnimatorStateMachineOutput& Output()
        {
            return this->Machine().GetOutput();
        }

        // 初めの更新より前には呼ばない。AnimatorControllerPlayback がまだ無いため。
        void SetBool(size_t index, bool value)
        {
            this->Machine().GetParameters()[index].bool_value = value;
        }

        bool GetBool(size_t index)
        {
            return this->Machine().GetParameters()[index].bool_value;
        }
    };
}
