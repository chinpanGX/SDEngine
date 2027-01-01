#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AudioMixerFile.h"
#include "Common/TestFiles.h"

namespace
{
    using namespace SDEngine::Asset;

    constexpr int64_t MASTER = 24300002;
    constexpr int64_t GROUP_A = 24300010;
    constexpr int64_t GROUP_A1 = 24300012;
    constexpr int64_t GROUP_A2 = 24300014;
    constexpr int64_t GROUP_B = 24300016;

    // エディタの AudioMixerSerializer のテストが、この見本を「書いた文字列と同じ」と確かめている。
    std::string EditorSample()
    {
        std::string text = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests" / "Data" /
                                                         "AudioMixer" / "editor_sample.mixer");
        REQUIRE_FALSE(text.empty());
        return text;
    }

    std::string Replace(std::string text, std::string_view from, std::string_view to)
    {
        const size_t position = text.find(from);
        REQUIRE(position != std::string::npos);
        return text.replace(position, from.size(), to);
    }

    AudioMixerFile Load(const std::string& yaml)
    {
        auto file = LoadAudioMixer(yaml);
        REQUIRE(file.has_value());
        return std::move(*file);
    }

    std::vector<std::string> Names(const AudioMixerDesc& desc)
    {
        std::vector<std::string> names;
        for (const AudioMixerGroupDesc& group : desc.groups)
        {
            names.push_back(group.name);
        }
        return names;
    }

    // A2 の子の並びを替える。
    std::string WithChildrenOfA2(std::string_view children)
    {
        return Replace(EditorSample(), "  m_GroupID: a0000000000000000000000000000004\n  m_Children: []\n",
                       std::string("  m_GroupID: a0000000000000000000000000000004\n  m_Children:\n") +
                           std::string(children));
    }
}

TEST_SUITE("Asset")
{
    TEST_CASE("audio mixer file: reads the file written by the editor")
    {
        const AudioMixerFile file = Load(EditorSample());

        CHECK(file.warnings.empty());
        const AudioMixerDesc expected{
            .groups =
                {
                    {.file_id = MASTER, .name = "Master", .parent = -1},
                    {.file_id = GROUP_A, .name = "A", .parent = 0, .is_muted = true},
                    {.file_id = GROUP_A1, .name = "A1", .parent = 1, .is_solo = true},
                    {.file_id = GROUP_A2, .name = "A2", .parent = 1},
                    {.file_id = GROUP_B, .name = "B", .parent = 0, .is_bypassed = true},
                },
            .snapshots =
                {
                    {.file_id = 24500006, .name = "Snapshot", .volumes = {0.0f, -6.0f, -80.0f, 0.0f, 20.0f}},
                    {.file_id = 24500020, .name = "Quiet", .volumes = {-20.0f, -12.5f, 0.0f, 3.0f, 0.0f}},
                },
            .start_snapshot = 0,
            .exposed_parameters = {{.name = "MusicVolume", .group = 1}, {.name = "MasterVolume", .group = 0}},
        };
        CHECK(file.desc == expected);
    }

    TEST_CASE("audio mixer file: the start snapshot is an index")
    {
        const AudioMixerFile file =
            Load(Replace(EditorSample(), "m_StartSnapshot: {fileID: 24500006}", "m_StartSnapshot: {fileID: 24500020}"));

        CHECK(file.warnings.empty());
        CHECK(file.desc.start_snapshot == 1);
    }

    TEST_CASE("audio mixer file: two names on one volume are both kept")
    {
        // MusicVolume と MasterVolume の 2 行を、どちらも A の音量を指す名前に替える。
        const AudioMixerFile file =
            Load(Replace(Replace(EditorSample(), "    name: MusicVolume\n", "    name: BgmVolume\n"),
                         "  - guid: b0000000000000000000000000000001\n    name: MasterVolume\n",
                         "  - guid: b0000000000000000000000000000002\n    name: BgmVolume2\n"));

        CHECK(file.warnings.empty());
        const std::vector<AudioMixerExposedParameterDesc> expected{{.name = "BgmVolume", .group = 1},
                                                                   {.name = "BgmVolume2", .group = 1}};
        CHECK(file.desc.exposed_parameters == expected);
    }

    TEST_CASE("audio mixer file: broken trees")
    {
        SUBCASE("the shape of the yaml is wrong")
        {
            const auto file = LoadAudioMixer(Replace(EditorSample(), "  m_Children: []\n", "  m_Children: 3\n"));
            REQUIRE_FALSE(file.has_value());
            // 子の無い初めのグループ（A1）の、ドキュメントの区切りの行。
            CHECK(file.error().line == 69);
        }
        SUBCASE("a value is not a number")
        {
            CHECK_FALSE(LoadAudioMixer(Replace(EditorSample(), "b0000000000000000000000000000002: -6",
                                               "b0000000000000000000000000000002: loud"))
                            .has_value());
            CHECK_FALSE(LoadAudioMixer(Replace(EditorSample(), "m_Mute: 1", "m_Mute: yes")).has_value());
        }
        SUBCASE("no controller")
        {
            CHECK_FALSE(
                LoadAudioMixer(Replace(EditorSample(), "--- !u!241 &24100000", "--- !u!999 &24100000")).has_value());
        }
        SUBCASE("no master group")
        {
            CHECK_FALSE(LoadAudioMixer(Replace(EditorSample(), "m_MasterGroup: {fileID: 24300002}",
                                               "m_MasterGroup: {fileID: 24300999}"))
                            .has_value());
        }
        SUBCASE("no snapshot")
        {
            CHECK_FALSE(LoadAudioMixer(Replace(EditorSample(),
                                               "  m_Snapshots:\n  - {fileID: 24500006}\n  - {fileID: 24500020}\n",
                                               "  m_Snapshots: []\n"))
                            .has_value());
        }
        SUBCASE("a missing child is dropped")
        {
            const AudioMixerFile file = Load(WithChildrenOfA2("  - {fileID: 24300999}\n"));
            CHECK(Names(file.desc) == std::vector<std::string>{"Master", "A", "A1", "A2", "B"});
            CHECK(file.warnings.size() == 1);
        }
        SUBCASE("a child with two parents stays under the first one")
        {
            const AudioMixerFile file = Load(WithChildrenOfA2("  - {fileID: 24300012}\n"));
            CHECK(Names(file.desc) == std::vector<std::string>{"Master", "A", "A1", "A2", "B"});
            CHECK(file.desc.groups[2].parent == 1);
            CHECK(file.warnings.size() == 1);
        }
        SUBCASE("a loop ends")
        {
            const AudioMixerFile file = Load(WithChildrenOfA2("  - {fileID: 24300002}\n  - {fileID: 24300010}\n"));
            CHECK(Names(file.desc) == std::vector<std::string>{"Master", "A", "A1", "A2", "B"});
            CHECK(file.warnings.size() == 2);
        }
        SUBCASE("a group that nothing points to is not used")
        {
            const AudioMixerFile file = Load(Replace(EditorSample(), "  - {fileID: 24300010}\n  - {fileID: 24300016}\n",
                                                     "  - {fileID: 24300010}\n"));
            CHECK(Names(file.desc) == std::vector<std::string>{"Master", "A", "A1", "A2"});
            CHECK(file.desc.snapshots[0].volumes == std::vector<float>{0.0f, -6.0f, -80.0f, 0.0f});
            CHECK(file.warnings.empty());
        }
        SUBCASE("a missing start snapshot falls back to the first one")
        {
            const AudioMixerFile file = Load(
                Replace(EditorSample(), "m_StartSnapshot: {fileID: 24500006}", "m_StartSnapshot: {fileID: 24500999}"));
            CHECK(file.desc.start_snapshot == 0);
            CHECK(file.warnings.size() == 1);
        }
        SUBCASE("an exposed parameter that is not a volume is not used")
        {
            const AudioMixerFile file = Load(Replace(EditorSample(), "  - guid: b0000000000000000000000000000002\n",
                                                     "  - guid: c0000000000000000000000000000002\n"));
            REQUIRE(file.desc.exposed_parameters.size() == 1);
            CHECK(file.desc.exposed_parameters[0].name == "MasterVolume");
            CHECK(file.warnings.empty());
        }
        SUBCASE("the first of two exposed parameters with one name wins")
        {
            const AudioMixerFile file = Load(Replace(EditorSample(), "name: MasterVolume", "name: MusicVolume"));
            REQUIRE(file.desc.exposed_parameters.size() == 1);
            CHECK(file.desc.exposed_parameters[0].group == 1);
            CHECK(file.warnings.size() == 1);
        }
        SUBCASE("volumes outside the range are clamped")
        {
            const AudioMixerFile file =
                Load(Replace(Replace(EditorSample(), "b0000000000000000000000000000002: -12.5",
                                     "b0000000000000000000000000000002: 30"),
                             "b0000000000000000000000000000004: 3", "b0000000000000000000000000000004: -100"));
            CHECK(file.desc.snapshots[1].volumes == std::vector<float>{-20.0f, 20.0f, 0.0f, -80.0f, 0.0f});
        }
    }
}
