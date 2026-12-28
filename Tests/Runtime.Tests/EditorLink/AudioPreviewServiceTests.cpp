#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Audio/AudioFileTestSupport.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "EditorLink/AudioPreviewService.h"
#include "EditorLink/Protocol/Messages.h"
#include "Runtime/AudioClipLibrary.h"
#include "Scene/AudioTestHelpers.h"

using SDEngine::AssetRef;
using SDEngine::Asset::AssetGuid;
using SDEngine::EditorLink::AudioPreviewEnded;
using SDEngine::EditorLink::AudioPreviewService;
using SDEngine::EditorLink::Envelope;
using SDEngine::EditorLink::MakeEnvelope;
using SDEngine::EditorLink::MessageKind;
using SDEngine::EditorLink::PlayAudioPreview;
using SDEngine::EditorLink::QueryAudioClip;
using SDEngine::EditorLink::QueryAudioClipResult;
using SDEngine::EditorLink::ReadMessage;
using SDEngine::EditorLink::SetAudioMute;
using SDEngine::EditorLink::StopAudioPreview;
using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
using SDEngine::Tests::TestGuid;
using SDEngine::Tests::Audio::IsAllZero;
using SDEngine::Tests::Audio::MakeConstantClip;
using SDEngine::Tests::Audio::MakeWavBytes;
using SDEngine::Tests::Audio::ReadAudioSample;
using SDEngine::Tests::Audio::SAMPLE_RATE;
namespace Scene = SDEngine::Scene;

namespace
{
    constexpr Scene::FrameAdvance EDITING{.run_play_only = false, .is_step = false};
    const AssetRef LATE_CLIP{TestGuid(4910), 0};
    const AssetRef MISSING_CLIP{TestGuid(4911), 0};

    [[nodiscard]] std::string GuidText(const AssetRef& reference)
    {
        return AssetGuid(reference.guid).ToString();
    }

    // 停止中のシーンで、受け口を本番と同じ順（メッセージ、システム、Update）に動かす。
    struct PreviewRig
    {
        void Handle(const Envelope& envelope)
        {
            REQUIRE(this->service.HandleMessage(envelope));
        }

        void Query(const std::string& guid, int64_t corr)
        {
            Envelope query = MakeEnvelope(QueryAudioClip{.guid = guid});
            query.corr = corr;
            this->Handle(query);
        }

        void Play(const std::string& guid, int32_t preview_id)
        {
            this->Handle(MakeEnvelope(PlayAudioPreview{.guid = guid, .preview_id = preview_id}));
        }

        // frame_count フレーム進める。どのフレームの波形も 0 だったら true。
        bool Advance(uint32_t frame_count)
        {
            bool is_silent = true;
            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                this->fixture.Run(1, EDITING);
                this->service.Update();
                is_silent = is_silent && IsAllZero(this->fixture.runner->GetAudioOutput().GetLastMix());
            }
            return is_silent;
        }

        [[nodiscard]] std::vector<AudioPreviewEnded> Ended() const
        {
            std::vector<AudioPreviewEnded> ended;
            for (const Envelope& envelope : this->sent)
            {
                if (envelope.type == AudioPreviewEnded::TYPE_NAME)
                {
                    CHECK(envelope.kind == MessageKind::Event);
                    ended.push_back(*ReadMessage<AudioPreviewEnded>(envelope));
                }
            }
            return ended;
        }

        [[nodiscard]] std::vector<Envelope> Results() const
        {
            std::vector<Envelope> results;
            for (const Envelope& envelope : this->sent)
            {
                if (envelope.type == QueryAudioClipResult::TYPE_NAME)
                {
                    results.push_back(envelope);
                }
            }
            return results;
        }

        AudioFixture fixture;
        std::vector<Envelope> sent;
        AudioPreviewService service{[this](const Envelope& envelope) { this->sent.push_back(envelope); },
                                    this->fixture.runner->GetAudioOutput()};
    };

    void WriteAsset(const std::filesystem::path& root, const std::string& name, std::span<const std::byte> bytes,
                    const std::string& guid)
    {
        std::filesystem::create_directories(root / "Assets");
        std::ofstream stream(root / "Assets" / name, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(stream.good());
        SDEngine::Tests::WriteTextFile(root / "Assets" / (name + ".meta"),
                                       "fileFormatVersion: 2\nguid: " + guid + "\nAudioImporter:\n  userData: \"\"\n");
    }
}

TEST_CASE("audio preview service: results match the shared samples")
{
    constexpr uint32_t LONG_FRAMES = SAMPLE_RATE * 12;
    std::vector<float> long_samples(LONG_FRAMES);
    for (uint32_t frame = 0; frame < LONG_FRAMES; ++frame)
    {
        long_samples[frame] = static_cast<float>(0.9 * (static_cast<double>(frame) / LONG_FRAMES) *
                                                 std::sin(2.0 * std::numbers::pi * 440.0 * frame / SAMPLE_RATE));
    }
    const std::vector<std::byte> wav = ReadAudioSample("sine440_mono.wav");
    const std::vector<std::byte> half(wav.begin(), wav.begin() + static_cast<std::ptrdiff_t>(wav.size() / 2));

    SDEngine::Tests::TemporaryDirectory directory;
    const std::filesystem::path root = directory.GetPath();
    const std::vector<std::string> names = {"sine440_mono.wav",  "sine440_mono.ogg", "sine440_mono.mp3",
                                            "sine440_mono.flac", "long_12s.wav",     "broken.wav"};
    for (size_t index = 0; index < names.size(); ++index)
    {
        const std::string guid = std::format("{:032x}", index + 1);
        if (names[index] == "long_12s.wav")
        {
            WriteAsset(root, names[index], MakeWavBytes(long_samples, 1, SAMPLE_RATE), guid);
        }
        else if (names[index] == "broken.wav")
        {
            WriteAsset(root, names[index], half, guid);
        }
        else
        {
            WriteAsset(root, names[index], ReadAudioSample(names[index]), guid);
        }
    }
    SDEngine::Asset::AssetRegistry registry;
    registry.Scan(root);

    // 期待値は Tests/Data/Protocol/make_audio_clip_results.py で、音を作った式から計算した。
    std::ifstream expected_file(SDEngine::Tests::TestDataPath("Protocol/audio_clip_results.json"));
    REQUIRE(expected_file.is_open());
    const nlohmann::json expected = nlohmann::json::parse(expected_file);

    SDEngine::Tests::Audio::StreamRig rig;
    SDEngine::AudioClipLibrary library(registry, root);
    Scene::SetAudioClipProvider(&library);
    Scene::AudioOutput output;
    std::vector<Envelope> sent;
    AudioPreviewService service([&sent](const Envelope& envelope) { sent.push_back(envelope); }, output);
    for (size_t index = 0; index < names.size(); ++index)
    {
        Envelope query = MakeEnvelope(QueryAudioClip{.guid = std::format("{:032x}", index + 1)});
        query.corr = static_cast<int64_t>(index);
        REQUIRE(service.HandleMessage(query));
    }
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (sent.size() < names.size() && std::chrono::steady_clock::now() < limit)
    {
        rig.RunFrame();
        library.Update({});
        service.Update();
        std::this_thread::yield();
    }
    Scene::SetAudioClipProvider(nullptr);

    REQUIRE(sent.size() == names.size());
    for (const Envelope& envelope : sent)
    {
        REQUIRE(envelope.corr.has_value());
        const std::string& name = names[static_cast<size_t>(*envelope.corr)];
        CAPTURE(name);
        CHECK(envelope.kind == MessageKind::Response);
        const auto result = ReadMessage<QueryAudioClipResult>(envelope);
        REQUIRE(result.has_value());
        const nlohmann::json& sample = expected.at(name);
        CHECK(result->found == sample.at("found").get<bool>());
        CHECK(result->error == sample.at("error").get<std::string>());
        CHECK(std::abs(result->length_seconds - sample.at("lengthSeconds").get<float>()) <= 0.05f);
        CHECK(result->frequency == sample.at("frequency").get<int32_t>());
        CHECK(result->channel_count == sample.at("channelCount").get<int32_t>());
        const std::vector<float> peaks = sample.at("peaks").get<std::vector<float>>();
        REQUIRE(result->peaks.size() == peaks.size());
        for (size_t index = 0; index < peaks.size(); ++index)
        {
            CAPTURE(index);
            CHECK(std::abs(result->peaks[index] - peaks[index]) <= 0.02f);
        }
    }
}

TEST_CASE("audio preview service: loading clips answer later")
{
    PreviewRig rig;
    // Update が 5 回 Loading を見て、6 回目に Ready を見る。
    rig.fixture.provider.Set(LATE_CLIP, MakeConstantClip(0.25f, SAMPLE_RATE), 6);
    rig.Query(GuidText(LATE_CLIP), 41);
    rig.Play(GuidText(LATE_CLIP), 3);
    bool stops = false;
    SUBCASE("待つ")
    {
    }
    SUBCASE("待つあいだに止める")
    {
        stops = true;
    }
    CHECK(rig.Advance(2));
    if (stops)
    {
        rig.Handle(MakeEnvelope(StopAudioPreview{}));
    }
    CHECK(rig.Advance(3));
    CHECK(rig.sent.empty());
    CHECK(rig.fixture.VoiceCount() == 0);

    static_cast<void>(rig.Advance(1));
    REQUIRE(rig.Results().size() == 1);
    CHECK(rig.Results()[0].corr == 41);
    CHECK(ReadMessage<QueryAudioClipResult>(rig.Results()[0])->found);
    CHECK(rig.fixture.VoiceCount() == (stops ? 0u : 1u));
    CHECK(rig.Advance(5) == stops);
    CHECK(rig.Ended().empty());
    CHECK(rig.Results().size() == 1);
}

TEST_CASE("audio preview service: preview ends once")
{
    PreviewRig rig;
    rig.Play(GuidText(DEFAULT_AUDIO_CLIP), 7);
    CHECK(rig.fixture.VoiceCount() == 1);
    CHECK_FALSE(rig.Advance(70));
    const std::vector<AudioPreviewEnded> ended = rig.Ended();
    REQUIRE(ended.size() == 1);
    CHECK(ended[0].preview_id == 7);
    CHECK(ended[0].error.empty());
    CHECK(rig.fixture.VoiceCount() == 0);
}

TEST_CASE("audio preview service: stop and restart send no end")
{
    PreviewRig rig;
    const std::string guid = GuidText(DEFAULT_AUDIO_CLIP);
    rig.Play(guid, 1);
    static_cast<void>(rig.Advance(5));
    rig.Handle(MakeEnvelope(StopAudioPreview{}));
    CHECK(rig.fixture.VoiceCount() == 0);
    static_cast<void>(rig.Advance(70));
    CHECK(rig.Ended().empty());

    rig.Play(guid, 2);
    rig.Play(guid, 3);
    CHECK(rig.fixture.VoiceCount() == 1);
    static_cast<void>(rig.Advance(70));
    const std::vector<AudioPreviewEnded> ended = rig.Ended();
    REQUIRE(ended.size() == 1);
    CHECK(ended[0].preview_id == 3);
}

TEST_CASE("audio preview service: unknown guid reports the reason")
{
    PreviewRig rig;
    rig.Play(GuidText(MISSING_CLIP), 5);
    const std::vector<AudioPreviewEnded> ended = rig.Ended();
    REQUIRE(ended.size() == 1);
    CHECK(ended[0].preview_id == 5);
    CHECK(ended[0].error == "音が見つからない");
    CHECK(rig.fixture.VoiceCount() == 0);
}

TEST_CASE("audio preview service: other failures report the reason")
{
    PreviewRig rig;
    const std::string guid = GuidText(DEFAULT_AUDIO_CLIP);
    const auto check_both = [&](const std::string& guid_text, std::string_view expected) {
        rig.Query(guid_text, 12);
        rig.Play(guid_text, 8);
        REQUIRE(rig.Results().size() == 1);
        CHECK(rig.Results()[0].corr == 12);
        const auto result = ReadMessage<QueryAudioClipResult>(rig.Results()[0]);
        CHECK_FALSE(result->found);
        CHECK(result->error == expected);
        CHECK(result->peaks.empty());
        REQUIRE(rig.Ended().size() == 1);
        CHECK(rig.Ended()[0].preview_id == 8);
        CHECK(rig.Ended()[0].error == expected);
    };
    SUBCASE("(a) 音を引く入口が無い")
    {
        Scene::SetAudioClipProvider(nullptr);
        check_both(guid, "プロジェクトが無いので、音を引けない");
    }
    SUBCASE("(b) GUID の文字列でない")
    {
        check_both("xyz", "音の GUID を読めない");
    }
    SUBCASE("(c) 声の数の上限")
    {
        const auto engine = rig.fixture.runner->GetAudioOutput().GetOrCreateEngine();
        const auto clip = MakeConstantClip(0.25f, SAMPLE_RATE);
        std::vector<SDEngine::Audio::VoiceId> voices;
        for (uint32_t index = 0; index < SDEngine::Audio::MAX_VOICES; ++index)
        {
            const auto voice = engine->CreateVoice(SDEngine::Audio::VoiceDesc{.clip = clip, .is_paused = true});
            REQUIRE(voice.has_value());
            voices.push_back(*voice);
        }
        rig.Play(guid, 1);
        REQUIRE(rig.Ended().size() == 1);
        CHECK(rig.Ended()[0].preview_id == 1);
        CHECK(rig.Ended()[0].error == "同時に鳴らせる音の数を超えた");

        engine->DestroyVoice(voices.back());
        rig.Play(guid, 2);
        CHECK(rig.Ended().size() == 1);
        CHECK(engine->GetVoiceCount() == SDEngine::Audio::MAX_VOICES);
    }
}

TEST_CASE("audio preview service: mute reaches the output and other messages are left alone")
{
    PreviewRig rig;
    rig.Handle(MakeEnvelope(SetAudioMute{.muted = true}));
    CHECK(rig.fixture.runner->GetAudioOutput().IsMuted());
    rig.Handle(MakeEnvelope(SetAudioMute{.muted = false}));
    CHECK_FALSE(rig.fixture.runner->GetAudioOutput().IsMuted());
    CHECK_FALSE(rig.service.HandleMessage(MakeEnvelope(SDEngine::EditorLink::SetTimeScale{})));
    CHECK(rig.sent.empty());
}
