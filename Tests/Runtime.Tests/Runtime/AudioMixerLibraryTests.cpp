#include <filesystem>
#include <format>
#include <string>

#include <doctest/doctest.h>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Common/TemporaryDirectory.h"
#include "Runtime/AudioMixerLibrary.h"
#include "Scene/Audio/AudioMixerProvider.h"
#include "Scene/AudioTestHelpers.h"

namespace
{
    using SDEngine::AssetRef;
    using SDEngine::AudioMixerLibrary;
    using SDEngine::Asset::AssetGuid;
    using SDEngine::Asset::AssetRegistry;
    using SDEngine::Tests::AudioFixture;
    using SDEngine::Tests::AudioLogCapture;
    using SDEngine::Tests::CENTER_LEVEL;
    using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
    using SDEngine::Tests::Near;
    namespace Scene = SDEngine::Scene;

    constexpr std::string_view MIXER_PATH = "Assets/Audio/Test.mixer";
    constexpr std::string_view MIXER_GUID = "000000000000000000000000000000a1";
    constexpr int64_t CHILD_FILE_ID = 24300010;
    constexpr double HALF = 0.5012;

    // Master の下に、音量が volume のグループ A を 1 つ持つ。bad_value が真なら、読めない値を入れる。
    [[nodiscard]] std::string MakeMixerText(float volume, bool bad_value = false)
    {
        return std::format("%YAML 1.1\n"
                           "%TAG !u! tag:unity3d.com,2011:\n"
                           "--- !u!241 &24100000\n"
                           "AudioMixerController:\n"
                           "  m_Name: Test\n"
                           "  m_MasterGroup: {{fileID: 24300002}}\n"
                           "  m_Snapshots:\n"
                           "  - {{fileID: 24500006}}\n"
                           "  m_StartSnapshot: {{fileID: 24500006}}\n"
                           "--- !u!243 &24300002\n"
                           "AudioMixerGroupController:\n"
                           "  m_Name: Master\n"
                           "  m_Children:\n"
                           "  - {{fileID: 24300010}}\n"
                           "  m_Volume: b0000000000000000000000000000001\n"
                           "--- !u!243 &24300010\n"
                           "AudioMixerGroupController:\n"
                           "  m_Name: A\n"
                           "  m_Children: []\n"
                           "  m_Volume: b0000000000000000000000000000002\n"
                           "  m_Mute: {}\n"
                           "--- !u!245 &24500006\n"
                           "AudioMixerSnapshotController:\n"
                           "  m_Name: Snapshot\n"
                           "  m_FloatValues:\n"
                           "    b0000000000000000000000000000002: {}\n",
                           bad_value ? "loud" : "0", volume);
    }

    [[nodiscard]] AssetRef ChildRef()
    {
        const auto guid = AssetGuid::Parse(MIXER_GUID);
        REQUIRE(guid.has_value());
        return AssetRef{.guid = guid->GetGuid(), .file_id = CHILD_FILE_ID};
    }

    // .mixer を置く一時のプロジェクト。
    struct MixerProject
    {
        [[nodiscard]] std::filesystem::path Full(std::string_view relative) const
        {
            return this->directory.GetPath() / std::filesystem::path(std::u8string(relative.begin(), relative.end()));
        }

        void WriteMixer(const std::string& text) const
        {
            std::filesystem::create_directories(this->Full(MIXER_PATH).parent_path());
            SDEngine::Tests::WriteTextFile(this->Full(MIXER_PATH), text);
        }

        void WriteMeta() const
        {
            SDEngine::Tests::WriteTextFile(this->Full(std::string(MIXER_PATH) + ".meta"),
                                           "fileFormatVersion: 2\nguid: " + std::string(MIXER_GUID) +
                                               "\nNativeFormatImporter:\n  mainObjectFileID: 24100000\n");
        }

        SDEngine::Tests::TemporaryDirectory directory;
        AssetRegistry registry;
    };

    // 偽物の代わりに、本物のライブラリを入口に置いて、Output が ChildRef の音を鳴らす。
    struct LibraryRig
    {
        explicit LibraryRig(const MixerProject& project) : library(project.registry, project.directory.GetPath())
        {
            Scene::SetAudioMixerProvider(&this->library);
            this->fixture.AddListener();
            this->fixture.AddSource(
                Scene::AudioSource{.audio_clip = DEFAULT_AUDIO_CLIP, .output = ChildRef(), .loop = true});
        }

        [[nodiscard]] double RunAndMeasure(uint32_t frame_count)
        {
            this->fixture.Run(frame_count);
            return static_cast<double>(this->fixture.LastPair().left) / static_cast<double>(CENTER_LEVEL);
        }

        AudioFixture fixture;
        AudioMixerLibrary library;
    };
}

TEST_CASE("audio mixer library: reloads and keeps the last good asset")
{
    MixerProject project;
    project.WriteMixer(MakeMixerText(-6.0f));
    project.WriteMeta();
    project.registry.Scan(project.directory.GetPath());
    AudioMixerLibrary library(project.registry, project.directory.GetPath());
    const AssetGuid guid = *AssetGuid::Parse(MIXER_GUID);
    const std::array<AssetGuid, 1> changed = {guid};
    AudioLogCapture log;

    const auto first = library.FindAudioMixer(ChildRef());
    REQUIRE(first != nullptr);
    REQUIRE(first->groups.size() == 2);
    CHECK(first->snapshots[0].volumes[1] == -6.0f);
    CHECK(library.FindAudioMixer(ChildRef()) == first);

    project.WriteMixer(MakeMixerText(-20.0f));
    library.Update(changed);
    const auto second = library.FindAudioMixer(ChildRef());
    REQUIRE(second != nullptr);
    CHECK(second != first);
    CHECK(second->snapshots[0].volumes[1] == -20.0f);

    project.WriteMixer(MakeMixerText(-20.0f, true));
    library.Update(changed);
    CHECK(library.FindAudioMixer(ChildRef()) == second);
    CHECK(library.FindAudioMixer(ChildRef()) == second);
    CHECK(log.errors.size() == 1);

    project.WriteMixer(MakeMixerText(-3.0f));
    library.Update(changed);
    const auto third = library.FindAudioMixer(ChildRef());
    REQUIRE(third != nullptr);
    CHECK(third->snapshots[0].volumes[1] == -3.0f);
    CHECK(log.errors.size() == 1);
}

TEST_CASE("audio mixer library: a missing guid warns once in total")
{
    AudioLogCapture log;
    MixerProject project;
    LibraryRig rig(project);
    CHECK(Near(rig.RunAndMeasure(60), 1.0));
    CHECK(log.warnings.size() == 1);
    CHECK(log.errors.empty());
}

TEST_CASE("audio mixer library: a broken file reports an error and a warning")
{
    AudioLogCapture log;
    MixerProject project;
    project.WriteMixer(MakeMixerText(-6.0f, true));
    project.WriteMeta();
    project.registry.Scan(project.directory.GetPath());
    LibraryRig rig(project);
    CHECK(Near(rig.RunAndMeasure(60), 1.0));
    REQUIRE(log.errors.size() == 1);
    // 読めなかった値のあるドキュメントは、16 行目から。
    CHECK(log.errors[0].contains("16 行目"));
    CHECK(log.warnings.size() == 1);
}

TEST_CASE("audio mixer library: a real file reaches the voice")
{
    AudioLogCapture log;
    MixerProject project;
    project.WriteMixer(MakeMixerText(-6.0f));
    project.WriteMeta();
    project.registry.Scan(project.directory.GetPath());
    LibraryRig rig(project);
    CHECK(Near(rig.RunAndMeasure(10), HALF));
    CHECK(log.warnings.empty());
    CHECK(log.errors.empty());
}

TEST_CASE("audio mixer library: a removed guid stops the group")
{
    AudioLogCapture log;
    MixerProject project;
    project.WriteMixer(MakeMixerText(-6.0f));
    project.WriteMeta();
    project.registry.Scan(project.directory.GetPath());
    LibraryRig rig(project);
    CHECK(Near(rig.RunAndMeasure(10), HALF));

    REQUIRE(std::filesystem::remove(project.Full(std::string(MIXER_PATH) + ".meta")));
    project.registry.Rescan();
    CHECK(Near(rig.RunAndMeasure(10), 1.0));

    project.WriteMixer(MakeMixerText(-20.0f));
    project.WriteMeta();
    project.registry.Rescan();
    CHECK(Near(rig.RunAndMeasure(10), 0.1));
    CHECK(log.warnings.size() == 1);
    CHECK(log.errors.empty());
}

TEST_CASE("audio mixer library: the destructor removes itself from the entry")
{
    const AssetRegistry registry;
    {
        const auto library = std::make_unique<AudioMixerLibrary>(registry, std::filesystem::path{});
        Scene::SetAudioMixerProvider(library.get());
    }
    CHECK(Scene::GetAudioMixerProvider() == nullptr);

    AudioMixerLibrary kept(registry, std::filesystem::path{});
    {
        const auto replaced = std::make_unique<AudioMixerLibrary>(registry, std::filesystem::path{});
        Scene::SetAudioMixerProvider(replaced.get());
        Scene::SetAudioMixerProvider(&kept);
    }
    CHECK(Scene::GetAudioMixerProvider() == &kept);
    Scene::SetAudioMixerProvider(nullptr);
}
