#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Scene/Audio/AudioGain.h"
#include "Scene/Audio/AudioPose.h"
#include "Scene/AudioTestHelpers.h"
#include "Scene/Hierarchy.h"
#include "Scene/Transform.h"

using SDEngine::AssetRef;
using SDEngine::Curve;
using SDEngine::CurveKey;
using SDEngine::Quaternion;
using SDEngine::Vector3;
using SDEngine::Scene::AudioRolloffMode;
using SDEngine::Scene::AudioSource;
using SDEngine::Scene::Entity;
using SDEngine::Scene::EntityInfo;
using SDEngine::Scene::PanGains;
using SDEngine::Scene::Transform;
using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
using SDEngine::Tests::Near;
using SDEngine::Tests::StereoPair;
using SDEngine::Tests::TestGuid;
using SDEngine::Tests::Audio::MakeConstantClip;
using SDEngine::Tests::Audio::MaxStep;
using SDEngine::Tests::Audio::SAMPLE_RATE;

namespace
{
    // 左だけが 0.25 の音、右だけが 0.25 の音、左右とも 0.25 の音、1 で一定のモノラルの音。
    const AssetRef LEFT_ONLY_CLIP{TestGuid(4950), 0};
    const AssetRef RIGHT_ONLY_CLIP{TestGuid(4951), 0};
    const AssetRef BOTH_CLIP{TestGuid(4952), 0};
    const AssetRef UNIT_CLIP{TestGuid(4953), 0};
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    constexpr float HALF_TURN_SINE = 0.70710678f;
    constexpr Quaternion Y_180{0.0f, 1.0f, 0.0f, 0.0f};
    constexpr Quaternion Z_180{0.0f, 0.0f, 1.0f, 0.0f};
    constexpr Quaternion Y_90{0.0f, HALF_TURN_SINE, 0.0f, HALF_TURN_SINE};
    constexpr Quaternion Y_MINUS_90{0.0f, -HALF_TURN_SINE, 0.0f, HALF_TURN_SINE};
    constexpr Vector3 RIGHT_1{1.0f, 0.0f, 0.0f};
    constexpr Vector3 RIGHT_4{4.0f, 0.0f, 0.0f};
    constexpr Vector3 FRONT_1{0.0f, 0.0f, 1.0f};

    // AudioSystem の直前（TransformSystem のあと）で呼ぶ。
    std::function<void(SDEngine::Scene::SystemContext&)> frame_script;

    struct AudioSpatialScriptSystem final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            if (frame_script)
            {
                frame_script(context);
            }
        }
    };

    [[nodiscard]] std::shared_ptr<const SDEngine::Audio::AudioClipData> MakeStereoClip(float left, float right)
    {
        std::vector<float> samples(static_cast<size_t>(SAMPLE_RATE) * 2);
        for (uint32_t frame = 0; frame < SAMPLE_RATE; ++frame)
        {
            samples[static_cast<size_t>(frame) * 2] = left;
            samples[static_cast<size_t>(frame) * 2 + 1] = right;
        }
        return SDEngine::Audio::AudioClipData::CreateFromSamples(std::move(samples), 2, SAMPLE_RATE);
    }

    // Audio Listener は原点で +Z を向く（Transform を持たない）。
    class Spatial : public AudioFixture
    {
      public:
        explicit Spatial(bool captures = true, bool has_listener = true) : AudioFixture(captures)
        {
            if (has_listener)
            {
                this->listener = this->AddListener();
            }
            this->provider.Set(LEFT_ONLY_CLIP, MakeStereoClip(0.25f, 0.0f));
            this->provider.Set(RIGHT_ONLY_CLIP, MakeStereoClip(0.0f, 0.25f));
            this->provider.Set(BOTH_CLIP, MakeStereoClip(0.25f, 0.25f));
            this->provider.Set(UNIT_CLIP, MakeConstantClip(1.0f, SAMPLE_RATE));
        }

        ~Spatial()
        {
            frame_script = nullptr;
        }

        Entity AddAt(const AudioSource& source, const Vector3& position)
        {
            Entity entity = this->AddSource(source);
            entity.Add<Transform>(Transform{.local_position = position});
            return entity;
        }

        Entity AddTransform(const Transform& transform)
        {
            Entity entity = this->AddEntity();
            entity.Add<Transform>(transform);
            return entity;
        }

        void SetParent(Entity child, Entity parent)
        {
            REQUIRE(this->GetScene().SetParent(child, parent, 0).has_value());
        }

        [[nodiscard]] bool HasPair(float left, float right, double tolerance = 0.001)
        {
            const StereoPair pair = this->LastPair();
            INFO("left = " << pair.left << ", right = " << pair.right << ", expected = (" << left << ", " << right
                           << ")");
            return Near(pair.left, left, tolerance) && Near(pair.right, right, tolerance);
        }

        [[nodiscard]] std::span<const float> LastMix()
        {
            return this->runner->GetAudioOutput().GetLastMix();
        }

        [[nodiscard]] bool IsMixed(Entity source)
        {
            const auto voice = this->GetScene().GetAudioScene()->FindVoice(source);
            REQUIRE(voice.has_value());
            return this->runner->GetAudioOutput().GetOrCreateEngine()->GetVoiceStatus(*voice).is_mixed;
        }

        std::optional<Entity> listener;
    };

    [[nodiscard]] AudioSource MakeSource(float spatial_blend = 1.0f, const AssetRef& clip = DEFAULT_AUDIO_CLIP)
    {
        AudioSource source{.audio_clip = clip};
        source.loop = true;
        source.spatial_blend = spatial_blend;
        return source;
    }

    // 1 つの音を置いて 10 フレーム進めた、最後の組。
    [[nodiscard]] StereoPair PairOf(const AudioSource& source, const Vector3& position)
    {
        Spatial spatial;
        spatial.AddAt(source, position);
        spatial.Run(10);
        return spatial.LastPair();
    }

    [[nodiscard]] bool IsPair(const StereoPair& pair, float left, float right)
    {
        INFO("left = " << pair.left << ", right = " << pair.right << ", expected = (" << left << ", " << right << ")");
        return Near(pair.left, left) && Near(pair.right, right);
    }

    [[nodiscard]] bool IsAllFinite(std::span<const float> values)
    {
        return std::ranges::all_of(values, [](float value) { return std::isfinite(value); });
    }

    // 根 R（0, 0, 4）と、その子 P（Y で 90 度）を作る。P の +X はワールドの -Z、+Z はワールドの +X。
    struct Rig
    {
        Entity root;
        Entity pivot;
    };

    [[nodiscard]] Rig AddRig(Spatial& spatial)
    {
        Rig rig{.root = spatial.AddTransform(Transform{}), .pivot = spatial.AddTransform(Transform{})};
        spatial.SetParent(rig.pivot, rig.root);
        return rig;
    }

    void MoveRig(const Rig& rig)
    {
        rig.root.Get<Transform>().local_position = Vector3{0.0f, 0.0f, 4.0f};
        rig.pivot.Get<Transform>().local_rotation = Y_90;
    }

    enum class MadeShape
    {
        Child,
        GrandChild,
        GrandChildWithoutTransform,
        ChildWithoutTransform,
        UnderParentWithoutTransform,
    };

    // TransformSystem のあとで作ったエンティティの音。first は作ったフレーム、second は次のフレームの最後の組。
    struct MadePairs
    {
        StereoPair first;
        StereoPair second;
    };

    [[nodiscard]] MadePairs PlayMadeSource(MadeShape shape)
    {
        Spatial spatial;
        const Rig rig = AddRig(spatial);
        spatial.Run(10);
        MoveRig(rig);
        frame_script = [&](SDEngine::Scene::SystemContext& context) {
            uint32_t next_guid = 6000;
            const auto make = [&](Entity parent, const std::optional<Transform>& transform) {
                Entity entity = *context.scene.CreateEntity(TestGuid(next_guid++));
                entity.Add<EntityInfo>(EntityInfo{.name = "Made"});
                if (transform.has_value())
                {
                    entity.Add<Transform>(*transform);
                }
                REQUIRE(context.scene.SetParent(entity, parent, 0).has_value());
                return entity;
            };
            const Transform middle{.local_position = Vector3{4.0f, 0.0f, 1.0f}, .local_rotation = Y_MINUS_90};
            Entity source = rig.pivot;
            switch (shape)
            {
            case MadeShape::Child:
                source = make(rig.pivot, Transform{.local_position = Vector3{4.0f, 0.0f, 2.0f}});
                break;
            case MadeShape::GrandChild:
                source = make(make(rig.pivot, middle), Transform{.local_position = RIGHT_1});
                break;
            case MadeShape::GrandChildWithoutTransform:
                source = make(make(rig.pivot, middle), std::nullopt);
                break;
            case MadeShape::ChildWithoutTransform:
                source = make(rig.pivot, std::nullopt);
                break;
            case MadeShape::UnderParentWithoutTransform:
                source = make(make(rig.pivot, std::nullopt), Transform{.local_position = Vector3{4.0f, 0.0f, 2.0f}});
                break;
            }
            source.Add<AudioSource>(MakeSource());
        };
        spatial.Run(1);
        frame_script = nullptr;
        MadePairs pairs;
        pairs.first = spatial.LastPair();
        spatial.Run(1);
        pairs.second = spatial.LastPair();
        return pairs;
    }

    // 1 フレームで from から to へ動かす。動かした前後 3 フレームの、隣り合う値の差の最大を見る。
    void CheckSmoothMove(AudioSource source, const Vector3& from, const Vector3& to, float left, float right)
    {
        Spatial spatial;
        source.audio_clip = UNIT_CLIP;
        const Entity entity = spatial.AddAt(source, from);
        spatial.Run(10);
        StereoPair previous = spatial.LastPair();
        REQUIRE((previous.left != 0.0f || previous.right != 0.0f));
        float max_step = 0.0f;
        for (uint32_t frame = 0; frame < 6; ++frame)
        {
            const bool is_moving = frame == 3;
            if (is_moving)
            {
                entity.Get<Transform>().local_position = to;
            }
            spatial.Run(1);
            max_step = std::max(max_step, MaxStep(previous.left, previous.right, spatial.LastMix()));
            previous = spatial.LastPair();
            if (is_moving)
            {
                // 動かしたフレームの終わりで、目標の値に着く。
                CHECK(spatial.HasPair(left, right));
            }
        }
        INFO("max_step = " << max_step);
        CHECK(max_step <= 0.01f);
        CHECK(max_step > 0.0f);
    }
}

SDENGINE_SYSTEM(AudioSpatialScriptSystem, SDEngine::FrameTiming::Presentation)

TEST_CASE("audio spatial scene: distance and direction reach the voice")
{
    CHECK(IsPair(PairOf(MakeSource(), RIGHT_4), 0.0f, 0.0625f));
    CHECK(IsPair(PairOf(MakeSource(), Vector3{0.0f, 0.0f, 2.0f}), 0.0884f, 0.0884f));
    CHECK(IsPair(PairOf(MakeSource(), Vector3{HALF_TURN_SINE, 0.0f, HALF_TURN_SINE}), 0.0647f, 0.2415f));
}

TEST_CASE("audio spatial scene: turning the listener swaps the sides")
{
    Spatial spatial;
    spatial.AddAt(MakeSource(), RIGHT_1);
    SUBCASE("its own rotation")
    {
        spatial.listener->Add<Transform>(Transform{});
        spatial.Run(10);
        CHECK(spatial.HasPair(0.0f, 0.25f));
        spatial.listener->Get<Transform>().local_rotation = Y_180;
    }
    SUBCASE("the rotation of its parent")
    {
        spatial.listener->Add<Transform>(Transform{});
        const Entity parent = spatial.AddTransform(Transform{});
        spatial.SetParent(*spatial.listener, parent);
        spatial.Run(10);
        CHECK(spatial.HasPair(0.0f, 0.25f));
        parent.Get<Transform>().local_rotation = Y_180;
    }
    spatial.Run(10);
    CHECK(spatial.HasPair(0.25f, 0.0f));
}

TEST_CASE("audio spatial scene: a broken position stays silent and recovers")
{
    for (const float blend : {1.0f, 0.5f})
    {
        for (const float broken : {NOT_A_NUMBER, POSITIVE_INFINITY})
        {
            for (const bool breaks_listener : {false, true})
            {
                CAPTURE(blend);
                CAPTURE(broken);
                CAPTURE(breaks_listener);
                Spatial spatial;
                spatial.listener->Add<Transform>(Transform{});
                const Entity source = spatial.AddAt(MakeSource(blend), RIGHT_1);
                const Entity target = breaks_listener ? *spatial.listener : source;
                const float good = target.Read<Transform>().local_position.x;
                spatial.Run(10);

                target.Get<Transform>().local_position.x = broken;
                for (uint32_t frame = 0; frame < 10; ++frame)
                {
                    spatial.Run(1);
                    CHECK(IsAllFinite(spatial.LastMix()));
                }
                CHECK(spatial.HasPair(blend == 1.0f ? 0.0f : 0.0884f, blend == 1.0f ? 0.0f : 0.0884f));

                target.Get<Transform>().local_position.x = good;
                spatial.Run(10);
                CHECK(spatial.HasPair(blend == 1.0f ? 0.0f : 0.0884f, blend == 1.0f ? 0.25f : 0.2134f));
            }
        }
    }
}

TEST_CASE("audio spatial scene: a tilted listener uses its own axes")
{
    Spatial spatial;
    spatial.listener->Add<Transform>(Transform{.local_rotation = Z_180, .local_scale = Vector3{2.0f, 3.0f, 4.0f}});
    spatial.AddAt(MakeSource(), RIGHT_1);
    spatial.Run(10);
    CHECK(spatial.HasPair(0.25f, 0.0f));
}

TEST_CASE("audio spatial scene: blend zero ignores the position")
{
    for (const float stereo_pan : {0.0f, 0.5f})
    {
        for (const bool is_stereo : {false, true})
        {
            CAPTURE(stereo_pan);
            CAPTURE(is_stereo);
            AudioSource source = MakeSource(0.0f, is_stereo ? BOTH_CLIP : DEFAULT_AUDIO_CLIP);
            source.stereo_pan = stereo_pan;
            const StereoPair near_pair = PairOf(source, FRONT_1);
            const StereoPair far_pair = PairOf(source, Vector3{300.0f, 5.0f, -20.0f});
            CHECK(near_pair.left == far_pair.left);
            CHECK(near_pair.right == far_pair.right);
            const PanGains gains = SDEngine::Scene::ComputePanGains(stereo_pan, is_stereo ? 2 : 1);
            CHECK(near_pair.left == doctest::Approx(0.25f * gains.left).epsilon(0.0001));
            CHECK(near_pair.right == doctest::Approx(0.25f * gains.right).epsilon(0.0001));
        }
    }
}

TEST_CASE("audio spatial scene: half blend is between flat and spatial")
{
    CHECK(IsPair(PairOf(MakeSource(0.0f), RIGHT_4), 0.1768f, 0.1768f));
    CHECK(IsPair(PairOf(MakeSource(0.25f), RIGHT_4), 0.1077f, 0.1585f));
    CHECK(IsPair(PairOf(MakeSource(0.5f), RIGHT_4), 0.0552f, 0.1334f));
    CHECK(IsPair(PairOf(MakeSource(0.75f), RIGHT_4), 0.0193f, 0.1014f));
    CHECK(IsPair(PairOf(MakeSource(1.0f), RIGHT_4), 0.0f, 0.0625f));
}

TEST_CASE("audio spatial scene: stereo pan only changes the flat part")
{
    const auto pair_of = [](float blend, float stereo_pan, const Vector3& position) {
        AudioSource source = MakeSource(blend);
        source.stereo_pan = stereo_pan;
        return PairOf(source, position);
    };
    for (const float stereo_pan : {-1.0f, 0.5f, 1.0f})
    {
        CAPTURE(stereo_pan);
        CHECK(IsPair(pair_of(1.0f, stereo_pan, FRONT_1), 0.1768f, 0.1768f));
        CHECK(IsPair(pair_of(1.0f, stereo_pan, RIGHT_1), 0.0f, 0.25f));
    }
    CHECK(IsPair(pair_of(0.5f, -1.0f, FRONT_1), 0.2134f, 0.0884f));
    CHECK(IsPair(pair_of(0.5f, 0.5f, FRONT_1), 0.1509f, 0.1966f));
    CHECK(IsPair(pair_of(0.5f, 1.0f, RIGHT_4), 0.0f, 0.1563f));
}

TEST_CASE("audio spatial scene: a stereo clip is mixed down")
{
    for (const AssetRef& clip : {LEFT_ONLY_CLIP, RIGHT_ONLY_CLIP})
    {
        CAPTURE(clip == LEFT_ONLY_CLIP);
        CHECK(IsPair(PairOf(MakeSource(1.0f, clip), RIGHT_1), 0.0f, 0.25f));
        CHECK(IsPair(PairOf(MakeSource(1.0f, clip), Vector3{-1.0f, 0.0f, 0.0f}), 0.25f, 0.0f));
        CHECK(IsPair(PairOf(MakeSource(1.0f, clip), FRONT_1), 0.1768f, 0.1768f));
    }
    CHECK(IsPair(PairOf(MakeSource(0.5f, LEFT_ONLY_CLIP), RIGHT_4), 0.0781f, 0.0781f));
    CHECK(IsPair(PairOf(MakeSource(0.5f, RIGHT_ONLY_CLIP), RIGHT_4), 0.0f, 0.1563f));
    CHECK(IsPair(PairOf(MakeSource(1.0f, BOTH_CLIP), RIGHT_1), 0.0f, 0.5f));
}

TEST_CASE("audio spatial scene: one shots use the position")
{
    Spatial spatial;
    AudioSource body = MakeSource();
    body.play_on_awake = false;
    const Entity source = spatial.AddAt(body, RIGHT_4);
    frame_script = [&](SDEngine::Scene::SystemContext& context) {
        context.scene.GetOrCreateAudioScene().PlayOneShot(source, DEFAULT_AUDIO_CLIP);
    };
    spatial.Run(1);
    frame_script = nullptr;
    spatial.Run(9);
    CHECK(spatial.HasPair(0.0f, 0.0625f));

    source.Get<Transform>().local_position = Vector3{-2.0f, 0.0f, 0.0f};
    spatial.Run(10);
    CHECK(spatial.HasPair(0.125f, 0.0f));
}

TEST_CASE("audio spatial scene: clip at point uses the position from its first frame")
{
    Spatial spatial;
    spatial.listener->Add<Transform>(Transform{.local_position = Vector3{100.0f, 0.0f, 0.0f}});
    frame_script = [](SDEngine::Scene::SystemContext& context) {
        context.scene.GetOrCreateAudioScene().PlayClipAtPoint(DEFAULT_AUDIO_CLIP, Vector3{104.0f, 0.0f, 0.0f});
    };
    spatial.Run(1);
    frame_script = nullptr;
    CHECK(spatial.HasPair(0.0f, 0.0625f));
    const std::span<const float> mix = spatial.LastMix();
    bool is_left_silent = true;
    for (size_t index = 0; index < mix.size(); index += 2)
    {
        is_left_silent = is_left_silent && mix[index] == 0.0f;
    }
    CHECK(is_left_silent);
}

TEST_CASE("audio spatial scene: a source without a world matrix follows its parents")
{
    CHECK(IsPair(PlayMadeSource(MadeShape::Child).first, 0.0f, 0.125f));
    CHECK(IsPair(PlayMadeSource(MadeShape::GrandChild).first, 0.0f, 0.125f));
    CHECK(IsPair(PlayMadeSource(MadeShape::GrandChildWithoutTransform).first, 0.0f, 0.25f));
    const MadePairs without_transform = PlayMadeSource(MadeShape::ChildWithoutTransform);
    CHECK(IsPair(without_transform.first, 0.0442f, 0.0442f));
    CHECK(IsPair(without_transform.second, 0.0442f, 0.0442f));
    CHECK(IsPair(PlayMadeSource(MadeShape::UnderParentWithoutTransform).first, 0.0f, 0.125f));
}

TEST_CASE("audio spatial scene: a listener without a transform follows its parent")
{
    Spatial spatial(true, false);
    const Rig rig = AddRig(spatial);
    MoveRig(rig);
    const Entity listener = spatial.AddListener();
    spatial.SetParent(listener, rig.pivot);
    spatial.AddAt(MakeSource(), Vector3{0.0f, 0.0f, 2.0f});
    spatial.Run(10);
    CHECK(spatial.HasPair(0.0f, 0.125f));
}

TEST_CASE("audio spatial scene: a broken hierarchy ends the walk")
{
    Spatial spatial;
    SUBCASE("a parent that does not exist is the root")
    {
        const Entity entity = spatial.AddTransform(Transform{.local_position = Vector3{1.0f, 2.0f, 3.0f}});
        entity.Add<SDEngine::Scene::Parent>(SDEngine::Scene::Parent{.parent = TestGuid(6100)});
        const Vector3 position = SDEngine::Scene::GetAudioSourcePosition(spatial.GetScene(), entity);
        CHECK(position == Vector3{1.0f, 2.0f, 3.0f});
    }
    SUBCASE("a loop ends")
    {
        const Entity first = spatial.AddEntity();
        const Entity second = spatial.AddEntity();
        first.Add<SDEngine::Scene::Parent>(SDEngine::Scene::Parent{.parent = second.GetGuid()});
        second.Add<SDEngine::Scene::Parent>(SDEngine::Scene::Parent{.parent = first.GetGuid()});
        const Vector3 position = SDEngine::Scene::GetAudioSourcePosition(spatial.GetScene(), first);
        CHECK(position == Vector3{});
    }
}

TEST_CASE("audio spatial scene: moving ten meters is smooth")
{
    SUBCASE("away from the listener")
    {
        CheckSmoothMove(MakeSource(), FRONT_1, Vector3{0.0f, 0.0f, 11.0f}, 0.0643f, 0.0643f);
    }
    SUBCASE("from the right to the left")
    {
        CheckSmoothMove(MakeSource(), Vector3{5.0f, 0.0f, 0.0f}, Vector3{-5.0f, 0.0f, 0.0f}, 0.2f, 0.0f);
    }
    SUBCASE("with a linear rolloff")
    {
        AudioSource source = MakeSource();
        source.volume_rolloff = AudioRolloffMode::Linear;
        source.min_distance = 1.0f;
        source.max_distance = 11.0f;
        CheckSmoothMove(source, FRONT_1, Vector3{0.0f, 0.0f, 11.0f}, 0.0f, 0.0f);
    }
}

TEST_CASE("audio spatial scene: far voices give way first")
{
    Spatial spatial(false);
    std::vector<Entity> sources;
    for (uint32_t index = 0; index < 33; ++index)
    {
        sources.push_back(spatial.AddAt(MakeSource(), Vector3{0.0f, 0.0f, index == 0 ? 100.0f : 1.0f}));
    }
    spatial.Run(10);
    CHECK_FALSE(spatial.IsMixed(sources[0]));
    for (uint32_t index = 1; index < 33; ++index)
    {
        CHECK(spatial.IsMixed(sources[index]));
    }
}

TEST_CASE("audio spatial scene: changes apply on the next frame")
{
    Spatial spatial;
    const Entity source = spatial.AddAt(MakeSource(), RIGHT_4);
    spatial.Run(10);
    CHECK(spatial.HasPair(0.0f, 0.0625f));

    source.Get<AudioSource>().min_distance = 2.0f;
    spatial.Run(1);
    CHECK(spatial.HasPair(0.0f, 0.125f));

    source.Get<AudioSource>().volume_rolloff = AudioRolloffMode::Linear;
    spatial.Run(1);
    CHECK(spatial.HasPair(0.0f, 0.249f));

    source.Get<AudioSource>().max_distance = 6.0f;
    spatial.Run(1);
    CHECK(spatial.HasPair(0.0f, 0.125f));

    source.Get<AudioSource>().spatial_blend = 0.5f;
    spatial.Run(1);
    CHECK(spatial.HasPair(0.0663f, 0.16f));
}

TEST_CASE("audio spatial scene: moving sources do not allocate")
{
    Spatial spatial(false);
    std::vector<Entity> sources;
    for (uint32_t index = 0; index < 100; ++index)
    {
        AudioSource source = MakeSource(index % 2 == 0 ? 1.0f : 0.5f);
        source.volume_rolloff = static_cast<AudioRolloffMode>(index % 3);
        source.max_distance = 50.0f;
        source.volume_rolloff_curve =
            Curve{.keys = {CurveKey{.time = 0.0f, .value = 1.0f}, CurveKey{.time = 0.5f, .value = 0.25f},
                           CurveKey{.time = 1.0f, .value = 0.5f}}};
        sources.push_back(spatial.AddAt(source, Vector3{static_cast<float>(index), 0.0f, 1.0f}));
    }
    const auto move = [&](uint32_t frame) {
        for (const Entity source : sources)
        {
            source.Get<Transform>().local_position.z = 1.0f + static_cast<float>(frame % 60);
        }
    };
    for (uint32_t frame = 0; frame < 60; ++frame)
    {
        move(frame);
        spatial.Run(1);
    }
    REQUIRE(spatial.VoiceCount() == 100);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (uint32_t frame = 0; frame < 600; ++frame)
    {
        move(frame);
        spatial.Run(1);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
}

TEST_CASE("audio spatial scene: spread reaches the voice")
{
    const auto pair_at = [](float spread, float spatial_blend = 1.0f) {
        AudioSource source = MakeSource(spatial_blend);
        source.spread = spread;
        return PairOf(source, RIGHT_1);
    };
    CHECK(IsPair(pair_at(0.0f), 0.0f, 0.25f));
    CHECK(IsPair(pair_at(180.0f), 0.1768f, 0.1768f));
    CHECK(IsPair(pair_at(360.0f), 0.25f, 0.0f));
    CHECK(IsPair(pair_at(-10.0f), 0.0f, 0.25f));
    CHECK(IsPair(pair_at(400.0f), 0.25f, 0.0f));
    CHECK(IsPair(pair_at(NOT_A_NUMBER), 0.0f, 0.25f));
    CHECK(IsPair(pair_at(360.0f, 0.0f), 0.125f, 0.125f));
}

TEST_CASE("audio spatial scene: spread of a stereo clip matches unity")
{
    struct Row
    {
        float spread;
        // 真右では、左だけの音と右だけの音が同じになる。
        StereoPair right;
        StereoPair front_of_left_clip;
    };
    constexpr Row ROWS[] = {
        {0.0f, {0.0f, 0.25f}, {0.1768f, 0.1768f}},
        {90.0f, {0.0647f, 0.2415f}, {0.2415f, 0.0647f}},
        {180.0f, {0.1768f, 0.1768f}, {0.25f, 0.0f}},
        {360.0f, {0.25f, 0.0f}, {0.1768f, 0.1768f}},
    };
    for (const Row& row : ROWS)
    {
        CAPTURE(row.spread);
        AudioSource left = MakeSource(1.0f, LEFT_ONLY_CLIP);
        AudioSource right = MakeSource(1.0f, RIGHT_ONLY_CLIP);
        left.spread = row.spread;
        right.spread = row.spread;
        CHECK(IsPair(PairOf(left, RIGHT_1), row.right.left, row.right.right));
        CHECK(IsPair(PairOf(right, RIGHT_1), row.right.left, row.right.right));
        CHECK(IsPair(PairOf(left, FRONT_1), row.front_of_left_clip.left, row.front_of_left_clip.right));
        CHECK(IsPair(PairOf(right, FRONT_1), row.front_of_left_clip.right, row.front_of_left_clip.left));
    }
}

TEST_CASE("audio spatial scene: spread mixes with the blend and the pan")
{
    const auto pair_at = [](float stereo_pan) {
        AudioSource source = MakeSource(0.5f);
        source.spread = 90.0f;
        source.stereo_pan = stereo_pan;
        return PairOf(source, RIGHT_4);
    };
    CHECK(IsPair(pair_at(0.0f), 0.0593f, 0.1145f));
    CHECK(IsPair(pair_at(-1.0f), 0.0593f, 0.0755f));
    CHECK(IsPair(pair_at(0.5f), 0.0398f, 0.1145f));
}

TEST_CASE("audio spatial scene: a broken position with spread stays silent and recovers")
{
    for (const bool breaks_listener : {false, true})
    {
        for (const float broken : {NOT_A_NUMBER, POSITIVE_INFINITY})
        {
            for (const bool is_half : {false, true})
            {
                CAPTURE(breaks_listener);
                CAPTURE(broken);
                CAPTURE(is_half);
                Spatial spatial;
                spatial.listener->Add<Transform>(Transform{});
                AudioSource source = MakeSource(is_half ? 0.5f : 1.0f);
                source.spread = 90.0f;
                const Entity entity = spatial.AddAt(source, RIGHT_1);
                const Entity target = breaks_listener ? *spatial.listener : entity;
                spatial.Run(10);
                target.Get<Transform>().local_position.x = broken;
                for (uint32_t frame = 0; frame < 10; ++frame)
                {
                    spatial.Run(1);
                    CHECK(IsAllFinite(spatial.LastMix()));
                }
                CHECK(spatial.HasPair(is_half ? 0.0754f : 0.0f, is_half ? 0.0754f : 0.0f));
                target.Get<Transform>().local_position.x = breaks_listener ? 0.0f : 1.0f;
                spatial.Run(10);
                CHECK(spatial.HasPair(is_half ? 0.0949f : 0.0647f, is_half ? 0.1832f : 0.2415f));
            }
        }
    }
}
