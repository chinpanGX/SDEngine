#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetGuid.h"
#include "Asset/AudioMixerFile.h"
#include "EditorLink/AudioMeterService.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/AudioTestHelpers.h"

using SDEngine::AssetRef;
using SDEngine::Guid;
using SDEngine::Asset::AssetGuid;
using SDEngine::EditorLink::AudioMeters;
using SDEngine::EditorLink::AudioMeterService;
using SDEngine::EditorLink::Envelope;
using SDEngine::EditorLink::MakeEnvelope;
using SDEngine::EditorLink::ReadMessage;
using SDEngine::EditorLink::SubscribeAudioMeters;
using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
using SDEngine::Tests::Near;
using SDEngine::Tests::TestGuid;
using SDEngine::Tests::Audio::MakeConstantClip;
using SDEngine::Tests::Audio::MakeSineClip;
using SDEngine::Tests::Audio::SAMPLE_RATE;
namespace Asset = SDEngine::Asset;
namespace Scene = SDEngine::Scene;

namespace
{
    constexpr int64_t MASTER_FILE_ID = 24300002;
    constexpr uint32_t FRAMES_PER_SECOND = 60;
    const Guid MIXER = TestGuid(4960);
    const Guid UNUSED_MIXER = TestGuid(4961);
    const AssetRef SINE_CLIP{TestGuid(4962), 0};
    const AssetRef LOUD_CLIP{TestGuid(4963), 0};

    // Master の下に、child_volumes の数だけグループを並べる。値は dB。
    [[nodiscard]] std::shared_ptr<const Asset::AudioMixerDesc> MakeMixer(const std::vector<float>& child_volumes)
    {
        auto desc = std::make_shared<Asset::AudioMixerDesc>();
        Asset::AudioMixerSnapshotDesc snapshot{.file_id = 24500006, .name = "Snapshot", .volumes = {0.0f}};
        desc->groups.push_back(Asset::AudioMixerGroupDesc{.file_id = MASTER_FILE_ID, .name = "Master", .parent = -1});
        for (size_t index = 0; index < child_volumes.size(); ++index)
        {
            desc->groups.push_back(Asset::AudioMixerGroupDesc{
                .file_id = MASTER_FILE_ID + 1 + static_cast<int64_t>(index), .name = "Group", .parent = 0});
            snapshot.volumes.push_back(child_volumes[index]);
        }
        desc->snapshots.push_back(std::move(snapshot));
        return desc;
    }

    [[nodiscard]] AssetRef GroupRef(uint32_t index)
    {
        return AssetRef{MIXER, MASTER_FILE_ID + static_cast<int64_t>(index)};
    }

    [[nodiscard]] float MaxAbs(std::span<const float> values)
    {
        float result = 0.0f;
        for (const float value : values)
        {
            result = std::max(result, std::abs(value));
        }
        return result;
    }

    // 送った 1 回分と、その前に送ってからの、混ぜた波形の絶対値の最大。
    struct Sent
    {
        AudioMeters meters;
        float mix_peak = 0.0f;
        // 送ったフレームだけの、混ぜた波形の絶対値の最大。
        float last_frame_peak = 0.0f;
    };

    // 再生中のシーンで、受け口を本番と同じ順（メッセージ、システム、Update）に動かす。時計は、1/60 秒ずつ進める。
    struct MeterRig
    {
        void Subscribe(const Guid& mixer)
        {
            REQUIRE(
                this->service.HandleMessage(MakeEnvelope(SubscribeAudioMeters{.guid = AssetGuid(mixer).ToString()})));
        }

        void Unsubscribe()
        {
            REQUIRE(this->service.HandleMessage(MakeEnvelope(SubscribeAudioMeters{.guid = ""})));
        }

        void Advance(uint32_t frame_count)
        {
            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                this->fixture.Run(1);
                this->last_frame_peak = MaxAbs(this->fixture.runner->GetAudioOutput().GetLastMix());
                this->mix_peak = std::max(this->mix_peak, this->last_frame_peak);
                ++this->frame_index;
                // 6 フレームで、ちょうど 0.1 秒を超える（端数で 1 フレーム遅れない）。
                const auto started = std::chrono::steady_clock::now();
                this->service.Update(AudioMeterService::Clock::time_point{} +
                                     std::chrono::microseconds(this->frame_index * 16667LL));
                this->longest_update = std::max(this->longest_update, std::chrono::steady_clock::now() - started);
            }
        }

        void Receive(const Envelope& envelope)
        {
            REQUIRE(envelope.type == AudioMeters::TYPE_NAME);
            const auto meters = ReadMessage<AudioMeters>(envelope);
            REQUIRE(meters.has_value());
            REQUIRE(meters->file_ids.size() == meters->peaks.size());
            this->sent.push_back(
                Sent{.meters = *meters, .mix_peak = this->mix_peak, .last_frame_peak = this->last_frame_peak});
            this->mix_peak = 0.0f;
        }

        AudioFixture fixture;
        std::vector<Sent> sent;
        float mix_peak = 0.0f;
        float last_frame_peak = 0.0f;
        int64_t frame_index = 0;
        // Update の 1 回の時間の最大。送る回を含む。
        std::chrono::steady_clock::duration longest_update{};
        AudioMeterService service{[this](const Envelope& envelope) { this->Receive(envelope); },
                                  this->fixture.runner->GetAudioOutput()};
    };

    // 0.25 の音を 1 番、440 Hz の正弦波を 2 番（-6 dB）のグループで、1 秒鳴らす。
    // TaskScheduler は同時に 1 つしか作れないので、呼ぶたびに作って捨てる。
    [[nodiscard]] std::vector<Sent> PlayTwoGroups(bool plays_constant, bool plays_sine)
    {
        MeterRig rig;
        rig.fixture.provider.Set(SINE_CLIP, MakeSineClip(440.0, 0.8, SAMPLE_RATE));
        rig.fixture.mixers.Set(MIXER, MakeMixer({0.0f, -6.0f}));
        rig.fixture.AddListener();
        // 鳴らさないほうも、グループを使ったままにする。送る並びを、3 つにそろえるため。
        rig.fixture.AddSource(Scene::AudioSource{
            .audio_clip = DEFAULT_AUDIO_CLIP, .output = GroupRef(1), .mute = !plays_constant, .loop = true});
        rig.fixture.AddSource(
            Scene::AudioSource{.audio_clip = SINE_CLIP, .output = GroupRef(2), .mute = !plays_sine, .loop = true});
        rig.Subscribe(MIXER);
        rig.Advance(FRAMES_PER_SECOND);
        return rig.sent;
    }
}

TEST_CASE("audio meter: peaks match the mixed wave")
{
    const std::vector<Sent> both = PlayTwoGroups(true, true);
    const std::vector<Sent> constant_only = PlayTwoGroups(true, false);
    const std::vector<Sent> sine_only = PlayTwoGroups(false, true);

    REQUIRE(both.size() >= 10);
    REQUIRE(constant_only.size() == both.size());
    REQUIRE(sine_only.size() == both.size());
    for (size_t index = 0; index < both.size(); ++index)
    {
        CAPTURE(index);
        const AudioMeters& meters = both[index].meters;
        CHECK(meters.guid == AssetGuid(MIXER).ToString());
        REQUIRE(meters.file_ids == std::vector<int64_t>{MASTER_FILE_ID, MASTER_FILE_ID + 1, MASTER_FILE_ID + 2});
        CHECK(both[index].mix_peak > 0.3f);
        CHECK(Near(meters.peaks[0], both[index].mix_peak));
        CHECK(Near(meters.peaks[1], constant_only[index].mix_peak));
        CHECK(Near(meters.peaks[2], sine_only[index].mix_peak));
        CHECK(constant_only[index].mix_peak > 0.1f);
        CHECK(sine_only[index].mix_peak > 0.1f);
    }
}

TEST_CASE("audio meter: a short peak is not lost")
{
    MeterRig rig;
    // 1 フレーム（800 標本）だけの大きい音。
    rig.fixture.provider.Set(LOUD_CLIP, MakeConstantClip(0.9f, SAMPLE_RATE / FRAMES_PER_SECOND));
    rig.fixture.mixers.Set(MIXER, MakeMixer({}));
    rig.fixture.AddListener();
    rig.fixture.AddSource(Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = GroupRef(0), .loop = true});
    rig.Subscribe(MIXER);
    rig.Advance(1);
    REQUIRE(rig.sent.size() == 1);

    rig.fixture.AddSource(Scene::AudioSource{.audio_clip = LOUD_CLIP, .output = GroupRef(0)});
    rig.Advance(6);

    REQUIRE(rig.sent.size() == 2);
    const Sent& second = rig.sent[1];
    REQUIRE(second.meters.peaks.size() == 1);
    CHECK(second.mix_peak > 0.6f);
    CHECK(second.last_frame_peak < 0.3f);
    CHECK(Near(second.meters.peaks[0], second.mix_peak));
}

TEST_CASE("audio meter: nothing is sent without a subscription")
{
    MeterRig rig;
    rig.fixture.mixers.Set(MIXER, MakeMixer({}));
    rig.fixture.AddListener();
    rig.fixture.AddSource(Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = GroupRef(0), .loop = true});

    rig.Advance(FRAMES_PER_SECOND);
    CHECK(rig.sent.empty());

    rig.Subscribe(MIXER);
    rig.Advance(FRAMES_PER_SECOND);
    CHECK(!rig.sent.empty());
    rig.sent.clear();
    rig.Unsubscribe();
    rig.Advance(FRAMES_PER_SECOND);
    CHECK(rig.sent.empty());
}

TEST_CASE("audio meter: sends ten times a second at most")
{
    MeterRig rig;
    rig.fixture.mixers.Set(MIXER, MakeMixer({}));
    rig.fixture.AddListener();
    rig.fixture.AddSource(Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = GroupRef(0), .loop = true});
    rig.Subscribe(MIXER);

    rig.Advance(FRAMES_PER_SECOND);

    CHECK(rig.sent.size() >= 10);
    CHECK(rig.sent.size() <= 11);
}

TEST_CASE("audio meter: old peaks are dropped")
{
    MeterRig rig;
    rig.fixture.provider.Set(LOUD_CLIP, MakeConstantClip(0.9f, SAMPLE_RATE / 10));
    rig.fixture.mixers.Set(MIXER, MakeMixer({}));
    rig.fixture.AddListener();
    rig.fixture.AddSource(Scene::AudioSource{.audio_clip = LOUD_CLIP, .output = GroupRef(0)});
    // 0.1 秒の音が鳴り終わり、そのあとは無音。
    rig.Advance(30);
    REQUIRE(rig.mix_peak > 0.6f);
    REQUIRE(rig.last_frame_peak == 0.0f);

    rig.Subscribe(MIXER);
    rig.Advance(1);

    REQUIRE(rig.sent.size() == 1);
    REQUIRE(rig.sent[0].meters.peaks.size() == 1);
    CHECK(rig.sent[0].meters.peaks[0] == 0.0f);
}

TEST_CASE("audio meter: an unused mixer sends one empty list")
{
    MeterRig rig;
    rig.fixture.mixers.Set(MIXER, MakeMixer({}));
    rig.fixture.AddListener();
    rig.fixture.AddSource(Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = GroupRef(0), .loop = true});
    rig.Subscribe(UNUSED_MIXER);

    rig.Advance(FRAMES_PER_SECOND);

    REQUIRE(rig.sent.size() == 1);
    CHECK(rig.sent[0].meters.guid == AssetGuid(UNUSED_MIXER).ToString());
    CHECK(rig.sent[0].meters.file_ids.empty());
    CHECK(rig.sent[0].meters.peaks.empty());
}

TEST_CASE("audio meter: all groups of a large mixer are sent")
{
    constexpr size_t GROUP_COUNT = 128;
    MeterRig rig;
    rig.fixture.mixers.Set(MIXER, MakeMixer(std::vector<float>(GROUP_COUNT - 1, 0.0f)));
    rig.fixture.AddListener();
    rig.fixture.AddSource(
        Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = GroupRef(GROUP_COUNT - 1), .loop = true});
    rig.Subscribe(MIXER);

    rig.Advance(FRAMES_PER_SECOND);

    REQUIRE(rig.sent.size() >= 10);
    const Sent& last = rig.sent.back();
    REQUIRE(last.meters.peaks.size() == GROUP_COUNT);
    CHECK(Near(last.meters.peaks[0], last.mix_peak));
    CHECK(Near(last.meters.peaks[GROUP_COUNT - 1], last.mix_peak));
    CHECK(last.meters.peaks[1] == 0.0f);
    // 時間は、機械の負荷で変わるので合否にしない。通信が遅れないことを見るための計測として出す。
    MESSAGE("128 groups: longest Update = " << std::chrono::duration<double, std::milli>(rig.longest_update).count()
                                            << " ms");
}
