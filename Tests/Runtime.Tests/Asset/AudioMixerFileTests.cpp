#include <cstdint>
#include <format>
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

namespace
{
    constexpr int64_t EFFECT_ECHO = 24400030;
    constexpr int64_t EFFECT_LOW_PASS = 24400031;
    constexpr int64_t EFFECT_HIGH_PASS = 24400033;

    // エディタのテストも、同じ見本を読む。
    std::string EffectsSample()
    {
        std::string text = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests" / "Data" /
                                                         "AudioMixer" / "effects_sample.mixer");
        REQUIRE_FALSE(text.empty());
        return text;
    }

    // 見本の加工。Master に Echo、音量、Low Pass、知らない Chorus の順。Music に音量、外した High Pass の順。
    std::vector<AudioMixerEffectDesc> SampleEffects()
    {
        return {
            {.file_id = EFFECT_ECHO, .group = 0, .type = AudioMixerEffectType::Echo},
            {.file_id = EFFECT_LOW_PASS,
             .group = 0,
             .type = AudioMixerEffectType::LowPass,
             .applies_after_volume = true},
            {.file_id = EFFECT_HIGH_PASS,
             .group = 1,
             .type = AudioMixerEffectType::HighPass,
             .is_bypassed = true,
             .applies_after_volume = true},
        };
    }

    TEST_CASE("audio mixer file: reads effects")
    {
        const AudioMixerFile file = Load(EffectsSample());

        REQUIRE(file.warnings.size() == 1);
        CHECK(file.warnings[0].find("Chorus") != std::string::npos);
        CHECK(file.desc.effects == SampleEffects());
        REQUIRE(file.desc.snapshots.size() == 2);
        // Echo の Drymix と、Low Pass の Resonance、High Pass の値は、ファイルに無いので既定値。
        const std::vector<std::vector<float>> first{{250.0f, 0.25f, 1.0f, 0.5f}, {800.0f, 1.0f}, {5000.0f, 1.0f}};
        // 範囲の外の値（Delay 9000）も、そのまま持つ。
        const std::vector<std::vector<float>> second{{9000.0f, 0.0f, 1.0f, 1.0f}, {300.0f, 2.5f}, {120.0f, 1.0f}};
        CHECK(file.desc.snapshots[0].effect_values == first);
        CHECK(file.desc.snapshots[1].effect_values == second);
        CHECK(file.desc.snapshots[0].volumes == std::vector<float>{0.0f, -6.0f});
        // 知らない加工の項目（Depth）は入らない。
        const std::vector<AudioMixerExposedParameterDesc> expected{
            {.name = "MasterVolume", .group = 0},
            {.name = "Cutoff", .group = 0, .effect = 1, .parameter = 0},
            {.name = "EchoDelay", .group = 0, .effect = 0, .parameter = 0},
        };
        CHECK(file.desc.exposed_parameters == expected);
    }

    TEST_CASE("audio mixer file: broken effects")
    {
        const std::string master_effects = "  m_Effects:\n  - {fileID: 24400030}\n";
        SUBCASE("the shape of the yaml is wrong")
        {
            CHECK_FALSE(LoadAudioMixer(Replace(EffectsSample(), master_effects, "  m_Effects: 3\n")).has_value());
            CHECK_FALSE(
                LoadAudioMixer(Replace(EffectsSample(), master_effects, "  m_Effects:\n  - 24400030\n")).has_value());
            CHECK_FALSE(LoadAudioMixer(Replace(EffectsSample(),
                                               "  - m_ParameterName: Delay\n"
                                               "    m_GUID: 1e000000000000000000000000000001\n",
                                               "  - 5\n"))
                            .has_value());
            CHECK_FALSE(LoadAudioMixer(Replace(EffectsSample(), "m_Bypass: 1", "m_Bypass: yes")).has_value());
        }
        SUBCASE("a value of a known effect is not a number")
        {
            CHECK_FALSE(LoadAudioMixer(Replace(EffectsSample(), "1e000000000000000000000000000001: 250",
                                               "1e000000000000000000000000000001: long"))
                            .has_value());
            CHECK_FALSE(LoadAudioMixer(Replace(EffectsSample(), "1f000000000000000000000000000001: 800",
                                               "1f000000000000000000000000000001: .inf"))
                            .has_value());
            // 知らない加工の値は読まない。
            CHECK(LoadAudioMixer(Replace(EffectsSample(), "2b000000000000000000000000000001: 0.5",
                                         "2b000000000000000000000000000001: deep"))
                      .has_value());
        }
        SUBCASE("a missing effect is dropped")
        {
            const AudioMixerFile file = Load(Replace(EffectsSample(), "--- !u!244 &24400031", "--- !u!999 &24400031"));
            CHECK(file.warnings.size() == 2);
            std::vector<AudioMixerEffectDesc> expected = SampleEffects();
            expected.erase(expected.begin() + 1);
            CHECK(file.desc.effects == expected);
            CHECK(file.desc.snapshots[0].effect_values.size() == 2);
            // 名前を付けた項目も、一緒に無くなる。
            CHECK(file.desc.exposed_parameters.size() == 2);
        }
        SUBCASE("an effect used twice is dropped from the second list")
        {
            const AudioMixerFile file =
                Load(Replace(EffectsSample(), "  - {fileID: 24400033}\n", "  - {fileID: 24400030}\n"));
            CHECK(file.warnings.size() == 2);
            std::vector<AudioMixerEffectDesc> expected = SampleEffects();
            expected.pop_back();
            CHECK(file.desc.effects == expected);
        }
        SUBCASE("without an attenuation the volume comes first")
        {
            const AudioMixerFile file = Load(Replace(EffectsSample(), "  - {fileID: 24400004}\n", ""));
            CHECK(file.warnings.size() == 1);
            std::vector<AudioMixerEffectDesc> expected = SampleEffects();
            expected[0].applies_after_volume = true;
            CHECK(file.desc.effects == expected);
        }
        SUBCASE("the first of two attenuations gives the place")
        {
            std::string text = Replace(EffectsSample(), master_effects,
                                       "  m_Effects:\n  - {fileID: 24400099}\n  - {fileID: 24400030}\n");
            text += "--- !u!244 &24400099\nAudioMixerEffectController:\n  m_EffectName: Attenuation\n  m_Bypass: 0\n";
            const AudioMixerFile file = Load(text);
            CHECK(file.warnings.size() == 1);
            std::vector<AudioMixerEffectDesc> expected = SampleEffects();
            expected[0].applies_after_volume = true;
            CHECK(file.desc.effects == expected);
        }
        SUBCASE("a snapshot without values uses the defaults")
        {
            const AudioMixerFile file =
                Load(Replace(EffectsSample(),
                             "  m_FloatValues:\n    1e000000000000000000000000000001: 9000\n"
                             "    1f000000000000000000000000000001: 300\n    1f000000000000000000000000000002: 2.5\n"
                             "    2a000000000000000000000000000001: 120\n",
                             "  m_FloatValues: {}\n"));
            const std::vector<std::vector<float>> defaults{
                {500.0f, 0.0f, 1.0f, 1.0f}, {5000.0f, 1.0f}, {5000.0f, 1.0f}};
            CHECK(file.desc.snapshots[1].effect_values == defaults);
        }
    }

    // SFX Reverb だけの見本。Decay Time と Density は、ファイルに値が無い。
    TEST_CASE("audio mixer file: reads the reverb")
    {
        const std::string text = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests" /
                                                               "Data" / "AudioMixer" / "reverb_sample.mixer");
        REQUIRE_FALSE(text.empty());
        const AudioMixerFile file = Load(text);

        CHECK(file.warnings.empty());
        const std::vector<AudioMixerEffectDesc> effects{
            {.file_id = 24400040, .group = 0, .type = AudioMixerEffectType::Reverb, .applies_after_volume = true}};
        CHECK(file.desc.effects == effects);
        REQUIRE(file.desc.snapshots.size() == 1);
        const std::vector<std::vector<float>> values{{-2000.0f, -500.0f, -1000.0f, 1.0f, 0.8f, -700.0f, 0.03f, 300.0f,
                                                      0.05f, 80.0f, 100.0f, 4000.0f, -1500.0f, 400.0f}};
        CHECK(file.desc.snapshots[0].effect_values == values);
        const std::vector<AudioMixerExposedParameterDesc> expected{
            {.name = "Tail", .group = 0, .effect = 0, .parameter = 7}};
        CHECK(file.desc.exposed_parameters == expected);
    }

    // エディタの表（AudioMixerEffectTypes.cs）も、同じファイルと比べる。片方だけ直すと、どちらかが落ちる。
    TEST_CASE("audio mixer effect types: match the shared table")
    {
        const std::string text = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Tests" /
                                                               "Data" / "AudioMixer" / "effect_types.json");
        // 文字列の外の空白を除く。
        std::string compact;
        bool is_in_string = false;
        for (const char c : text)
        {
            is_in_string = c == '"' ? !is_in_string : is_in_string;
            if (is_in_string || (c != ' ' && c != '\n' && c != '\r'))
            {
                compact += c;
            }
        }

        std::string expected = "[";
        for (const AudioMixerEffectTypeInfo& type : GetAudioMixerEffectTypes())
        {
            CHECK(&GetAudioMixerEffectTypeInfo(type.type) == &type);
            CHECK(FindAudioMixerEffectType(type.name) == &type);
            expected += std::string(expected.size() > 1 ? "," : "") + "{\"name\":\"" + std::string(type.name) +
                        "\",\"parameters\":[";
            for (const AudioMixerParameterInfo& parameter : type.parameters)
            {
                expected += std::string(&parameter == type.parameters.data() ? "" : ",") + "{\"name\":\"" +
                            std::string(parameter.name) +
                            "\",\"default\":" + std::format("{}", parameter.default_value) + "}";
            }
            expected += "]}";
        }
        expected += "]";
        CHECK(compact == expected);
        CHECK(FindAudioMixerEffectType("Chorus") == nullptr);
        CHECK(FindAudioMixerEffectType("Attenuation") == nullptr);
    }
}
