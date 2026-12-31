#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <typeinfo>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Core/Log.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/VolumeProfileFiles.h"
#include "Scene/PlayController.h"
#include "Scene/SceneHolder.h"
#include "Scene/SceneManagerTestScene.h"

// エディタの再生では、エディタから届いていない Volume Profile を、プロジェクトのファイルから引く。
namespace
{
    using namespace SDEngine::EditorLink;
    using SDEngine::Scene::PlayState;

    constexpr std::string_view GUID_BLOOM = "5d0e1f2a3b4c4d5e8f9a0b1c2d3e4f70";
    constexpr std::string_view GUID_UNKNOWN = "ffffffffffffffffffffffffffffffff";
    constexpr const char* PROFILE_NAME = "player_bloom.volumeprofile";

    [[nodiscard]] std::string ReadBloomYaml()
    {
        std::ifstream file(SDEngine::Tests::TestDataPath(std::string("VolumeProfile/") + PROFILE_NAME),
                           std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    // Bloom の強さ（ファイルでは 1.5）を value にした YAML。
    [[nodiscard]] std::string BloomYamlWithIntensity(std::string_view value)
    {
        std::string yaml = ReadBloomYaml();
        const std::string_view original = "m_Value: 1.5";
        const size_t at = yaml.find(original);
        REQUIRE(at != std::string::npos);
        yaml.replace(at, original.size(), "m_Value: " + std::string(value));
        return yaml;
    }

    // 一時フォルダの Assets/Settings に、Profile を置けるプロジェクト。
    struct ProfileProject
    {
        ProfileProject()
        {
            std::filesystem::create_directories(this->Settings());
        }

        [[nodiscard]] std::filesystem::path Settings() const
        {
            return this->directory.GetPath() / "Assets" / "Settings";
        }

        void WriteBloom() const
        {
            for (const std::string name : {std::string(PROFILE_NAME), std::string(PROFILE_NAME) + ".meta"})
            {
                std::filesystem::copy_file(SDEngine::Tests::TestDataPath("VolumeProfile/" + name),
                                           this->Settings() / name);
            }
        }

        void Scan()
        {
            this->registry.Scan(this->directory.GetPath());
        }

        SDEngine::Tests::TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
    };

    // エディタの実行と同じ組み合わせ。
    struct EditorProfiles
    {
        explicit EditorProfiles(const ProfileProject& project)
            : files(project.registry, project.directory.GetPath(), "テスト: "),
              resolve(SDEngine::MakeEditorProfileResolver(project.registry, receiver, files))
        {
        }

        SDEngine::Scene::SceneHolder holder{std::make_unique<SDEngine::Scene::Scene>()};
        SyncReceiver receiver{holder};
        SDEngine::VolumeProfileFiles files;
        SDEngine::VolumeProfileResolver resolve;
    };

    [[nodiscard]] float BloomIntensity(const SDEngine::RenderPipeline::VolumeProfile* profile)
    {
        REQUIRE(profile != nullptr);
        const auto bloom = profile->Find(SDEngine::RenderPipeline::VolumeComponentRegistry::Get().FindRequired(
            typeid(SDEngine::RenderPipeline::Bloom)));
        REQUIRE(bloom.has_value());
        return static_cast<const SDEngine::RenderPipeline::Bloom&>(bloom->get()).intensity.value;
    }
}

TEST_CASE("volume profile files: a profile that was not sent comes from the file")
{
    ProfileProject project;
    project.WriteBloom();
    project.Scan();
    EditorProfiles profiles(project);

    const auto* first = profiles.resolve(GUID_BLOOM);
    CHECK(BloomIntensity(first) == doctest::Approx(1.5f));
    // 毎フレーム引かれるので、2 回目は読み直さない。
    CHECK(profiles.resolve(GUID_BLOOM) == first);
    CHECK(profiles.resolve(GUID_UNKNOWN) == nullptr);
}

TEST_CASE("volume profile files: the sent profile wins")
{
    ProfileProject project;
    project.WriteBloom();
    project.Scan();
    EditorProfiles profiles(project);

    // digest は、同じ YAML から作った別の Scene で計算する。
    const std::string yaml = SDEngine::Tests::MakeSceneYaml(SDEngine::Tests::SCENE_A_ENTITIES);
    SDEngine::Scene::SceneHolder other_holder{std::make_unique<SDEngine::Scene::Scene>()};
    SyncReceiver other(other_holder);
    REQUIRE(SDEngine::Scene::LoadSceneYaml(other_holder.Get(), yaml, {}, {}).has_value());
    uint32_t count = 0;
    const int64_t digest = other.ComputeDigest(count);
    const int32_t entity_count = static_cast<int32_t>(count);

    for (const Envelope& envelope : {
             MakeEnvelope(SyncBegin{.epoch = 2, .reason = SyncReason::Manual, .entity_count = entity_count}),
             MakeEnvelope(SyncDoc{.epoch = 2,
                                  .guid = std::string(GUID_BLOOM),
                                  .kind = "VolumeProfile",
                                  .yaml = BloomYamlWithIntensity("3")}),
             MakeEnvelope(SyncChunk{.epoch = 2, .index = 0, .yaml = yaml}),
             MakeEnvelope(SyncEnd{.epoch = 2, .entity_count = entity_count, .digest = digest}),
         })
    {
        REQUIRE(profiles.receiver.Receive(envelope));
    }
    profiles.receiver.ApplyFrame(0);
    profiles.receiver.ApplyFrame(1);

    CHECK(BloomIntensity(profiles.resolve(GUID_BLOOM)) == doctest::Approx(3.0f));
}

TEST_CASE("volume profile files: playing again reads the file again")
{
    ProfileProject project;
    project.WriteBloom();
    project.Scan();
    EditorProfiles profiles(project);
    SDEngine::Scene::PlayController controller;
    const auto frame = [&](std::initializer_list<PlayState> states) {
        for (const PlayState state : states)
        {
            controller.SetState(state);
            profiles.files.BeginFrame(controller.BeginFrame());
        }
        return BloomIntensity(profiles.resolve(GUID_BLOOM));
    };

    CHECK(frame({PlayState::Playing}) == doctest::Approx(1.5f));
    std::ofstream(project.Settings() / PROFILE_NAME, std::ios::binary | std::ios::trunc) << BloomYamlWithIntensity("4");

    // 再生のままと、一時停止からの再開では、読み直さない。
    CHECK(frame({PlayState::Playing}) == doctest::Approx(1.5f));
    CHECK(frame({PlayState::Paused, PlayState::Playing}) == doctest::Approx(1.5f));
    // 停止してから再生すると、読み直す。
    CHECK(frame({PlayState::Stopped, PlayState::Playing}) == doctest::Approx(4.0f));

    // 停止のフレームでも、残っているシーンを描くために引かれる。そのあとに保存した変更も、次の再生で読む。
    CHECK(frame({PlayState::Stopped}) == doctest::Approx(4.0f));
    std::ofstream(project.Settings() / PROFILE_NAME, std::ios::binary | std::ios::trunc) << BloomYamlWithIntensity("6");
    CHECK(frame({PlayState::Stopped}) == doctest::Approx(4.0f));
    CHECK(frame({PlayState::Playing}) == doctest::Approx(6.0f));
}

TEST_CASE("volume profile files: a profile added after the scan is found")
{
    ProfileProject project;
    project.Scan();
    EditorProfiles profiles(project);
    project.WriteBloom();

    // 表に無い GUID は、無かったことを覚えない。
    CHECK(profiles.resolve(GUID_BLOOM) == nullptr);
    REQUIRE(project.registry.Rescan());
    CHECK(BloomIntensity(profiles.resolve(GUID_BLOOM)) == doctest::Approx(1.5f));
}

namespace
{
    constexpr std::string_view PROFILE_PATH = "Assets/Settings/player_bloom.volumeprofile";

    [[nodiscard]] SDEngine::RenderPipeline::VolumeProfile ParseBloom(std::string_view intensity)
    {
        auto parsed = SDEngine::RenderPipeline::ParseVolumeProfile(BloomYamlWithIntensity(intensity));
        REQUIRE(parsed.has_value());
        return std::move(*parsed);
    }
}

TEST_CASE("volume profile files: a received profile is not read from the file")
{
    ProfileProject project;
    project.WriteBloom();
    project.Scan();
    SDEngine::VolumeProfileFiles files(project.registry, project.directory.GetPath(), "テスト: ");
    CHECK(files.FindLoaded(PROFILE_PATH) == nullptr);

    files.AddLoaded(PROFILE_PATH, ParseBloom("3"));
    const auto* first = files.Find(PROFILE_PATH);
    CHECK(BloomIntensity(first) == doctest::Approx(3.0f));
    CHECK(files.FindLoaded(PROFILE_PATH) == first);
    CHECK(files.GetFileReadCount() == 0);

    // 覚えた物は上書きしない。前に返したポインタを壊さないため。
    files.AddLoaded(PROFILE_PATH, ParseBloom("5"));
    CHECK(files.Find(PROFILE_PATH) == first);
    CHECK(BloomIntensity(first) == doctest::Approx(3.0f));
    CHECK(files.GetFileReadCount() == 0);

    // 再生し直すと、受け取った物も捨てて、ファイルから読む。
    SDEngine::Scene::PlayController controller;
    for (const PlayState state : {PlayState::Playing, PlayState::Stopped, PlayState::Playing})
    {
        controller.SetState(state);
        files.BeginFrame(controller.BeginFrame());
    }
    CHECK(BloomIntensity(files.Find(PROFILE_PATH)) == doctest::Approx(1.5f));
    CHECK(files.GetFileReadCount() == 1);
}

TEST_CASE("volume profile files: a failed read is not repeated")
{
    ProfileProject project;
    project.WriteBloom();
    project.Scan();
    SDEngine::VolumeProfileFiles files(project.registry, project.directory.GetPath(), "テスト: ");
    uint32_t warnings = 0;
    const SDEngine::LogSinkHandle sink = SDEngine::AddLogSink([&warnings](const SDEngine::LogEntry& entry) {
        if (entry.level == SDEngine::LogLevel::Warning &&
            entry.message.find("Volume Profile を読めない") != std::string::npos)
        {
            ++warnings;
        }
    });

    files.AddLoaded(PROFILE_PATH, std::nullopt);
    CHECK(files.Find(PROFILE_PATH) == nullptr);
    CHECK(files.Find(PROFILE_PATH) == nullptr);
    SDEngine::RemoveLogSink(sink);

    CHECK(warnings == 1);
    CHECK(files.GetFileReadCount() == 0);
}
