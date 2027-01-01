#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AudioMixerFile.h"
#include "Audio/AudioVoice.h"
#include "Common/AllocationCounter.h"
#include "Scene/Audio/AudioMixerState.h"
#include "Scene/AudioTestHelpers.h"

using SDEngine::AssetRef;
using SDEngine::Guid;
using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::AudioLogCapture;
using SDEngine::Tests::CENTER_LEVEL;
using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
using SDEngine::Tests::Near;
using SDEngine::Tests::TestGuid;
namespace Asset = SDEngine::Asset;
namespace Scene = SDEngine::Scene;

namespace
{
    constexpr int64_t FIRST_GROUP_FILE_ID = 24300002;
    constexpr uint32_t GROUP_COUNT = 5;
    const Guid MIXER = TestGuid(4950);
    const Guid OTHER_MIXER = TestGuid(4951);

    struct GroupSpec
    {
        int32_t parent = -1;
        float volume = 0.0f;
        bool is_muted = false;
        bool is_solo = false;
    };

    [[nodiscard]] std::shared_ptr<const Asset::AudioMixerDesc> MakeMixer(const std::vector<GroupSpec>& specs)
    {
        auto desc = std::make_shared<Asset::AudioMixerDesc>();
        Asset::AudioMixerSnapshotDesc snapshot{.file_id = 24500006, .name = "Snapshot", .volumes = {}};
        for (size_t index = 0; index < specs.size(); ++index)
        {
            desc->groups.push_back(
                Asset::AudioMixerGroupDesc{.file_id = FIRST_GROUP_FILE_ID + static_cast<int64_t>(index),
                                           .name = "Group",
                                           .parent = specs[index].parent,
                                           .is_muted = specs[index].is_muted,
                                           .is_solo = specs[index].is_solo});
            snapshot.volumes.push_back(specs[index].volume);
        }
        desc->snapshots.push_back(std::move(snapshot));
        return desc;
    }

    // Master の下に、count - 1 個のグループを並べる。1 番のグループだけ、音量を volume にする。
    [[nodiscard]] std::shared_ptr<const Asset::AudioMixerDesc> MakeWideMixer(uint32_t count, float volume)
    {
        std::vector<GroupSpec> specs(count, GroupSpec{.parent = 0});
        specs[0].parent = -1;
        specs[1].volume = volume;
        return MakeMixer(specs);
    }

    // Master > A > (A1, A2) と、Master > B。
    [[nodiscard]] std::vector<GroupSpec> MakeTree()
    {
        return {GroupSpec{.parent = -1}, GroupSpec{.parent = 0}, GroupSpec{.parent = 1}, GroupSpec{.parent = 1},
                GroupSpec{.parent = 0}};
    }

    [[nodiscard]] std::vector<GroupSpec> MakeTree(uint32_t mute_mask, uint32_t solo_mask)
    {
        std::vector<GroupSpec> specs = MakeTree();
        for (uint32_t index = 0; index < GROUP_COUNT; ++index)
        {
            specs[index].is_muted = (mute_mask >> index & 1U) != 0;
            specs[index].is_solo = (solo_mask >> index & 1U) != 0;
        }
        return specs;
    }

    [[nodiscard]] AssetRef GroupRef(const Guid& mixer, uint32_t index)
    {
        return AssetRef{mixer, FIRST_GROUP_FILE_ID + static_cast<int64_t>(index)};
    }

    [[nodiscard]] Scene::AudioSource LoopingSource(const AssetRef& output)
    {
        return Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = output, .loop = true};
    }

    // 最後の組の、グループを通さないときに対する倍率。
    [[nodiscard]] double GainOf(AudioFixture& fixture)
    {
        return static_cast<double>(fixture.LastPair().left) / static_cast<double>(CENTER_LEVEL);
    }

    // 新しいシーンで、index 番のグループへ出した音を 10 フレーム鳴らしたときの倍率。
    [[nodiscard]] double Measure(const std::vector<GroupSpec>& specs, uint32_t index)
    {
        AudioFixture fixture;
        fixture.mixers.Set(MIXER, MakeMixer(specs));
        fixture.AddListener();
        fixture.AddSource(LoopingSource(GroupRef(MIXER, index)));
        fixture.Run(10);
        return GainOf(fixture);
    }

    constexpr Scene::FrameAdvance EDITING{.run_play_only = false, .is_step = false};
    constexpr Scene::FrameAdvance RESTART{.run_play_only = false, .is_step = false, .restarts_play = true};
    constexpr Scene::FrameAdvance STEP{.run_play_only = true, .is_step = true};
    constexpr double HALF = 0.5012;

    // 直前のフレームの 120 番目の組の倍率。鳴り始めの声は、ここで半分の大きさになる。
    [[nodiscard]] double MiddleGainOf(AudioFixture& fixture)
    {
        const std::span<const float> mix = fixture.runner->GetAudioOutput().GetLastMix();
        REQUIRE(mix.size() > 240);
        return static_cast<double>(mix[240]) / static_cast<double>(CENTER_LEVEL);
    }
}

TEST_CASE("audio mixer: volume of the group and its parent")
{
    std::vector<GroupSpec> specs = MakeTree();
    specs[1].volume = -6.0f;
    CHECK(Near(Measure(specs, 1), HALF));
    specs[0].volume = -6.0f;
    CHECK(Near(Measure(specs, 1), 0.2512));
    specs[0].volume = 0.0f;
    specs[1].volume = -80.0f;
    CHECK(Measure(specs, 1) == 0.0);
    specs[1].volume = -79.9f;
    CHECK(Near(Measure(specs, 1), 0.0001, 0.00001));
}

TEST_CASE("audio mixer: mute and solo match the measured table")
{
    struct Row
    {
        uint32_t mute_mask;
        uint32_t solo_mask;
        std::array<int, GROUP_COUNT> expected;
    };
    // ビットは、Master、A、A1、A2、B の順。
    constexpr uint32_t MASTER = 1;
    constexpr uint32_t A = 2;
    constexpr uint32_t A1 = 4;
    constexpr uint32_t B = 16;
    const std::array<Row, 12> rows = {{
        {0, 0, {1, 1, 1, 1, 1}},
        {MASTER, 0, {0, 0, 0, 0, 0}},
        {A, 0, {1, 0, 0, 0, 1}},
        {A1, 0, {1, 1, 0, 1, 1}},
        {0, MASTER, {1, 1, 1, 1, 1}},
        {0, A, {0, 1, 1, 1, 0}},
        {0, A1, {0, 0, 1, 0, 0}},
        {0, A1 | B, {0, 0, 1, 0, 1}},
        {A1, A, {0, 1, 1, 1, 0}},
        {A, A1, {0, 0, 1, 0, 0}},
        {MASTER, A, {0, 1, 1, 1, 0}},
        {A, A, {0, 1, 1, 1, 0}},
    }};
    for (const Row& row : rows)
    {
        for (uint32_t index = 0; index < GROUP_COUNT; ++index)
        {
            CAPTURE(row.mute_mask);
            CAPTURE(row.solo_mask);
            CAPTURE(index);
            CHECK(Near(Measure(MakeTree(row.mute_mask, row.solo_mask), index), row.expected[index]));
        }
    }
}

TEST_CASE("audio mixer: mute and solo in every pair")
{
    const std::array<std::vector<uint32_t>, GROUP_COUNT> lineages = {{{0}, {1, 0}, {2, 1, 0}, {3, 1, 0}, {4, 0}}};
    uint32_t next_group_id = 1;
    uint32_t next_effect_id = 1;
    uint32_t mismatches = 0;
    for (uint32_t mute_mask = 0; mute_mask < 32; ++mute_mask)
    {
        for (uint32_t solo_mask = 0; solo_mask < 32; ++solo_mask)
        {
            Scene::AudioMixerState state;
            state.SetDesc(MakeMixer(MakeTree(mute_mask, solo_mask)), next_group_id, next_effect_id);
            std::vector<SDEngine::Audio::MixerGroupDesc> groups;
            state.AppendGroups(groups);
            REQUIRE(groups.size() == GROUP_COUNT);
            for (uint32_t index = 0; index < GROUP_COUNT; ++index)
            {
                uint32_t lineage_mask = 0;
                for (const uint32_t member : lineages[index])
                {
                    lineage_mask |= 1U << member;
                }
                const bool expected =
                    solo_mask != 0 ? (lineage_mask & solo_mask) != 0 : (lineage_mask & mute_mask) == 0;
                if (groups[index].passes_voices != expected || groups[index].gain != 1.0f)
                {
                    ++mismatches;
                }
            }
        }
    }
    CHECK(mismatches == 0);
}

TEST_CASE("audio mixer: a silent parent still scales the child")
{
    std::vector<GroupSpec> specs = MakeTree(0, 4);
    specs[0].volume = -6.0f;
    specs[1].volume = -6.0f;
    specs[2].volume = -6.0f;
    CHECK(Near(Measure(specs, 2), 0.1259));
}

TEST_CASE("audio mixer: solo stays inside one mixer")
{
    // 聞こえない音で、Solo のある Audio Mixer を使っている状態にする。
    Scene::AudioSource silent = LoopingSource(GroupRef(MIXER, 2));
    silent.mute = true;
    for (const AssetRef& output : {GroupRef(OTHER_MIXER, 1), AssetRef{}})
    {
        AudioFixture fixture;
        fixture.mixers.Set(MIXER, MakeMixer(MakeTree(0, 4)));
        fixture.mixers.Set(OTHER_MIXER, MakeMixer(MakeTree()));
        fixture.AddListener();
        fixture.AddSource(silent);
        fixture.AddSource(LoopingSource(output));
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), 1.0));
    }
    // Solo が効いていることの確かめ。
    CHECK(Near(Measure(MakeTree(0, 4), 1), 0.0));
}

TEST_CASE("audio mixer: a missing group plays without a group")
{
    for (const AssetRef& output : {GroupRef(MIXER, 99), GroupRef(OTHER_MIXER, 1)})
    {
        AudioLogCapture log;
        AudioFixture fixture;
        fixture.mixers.Set(MIXER, MakeMixer(MakeTree()));
        fixture.AddListener();
        fixture.AddSource(LoopingSource(output));
        fixture.Run(60);
        CHECK(Near(GainOf(fixture), 1.0));
        CHECK(log.warnings.size() == 1);
    }
}

TEST_CASE("audio mixer: the warning comes back after a repair")
{
    std::vector<GroupSpec> repaired = MakeTree();
    repaired[4].volume = -6.0f;
    std::vector<GroupSpec> broken = MakeTree();
    broken.pop_back();
    for (const bool removes_mixer : {false, true})
    {
        CAPTURE(removes_mixer);
        AudioLogCapture log;
        AudioFixture fixture;
        const auto break_it = [&] { fixture.mixers.Set(MIXER, removes_mixer ? nullptr : MakeMixer(broken)); };
        break_it();
        fixture.AddListener();
        fixture.AddSource(LoopingSource(GroupRef(MIXER, 4)));
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), 1.0));
        fixture.mixers.Set(MIXER, MakeMixer(repaired));
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), HALF));
        break_it();
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), 1.0));
        CHECK(log.warnings.size() == 2);
    }
}

TEST_CASE("audio mixer: an empty output skips the groups")
{
    AudioLogCapture log;
    AudioFixture fixture;
    fixture.mixers.Set(MIXER, MakeWideMixer(3, -6.0f));
    fixture.AddListener();
    fixture.AddSource(LoopingSource(AssetRef{}));
    fixture.Run(10);
    CHECK(Near(GainOf(fixture), 1.0));
    CHECK(log.warnings.empty());
}

TEST_CASE("audio mixer: a new asset is used in the next frame")
{
    AudioFixture fixture;
    fixture.mixers.Set(MIXER, MakeWideMixer(3, 0.0f));
    fixture.AddListener();
    fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
    fixture.Run(10);
    CHECK(Near(GainOf(fixture), 1.0));
    fixture.mixers.Set(MIXER, MakeWideMixer(3, -20.0f));
    fixture.Run(1);
    CHECK(Near(GainOf(fixture), 0.1));
}

TEST_CASE("audio mixer: changing the output keeps the position")
{
    AudioFixture fixture;
    fixture.mixers.Set(MIXER, MakeWideMixer(3, -6.0f));
    fixture.AddListener();
    const Scene::Entity source = fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
    fixture.Run(10);
    REQUIRE(fixture.VoiceCount() == 1);
    const double before = fixture.PositionOf(source);
    source.Get<Scene::AudioSource>().output = AssetRef{};
    fixture.mixers.Remove(MIXER);
    float peak = 0.0f;
    for (int frame = 0; frame < 2; ++frame)
    {
        fixture.Run(1);
        for (const float sample : fixture.runner->GetAudioOutput().GetLastMix())
        {
            peak = std::max(peak, sample);
        }
        if (frame == 0)
        {
            CHECK(Near(fixture.PositionOf(source) - before, 1.0 / 60.0, 0.0001));
        }
    }
    CHECK(fixture.VoiceCount() == 1);
    CHECK(Near(GainOf(fixture), 1.0));
    CHECK(static_cast<double>(peak) <= static_cast<double>(CENTER_LEVEL) * 1.001);
}

TEST_CASE("audio mixer: a restart forgets the mixers and the warnings")
{
    SUBCASE("the asset value is used again")
    {
        AudioFixture fixture;
        fixture.mixers.Set(MIXER, MakeWideMixer(3, -6.0f));
        fixture.AddListener();
        fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
        fixture.Run(10);
        fixture.mixers.Set(MIXER, MakeWideMixer(3, -20.0f));
        fixture.Run(1, RESTART);
        fixture.Run(1);
        CHECK(Near(GainOf(fixture), 0.1));
    }
    SUBCASE("the warning is reported again")
    {
        AudioLogCapture log;
        AudioFixture fixture;
        fixture.AddListener();
        fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
        fixture.Run(10);
        fixture.Run(1, RESTART);
        fixture.Run(10);
        CHECK(log.warnings.size() == 2);
    }
    SUBCASE("the groups of the last play are not counted")
    {
        AudioLogCapture log;
        AudioFixture fixture;
        fixture.mixers.Set(MIXER, MakeWideMixer(100, -6.0f));
        fixture.mixers.Set(OTHER_MIXER, MakeWideMixer(100, -20.0f));
        fixture.AddListener();
        const Scene::Entity source = fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
        fixture.Run(10);
        source.Get<Scene::AudioSource>().output = GroupRef(OTHER_MIXER, 1);
        fixture.Run(1, RESTART);
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), 0.1));
        CHECK(log.warnings.empty());
    }
}

TEST_CASE("audio mixer: new content is taken in without playing voices")
{
    SUBCASE("in a step frame")
    {
        AudioFixture fixture;
        fixture.mixers.Set(MIXER, MakeWideMixer(3, 0.0f));
        fixture.AddListener();
        fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
        fixture.Run(10);
        fixture.Run(1, EDITING);
        fixture.mixers.Set(MIXER, MakeWideMixer(3, -20.0f));
        fixture.Run(1, STEP);
        fixture.Run(1);
        CHECK(Near(MiddleGainOf(fixture), 0.05, 0.005));
    }
    SUBCASE("in a frame without audio sources")
    {
        AudioFixture fixture;
        fixture.mixers.Set(MIXER, MakeWideMixer(3, 0.0f));
        fixture.AddListener();
        fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
        fixture.Run(10);
        fixture.holder.Replace(std::make_unique<Scene::Scene>());
        fixture.AddListener();
        fixture.mixers.Set(MIXER, MakeWideMixer(3, -20.0f));
        fixture.Run(1);
        fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
        fixture.Run(1);
        CHECK(Near(MiddleGainOf(fixture), 0.05, 0.005));
    }
}

TEST_CASE("audio mixer: one shots use the output")
{
    AudioFixture fixture;
    fixture.mixers.Set(MIXER, MakeWideMixer(3, -6.0f));
    fixture.AddListener();
    Scene::AudioSource stopped{.output = GroupRef(MIXER, 1), .play_on_awake = false};
    const Scene::Entity source = fixture.AddSource(stopped);
    fixture.Run(1);
    fixture.GetScene().GetOrCreateAudioScene().PlayOneShot(source, DEFAULT_AUDIO_CLIP);
    fixture.Run(10);
    CHECK(Near(GainOf(fixture), HALF));
}

TEST_CASE("audio mixer: too many groups")
{
    constexpr uint32_t LIMIT = SDEngine::Audio::MAX_MIXER_GROUPS;
    SUBCASE("a new mixer")
    {
        AudioLogCapture log;
        AudioFixture fixture;
        fixture.mixers.Set(MIXER, MakeWideMixer(LIMIT + 1, -6.0f));
        fixture.AddListener();
        fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), 1.0));
        fixture.mixers.Set(MIXER, MakeWideMixer(LIMIT, -6.0f));
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), HALF));
        CHECK(log.warnings.size() == 1);
    }
    SUBCASE("a mixer that grows while it plays")
    {
        AudioLogCapture log;
        AudioFixture fixture;
        fixture.mixers.Set(MIXER, MakeWideMixer(3, -6.0f));
        fixture.AddListener();
        fixture.AddSource(LoopingSource(GroupRef(MIXER, 1)));
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), HALF));
        fixture.mixers.Set(MIXER, MakeWideMixer(LIMIT + 1, -20.0f));
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), HALF));
        fixture.mixers.Set(MIXER, MakeWideMixer(LIMIT, -20.0f));
        fixture.Run(10);
        CHECK(Near(GainOf(fixture), 0.1));
        CHECK(log.warnings.size() == 1);
    }
}

TEST_CASE("audio mixer: no allocation in a steady scene")
{
    AudioFixture fixture(false);
    fixture.mixers.Set(MIXER, MakeWideMixer(20, -6.0f));
    fixture.AddListener();
    for (uint32_t index = 0; index < 100; ++index)
    {
        fixture.AddSource(LoopingSource(GroupRef(MIXER, index % 20)));
    }
    fixture.Run(60);
    REQUIRE(fixture.VoiceCount() == 100);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.Run(600);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
}
