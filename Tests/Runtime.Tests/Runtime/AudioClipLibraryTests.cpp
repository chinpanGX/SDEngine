#include <filesystem>
#include <format>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Audio/AudioFileTestSupport.h"
#include "Common/AllocationCounter.h"
#include "Common/TemporaryDirectory.h"
#include "Core/Assert.h"
#include "Runtime/AudioClipLibrary.h"
#include "Scene/Audio/AudioClipProvider.h"

namespace
{
    using namespace SDEngine::Tests::Audio;
    using SDEngine::AssetRef;
    using SDEngine::AudioClipLibrary;
    using SDEngine::Asset::AssetGuid;
    using SDEngine::Asset::AssetRegistry;
    using SDEngine::Audio::DescribeAudioClipError;
    using SDEngine::Scene::AudioClipLookup;
    using SDEngine::Scene::AudioClipState;

    // 読み直しの上限（120 回）まで待つ長さ。1 回の読み直しに 2 回進めるのが要り、
    // Windows の 1 ms の待ちは 16 ms ほどに延びうる。
    constexpr std::chrono::seconds RETRY_WAIT_LIMIT{30};

    [[nodiscard]] std::string MakeGuidText(uint32_t index)
    {
        return std::format("{:032x}", index + 1);
    }

    [[nodiscard]] AssetGuid ToGuid(std::string_view text)
    {
        const auto guid = AssetGuid::Parse(text);
        REQUIRE(guid.has_value());
        return *guid;
    }

    [[nodiscard]] AssetRef ToReference(std::string_view text)
    {
        return AssetRef{.guid = ToGuid(text).GetGuid(), .file_id = 0};
    }

    [[nodiscard]] std::vector<std::byte> ToBytes(std::string_view text)
    {
        std::vector<std::byte> bytes(text.size());
        std::ranges::transform(text, bytes.begin(), [](char value) { return static_cast<std::byte>(value); });
        return bytes;
    }

    [[nodiscard]] std::vector<std::byte> TakeHead(const std::vector<std::byte>& bytes, size_t percent)
    {
        return std::vector<std::byte>(bytes.begin(),
                                      bytes.begin() + static_cast<std::ptrdiff_t>(bytes.size() * percent / 100));
    }

    // 音を置く一時のプロジェクト。
    struct AudioProject
    {
        [[nodiscard]] std::filesystem::path Full(std::string_view relative) const
        {
            return this->directory.GetPath() / std::filesystem::path(std::u8string(relative.begin(), relative.end()));
        }

        void WriteFile(std::string_view relative, std::span<const std::byte> bytes) const
        {
            const std::filesystem::path file = this->Full(relative);
            std::filesystem::create_directories(file.parent_path());
            std::ofstream stream(file, std::ios::binary | std::ios::trunc);
            stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            REQUIRE(stream.good());
        }

        void WriteAsset(std::string_view relative, std::span<const std::byte> bytes, std::string_view guid,
                        std::string_view importer = "AudioImporter:\n  userData: \"\"\n") const
        {
            this->WriteFile(relative, bytes);
            SDEngine::Tests::WriteTextFile(this->Full(std::string(relative) + ".meta"),
                                           "fileFormatVersion: 2\nguid: " + std::string(guid) + "\n" +
                                               std::string(importer));
        }

        void Scan()
        {
            this->registry.Scan(this->directory.GetPath());
        }

        SDEngine::Tests::TemporaryDirectory directory;
        AssetRegistry registry;
    };

    void Step(StreamRig& rig, AudioClipLibrary& library)
    {
        rig.RunFrame();
        library.Update({});
    }

    // Loading でなくなるまで進める。
    [[nodiscard]] AudioClipLookup WaitForLoaded(StreamRig& rig, AudioClipLibrary& library, const AssetRef& reference)
    {
        const auto limit = std::chrono::steady_clock::now() + WAIT_LIMIT;
        AudioClipLookup lookup = library.Find(reference);
        while (lookup.state == AudioClipState::Loading && std::chrono::steady_clock::now() < limit)
        {
            Step(rig, library);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            lookup = library.Find(reference);
        }
        return lookup;
    }

    [[nodiscard]] size_t CountContaining(const std::vector<std::string>& messages, std::string_view text)
    {
        return static_cast<size_t>(std::ranges::count_if(
            messages, [text](const std::string& message) { return message.find(text) != std::string::npos; }));
    }

    struct BrokenFile
    {
        std::string path;
        std::vector<std::byte> bytes;
        AudioClipError error;
    };

    TEST_CASE("audio clip library: broken files report one error")
    {
        std::vector<BrokenFile> files;
        files.push_back({"Assets/Audio/empty.wav", {}, AudioClipError::Empty});
        const char* const extensions[] = {"wav", "ogg", "mp3", "flac"};
        for (size_t index = 0; index < 4; ++index)
        {
            const std::vector<std::byte> bytes = ReadAudioSample(MONO_SAMPLES[index].name);
            files.push_back({std::format("Assets/Audio/head50.{}", extensions[index]), TakeHead(bytes, 50),
                             AudioClipError::Truncated});
            files.push_back({std::format("Assets/Audio/head90.{}", extensions[index]), TakeHead(bytes, 90),
                             AudioClipError::Truncated});
        }
        files.push_back(
            {"Assets/Audio/mp3_inside.ogg", ReadAudioSample("sine440_mono.mp3"), AudioClipError::InvalidFormat});
        files.push_back(
            {"Assets/Audio/wav_inside.mp3", ReadAudioSample("sine440_mono.wav"), AudioClipError::InvalidFormat});
        files.push_back({"Assets/Audio/text.flac", ToBytes("This is a text file.\n"), AudioClipError::InvalidFormat});
        files.push_back({"Assets/Audio/three_channels.wav",
                         MakeWavBytes(std::vector<float>(SAMPLE_RATE * 3, 0.25f), 3, SAMPLE_RATE),
                         AudioClipError::TooManyChannels});
        std::vector<std::byte> changed = ReadAudioSample("sine440_mono.ogg");
        changed[changed.size() / 2] ^= std::byte{0xFF};
        files.push_back({"Assets/Audio/changed_byte.ogg", std::move(changed), AudioClipError::Truncated});
        // コメントの数と長さを細工した .ogg と、2 つをつないだ .ogg。ページの検査は通り、波形に直す所で断られる。
        const std::vector<std::byte> mono_ogg = ReadAudioSample("sine440_mono.ogg");
        std::vector<std::byte> comment_count = MakeCommentPacketHead();
        AppendUint32(comment_count, 4);
        AppendFill(comment_count, 4);
        AppendUint32(comment_count, 0x20000001u);
        AppendUint32(comment_count, 0xFFFFFFFFu);
        comment_count.push_back(VORBIS_FRAMING);
        files.push_back({"Assets/Audio/comment_count.ogg", ReplaceCommentPacket(mono_ogg, comment_count),
                         AudioClipError::InvalidFormat});
        std::vector<std::byte> comment_length = MakeCommentPacketHead();
        AppendUint32(comment_length, 4);
        AppendFill(comment_length, 4);
        AppendUint32(comment_length, 2);
        AppendUint32(comment_length, 5);
        AppendFill(comment_length, 5);
        AppendUint32(comment_length, 64);
        AppendFill(comment_length, 4);
        comment_length.push_back(VORBIS_FRAMING);
        files.push_back({"Assets/Audio/comment_length.ogg", ReplaceCommentPacket(mono_ogg, comment_length),
                         AudioClipError::InvalidFormat});
        files.push_back({"Assets/Audio/chained.ogg", MakeChainedOgg(ReadAudioSample("sine440_stereo.ogg"), mono_ogg),
                         AudioClipError::InvalidFormat});

        AudioProject project;
        for (uint32_t index = 0; index < files.size(); ++index)
        {
            project.WriteAsset(files[index].path, files[index].bytes, MakeGuidText(index));
        }
        project.Scan();

        StreamRig rig;
        AudioLogCapture log;
        AudioClipLibrary library(project.registry, project.directory.GetPath());
        for (uint32_t index = 0; index < files.size(); ++index)
        {
            CAPTURE(files[index].path);
            const AssetRef reference = ToReference(MakeGuidText(index));
            CHECK(WaitForLoaded(rig, library, reference).state == AudioClipState::Failed);
            for (uint32_t attempt = 0; attempt < 10; ++attempt)
            {
                Step(rig, library);
                const AudioClipLookup lookup = library.Find(reference);
                CHECK(lookup.state == AudioClipState::Failed);
                CHECK(lookup.clip == nullptr);
            }
            CHECK(CountContaining(log.errors, files[index].path) == 1);
            const auto message = std::ranges::find_if(
                log.errors, [&](const std::string& text) { return text.find(files[index].path) != std::string::npos; });
            REQUIRE(message != log.errors.end());
            CHECK(message->find(DescribeAudioClipError(files[index].error)) != std::string::npos);
        }
        CHECK(log.errors.size() == files.size());
        CHECK(log.warnings.empty());
    }

    TEST_CASE("audio clip library: loading runs on a worker")
    {
        AudioProject project;
        const std::string guid = MakeGuidText(0);
        project.WriteAsset("Assets/Audio/beep.wav", ReadAudioSample("sine440_mono.wav"), guid);
        project.Scan();

        StreamRig rig;
        AudioClipLibrary library(project.registry, project.directory.GetPath());
        const AssetRef reference = ToReference(guid);

        // 進めるまでは、読み終えていても Loading のまま。結果を受け取るのは Update だけ。
        CHECK(library.Find(reference).state == AudioClipState::Loading);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK(library.Find(reference).state == AudioClipState::Loading);

        const AudioClipLookup first = WaitForLoaded(rig, library, reference);
        REQUIRE(first.state == AudioClipState::Ready);
        REQUIRE(first.clip != nullptr);
        CHECK(first.clip->GetFrameCount() == SAMPLE_RATE);

        const uint64_t allocations_before = SDEngine::Tests::GetThreadAllocationCount();
        const AudioClipLookup second = library.Find(reference);
        const AudioClipLookup third = library.Find(reference);
        const uint64_t allocation_count = SDEngine::Tests::GetThreadAllocationCount() - allocations_before;
        CHECK(second.state == AudioClipState::Ready);
        CHECK(second.clip == first.clip);
        CHECK(third.clip == first.clip);
        if constexpr (SDEngine::IS_DEBUG)
        {
            MESSAGE("allocations in two lookups: ", allocation_count);
        }
        else
        {
            CHECK(allocation_count == 0);
        }
    }

    TEST_CASE("audio clip library: a changed file is read again")
    {
        constexpr std::string_view PATH = "Assets/Audio/tone.wav";
        const std::vector<std::byte> loud = MakeWavBytes(std::vector<float>(SAMPLE_RATE, 0.5f), 1, SAMPLE_RATE);
        const std::vector<std::byte> quiet = MakeWavBytes(std::vector<float>(SAMPLE_RATE, 0.25f), 1, SAMPLE_RATE);

        AudioProject project;
        const std::string guid = MakeGuidText(0);
        const std::string broken_guid = MakeGuidText(1);
        project.WriteAsset(PATH, loud, guid);
        project.WriteAsset("Assets/Audio/broken.wav", TakeHead(loud, 50), broken_guid);
        project.Scan();

        StreamRig rig;
        AudioLogCapture log;
        AudioClipLibrary library(project.registry, project.directory.GetPath());
        const AssetRef reference = ToReference(guid);
        const AudioClipLookup original = WaitForLoaded(rig, library, reference);
        REQUIRE(original.state == AudioClipState::Ready);
        CHECK(original.clip->GetSamples()[0] == doctest::Approx(0.5f).epsilon(0.001));

        // 読める中身に変える。読み直しのあいだも、前の音を返す。
        project.WriteFile(PATH, quiet);
        const AssetGuid changed[] = {ToGuid(guid)};
        rig.RunFrame();
        library.Update(changed);
        bool was_always_ready = true;
        const auto limit = std::chrono::steady_clock::now() + WAIT_LIMIT;
        AudioClipLookup lookup = library.Find(reference);
        while (std::chrono::steady_clock::now() < limit)
        {
            was_always_ready = was_always_ready && lookup.state == AudioClipState::Ready && lookup.clip != nullptr;
            if (!was_always_ready || lookup.clip != original.clip)
            {
                break;
            }
            Step(rig, library);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            lookup = library.Find(reference);
        }
        CHECK(was_always_ready);
        REQUIRE(lookup.clip != nullptr);
        CHECK(lookup.clip->GetSamples()[0] == doctest::Approx(0.25f).epsilon(0.001));
        // 前の音を持っている声は、前の音を使い続けられる。
        CHECK(original.clip->GetSamples()[0] == doctest::Approx(0.5f).epsilon(0.001));

        // 途中で切れた中身に変える。上限まで読み直してから、警告を 1 回出す。
        project.WriteFile(PATH, TakeHead(quiet, 50));
        rig.RunFrame();
        library.Update(changed);
        const auto retry_limit = std::chrono::steady_clock::now() + RETRY_WAIT_LIMIT;
        uint32_t step_count = 0;
        while (log.warnings.empty() && std::chrono::steady_clock::now() < retry_limit)
        {
            Step(rig, library);
            ++step_count;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(log.warnings.size() == 1);
        // 120 回の読み直しは、1 回ごとに「始める」と「受け取る」の 2 回の Update が要る。
        CHECK(step_count >= 240);
        for (uint32_t index = 0; index < 200; ++index)
        {
            Step(rig, library);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const AudioClipLookup kept = library.Find(reference);
        CHECK(kept.state == AudioClipState::Ready);
        REQUIRE(kept.clip != nullptr);
        CHECK(kept.clip->GetSamples()[0] == doctest::Approx(0.25f).epsilon(0.001));
        CHECK(log.warnings.size() == 1);
        CHECK(CountContaining(log.warnings, PATH) == 1);
        CHECK(log.errors.empty());

        // 失敗を覚えていた音は、直したファイルを、次の Find から読む。
        const AssetRef broken_reference = ToReference(broken_guid);
        CHECK(WaitForLoaded(rig, library, broken_reference).state == AudioClipState::Failed);
        CHECK(log.errors.size() == 1);
        project.WriteFile("Assets/Audio/broken.wav", loud);
        const AssetGuid repaired[] = {ToGuid(broken_guid)};
        rig.RunFrame();
        library.Update(repaired);
        CHECK(WaitForLoaded(rig, library, broken_reference).state == AudioClipState::Ready);
        CHECK(log.errors.size() == 1);
    }

    TEST_CASE("audio clip library: missing references fail")
    {
        AudioProject project;
        const std::string png_guid = MakeGuidText(0);
        const std::string removed_guid = MakeGuidText(1);
        const std::string unknown_guid = MakeGuidText(2);
        project.WriteAsset("Assets/Textures/Brick.png", ToBytes("not an image"), png_guid,
                           "TextureImporter:\n  sRGBTexture: 1\n");
        project.WriteAsset("Assets/Audio/removed.wav", ReadAudioSample("sine440_mono.wav"), removed_guid);
        project.Scan();
        REQUIRE(std::filesystem::remove(project.Full("Assets/Audio/removed.wav")));

        StreamRig rig;
        AudioLogCapture log;
        AudioClipLibrary library(project.registry, project.directory.GetPath());
        const auto check_failed = [&library](const AssetRef& reference) {
            for (uint32_t attempt = 0; attempt < 2; ++attempt)
            {
                const AudioClipLookup lookup = library.Find(reference);
                CHECK(lookup.state == AudioClipState::Failed);
                CHECK(lookup.clip == nullptr);
            }
        };

        check_failed(AssetRef{});
        CHECK(log.warnings.empty());

        check_failed(ToReference(unknown_guid));
        CHECK(log.warnings.size() == 1);

        AssetRef sub_asset = ToReference(removed_guid);
        sub_asset.file_id = 1;
        check_failed(sub_asset);
        CHECK(log.warnings.size() == 2);

        check_failed(ToReference(png_guid));
        CHECK(log.warnings.size() == 3);
        CHECK(CountContaining(log.warnings, "Assets/Textures/Brick.png") == 1);
        CHECK(log.errors.empty());

        const AssetRef removed = ToReference(removed_guid);
        CHECK(WaitForLoaded(rig, library, removed).state == AudioClipState::Failed);
        check_failed(removed);
        CHECK(log.warnings.size() == 3);
        REQUIRE(log.errors.size() == 1);
        CHECK(log.errors[0].find("Assets/Audio/removed.wav") != std::string::npos);
        CHECK(log.errors[0].find(DescribeAudioClipError(AudioClipError::Unreadable)) != std::string::npos);
    }

    TEST_CASE("audio stream: the file can be replaced while playing")
    {
        std::vector<float> samples(SAMPLE_RATE * 12);
        for (uint32_t i = 0; i < samples.size(); ++i)
        {
            samples[i] = FromPcm16(ToPcm16(SineValue(440.0, 1.0, i) * SineValue(0.1, 1.0, i) * 0.5f));
        }
        AudioProject project;
        const std::string guid = MakeGuidText(0);
        project.WriteAsset("Assets/Audio/long.wav", MakeWavBytes(samples, 1, SAMPLE_RATE), guid);
        project.Scan();

        StreamRig rig;
        AudioLogCapture log;
        AudioClipLibrary library(project.registry, project.directory.GetPath());
        const AudioClipLookup lookup = WaitForLoaded(rig, library, ToReference(guid));
        REQUIRE(lookup.state == AudioClipState::Ready);
        REQUIRE(lookup.clip->IsStreaming());

        AudioEngine stream_engine{AudioEngineDesc{}};
        AudioEngine decoded_engine{AudioEngineDesc{}};
        const VoiceId stream_voice = Play(stream_engine, lookup.clip);
        const VoiceId decoded_voice = Play(decoded_engine, AudioClipData::CreateFromSamples(samples, 1, SAMPLE_RATE));

        float max_difference = 0.0f;
        bool has_removed = false;
        bool has_finished = false;
        std::vector<float> stream_output(CHUNK_FRAMES * 2);
        std::vector<float> decoded_output(CHUNK_FRAMES * 2);
        for (uint32_t frame = 0; frame < SAMPLE_RATE * 13; frame += CHUNK_FRAMES)
        {
            if (frame == SAMPLE_RATE)
            {
                // 開いたままのファイルは消せない。
                has_removed = std::filesystem::remove(project.Full("Assets/Audio/long.wav"));
            }
            Step(rig, library);
            stream_engine.Update(0.0);
            decoded_engine.Update(0.0);
            REQUIRE(rig.WaitForRefill(stream_engine, stream_voice));
            const bool is_stream_finished = stream_engine.GetVoiceStatus(stream_voice).is_finished;
            REQUIRE(is_stream_finished == decoded_engine.GetVoiceStatus(decoded_voice).is_finished);
            if (is_stream_finished)
            {
                has_finished = true;
                break;
            }
            stream_engine.Render(stream_output);
            decoded_engine.Render(decoded_output);
            max_difference = std::max(max_difference, MaxDifference(stream_output, decoded_output));
        }

        CHECK(has_removed);
        CHECK(has_finished);
        CHECK(max_difference <= 0.001f);
        CHECK(log.errors.empty());
    }

    TEST_CASE("audio clip library: failures carry a reason")
    {
        StreamRig rig;
        AudioProject project;
        const std::vector<std::byte> wav = ReadAudioSample("sine440_mono.wav");
        project.WriteAsset("Assets/Audio/good.wav", wav, MakeGuidText(0));
        project.WriteAsset("Assets/Audio/half.wav", TakeHead(wav, 50), MakeGuidText(1));
        project.WriteAsset("Assets/Audio/image.png", ToBytes("png"), MakeGuidText(2));
        project.Scan();
        AudioClipLibrary library(project.registry, project.directory.GetPath());

        const auto check_failure = [&](const AssetRef& reference, std::string_view expected) {
            for (uint32_t attempt = 0; attempt < 2; ++attempt)
            {
                CAPTURE(attempt);
                const AudioClipLookup lookup = WaitForLoaded(rig, library, reference);
                CHECK(lookup.state == AudioClipState::Failed);
                CHECK(lookup.error == expected);
            }
        };
        check_failure(ToReference(MakeGuidText(9)), "音が見つからない");
        check_failure(AssetRef{.guid = ToGuid(MakeGuidText(0)).GetGuid(), .file_id = 1}, "音が見つからない");
        check_failure(ToReference(MakeGuidText(2)), "音のファイルでない");
        check_failure(ToReference(MakeGuidText(1)), "ファイルが途中で切れているか、壊れている");

        const AudioClipLookup good = WaitForLoaded(rig, library, ToReference(MakeGuidText(0)));
        CHECK(good.state == AudioClipState::Ready);
        CHECK(good.error.empty());
    }
}
