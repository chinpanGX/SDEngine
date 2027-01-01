#include <cfloat>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "Asset/PrefabExpander.h"
#include "Common/AllocationCounter.h"
#include "Scene/AudioTestHelpers.h"
#include "Scene/GameClock.h"
#include "Scene/Transform.h"

using SDEngine::AssetRef;
using SDEngine::Vector3;
using SDEngine::Scene::AudioScene;
using SDEngine::Scene::AudioSource;
using SDEngine::Scene::Entity;
using SDEngine::Scene::EntityInfo;
using SDEngine::Tests::AudioFixture;
using SDEngine::Tests::AudioLogCapture;
using SDEngine::Tests::CENTER_LEVEL;
using SDEngine::Tests::DEFAULT_AUDIO_CLIP;
using SDEngine::Tests::Near;
using SDEngine::Tests::TestGuid;
using SDEngine::Tests::Audio::MakeConstantClip;
using SDEngine::Tests::Audio::SAMPLE_RATE;

namespace
{
    // 0.125 で一定の 1 秒の音。
    const AssetRef OTHER_CLIP{TestGuid(4901), 0};
    constexpr float OTHER_LEVEL = 0.08839f;
    // 偽物に入れていない音。
    const AssetRef MISSING_CLIP{TestGuid(4902), 0};
    // 5 フレームのあいだ読み待ちで、そのあと読めなくなる音。
    const AssetRef LATE_CLIP{TestGuid(4903), 0};
    // 0.1 秒の音。
    const AssetRef SHORT_CLIP{TestGuid(4904), 0};
    constexpr float DOUBLE_LEVEL = 0.35355f;
    constexpr double TIME_TOLERANCE = 0.02;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();

    // スクリプトのシステムと同じ場所（Simulation）から、AudioScene の関数を呼ぶ。
    std::function<void(SDEngine::Scene::SystemContext&)> frame_script;

    struct AudioPlaybackScriptSystem final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            if (frame_script)
            {
                frame_script(context);
            }
        }
    };

    class Playback : public AudioFixture
    {
      public:
        explicit Playback(bool captures = true) : AudioFixture(captures)
        {
            this->AddListener();
            this->provider.Set(OTHER_CLIP, MakeConstantClip(0.125f, SAMPLE_RATE));
            this->provider.Set(LATE_CLIP, nullptr, 5);
            this->provider.Set(SHORT_CLIP, MakeConstantClip(0.25f, SAMPLE_RATE / 10));
        }

        ~Playback()
        {
            frame_script = nullptr;
        }

        [[nodiscard]] AudioScene& Sound()
        {
            return this->GetScene().GetOrCreateAudioScene();
        }

        // action を次のフレームの Simulation で呼ぶ。そのフレームを含めて、frame_count フレーム進める。
        template <typename Action> void Act(uint32_t frame_count, Action&& action)
        {
            frame_script = [&action](SDEngine::Scene::SystemContext& context) {
                action(context.scene.GetOrCreateAudioScene());
            };
            this->Run(1);
            frame_script = nullptr;
            this->Run(frame_count - 1);
        }

        [[nodiscard]] Entity AddStopped(const AssetRef& clip = DEFAULT_AUDIO_CLIP)
        {
            return this->AddSource(AudioSource{.audio_clip = clip, .play_on_awake = false});
        }

        [[nodiscard]] bool IsPlaying(Entity source)
        {
            return this->Sound().IsPlaying(source);
        }

        [[nodiscard]] bool IsAt(Entity source, double seconds)
        {
            const float time = this->Sound().GetTime(source);
            INFO("time = " << time << ", expected = " << seconds);
            return Near(time, seconds, TIME_TOLERANCE);
        }

        [[nodiscard]] bool HasLevel(float level)
        {
            const SDEngine::Tests::StereoPair pair = this->LastPair();
            INFO("left = " << pair.left << ", right = " << pair.right << ", expected = " << level);
            return Near(pair.left, level) && Near(pair.right, level);
        }

        // PlayClipAtPoint が作ったエンティティの数。position には、最後に見つけたものの位置を入れる。
        [[nodiscard]] uint32_t CountClipEntities(Vector3* position = nullptr)
        {
            uint32_t count = 0;
            this->GetScene().ForEach<EntityInfo>([&](Entity entity) {
                if (entity.Read<EntityInfo>().name != "One shot audio")
                {
                    return;
                }
                ++count;
                if (position != nullptr)
                {
                    *position = entity.Read<SDEngine::Scene::Transform>().local_position;
                }
            });
            return count;
        }

        // 波形が 0 でなくなるまで進めたフレームの数。limit まで 0 なら、limit + 1。
        [[nodiscard]] uint32_t RunUntilSound(uint32_t limit)
        {
            for (uint32_t frame = 1; frame <= limit; ++frame)
            {
                this->Run(1);
                if (this->LastPair().left != 0.0f)
                {
                    return frame;
                }
            }
            return limit + 1;
        }
    };

    void CheckClipAtPoint()
    {
        Playback playback;
        // 音を、Audio Listener の正面 0.5 m にする。距離でも向きでも、大きさが変わらない。
        std::optional<Entity> listener;
        playback.GetScene().ForEach<SDEngine::Scene::AudioListener>([&](Entity entity) { listener = entity; });
        REQUIRE(listener.has_value());
        listener->Add<SDEngine::Scene::Transform>(
            SDEngine::Scene::Transform{.local_position = Vector3{1.0f, 2.0f, 2.5f}});
        playback.Act(1, [](AudioScene& audio) { audio.PlayClipAtPoint(DEFAULT_AUDIO_CLIP, {1.0f, 2.0f, 3.0f}, 0.5f); });
        Vector3 position;
        CHECK(playback.CountClipEntities(&position) == 1);
        CHECK(position.x == 1.0f);
        CHECK(position.y == 2.0f);
        CHECK(position.z == 3.0f);
        CHECK(playback.HasLevel(OTHER_LEVEL));
        playback.Run(54);
        CHECK(playback.CountClipEntities() == 1);
        playback.Run(10);
        CHECK(playback.CountClipEntities() == 0);
        CHECK(playback.VoiceCount() == 0);
    }
}

SDENGINE_SYSTEM(AudioPlaybackScriptSystem, SDEngine::FrameTiming::Simulation)

TEST_CASE("audio playback: play starts and restarts from the beginning")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    playback.Act(30, [&](AudioScene& audio) {
        audio.Play(source);
        CHECK(audio.IsPlaying(source));
    });
    CHECK(playback.IsAt(source, 0.5));
    playback.Act(6, [&](AudioScene& audio) { audio.Play(source); });
    CHECK(playback.IsAt(source, 0.1));
}

TEST_CASE("audio playback: play keeps the one shots")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    playback.Act(10, [&](AudioScene& audio) { audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP); });
    playback.Act(10, [&](AudioScene& audio) {
        audio.Play(source);
        audio.Play(source);
    });
    CHECK(playback.HasLevel(DOUBLE_LEVEL));
}

TEST_CASE("audio playback: stop ends everything and rewinds")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    playback.Act(30, [&](AudioScene& audio) {
        audio.Play(source);
        audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP);
    });
    REQUIRE(playback.HasLevel(DOUBLE_LEVEL));
    playback.Act(5, [&](AudioScene& audio) { audio.Stop(source); });
    CHECK_FALSE(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    CHECK(playback.HasLevel(0.0f));
    CHECK(playback.VoiceCount() == 0);
}

TEST_CASE("audio playback: unpause continues")
{
    bool uses_play = false;
    SUBCASE("UnPause")
    {
    }
    SUBCASE("Play")
    {
        uses_play = true;
    }
    Playback playback;
    const Entity source = playback.AddStopped();
    playback.Act(30, [&](AudioScene& audio) { audio.Play(source); });
    playback.Act(30, [&](AudioScene& audio) { audio.Pause(source); });
    CHECK_FALSE(playback.IsPlaying(source));
    CHECK(playback.IsAt(source, 0.5));
    CHECK(playback.HasLevel(0.0f));
    playback.Act(6, [&](AudioScene& audio) { uses_play ? audio.Play(source) : audio.UnPause(source); });
    CHECK(playback.IsPlaying(source));
    CHECK(playback.IsAt(source, 0.6));
}

TEST_CASE("audio playback: unpause without pause does nothing")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    SUBCASE("停止のまま")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.UnPause(source); });
    }
    SUBCASE("Stop のあと")
    {
        playback.Act(10, [&](AudioScene& audio) {
            audio.Play(source);
            audio.Pause(source);
            audio.Stop(source);
            audio.UnPause(source);
        });
    }
    SUBCASE("Play していない")
    {
        playback.Act(10, [&](AudioScene& audio) {
            audio.Pause(source);
            audio.UnPause(source);
        });
    }
    CHECK_FALSE(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    CHECK(playback.HasLevel(0.0f));
}

TEST_CASE("audio playback: time can be read and written")
{
    AudioLogCapture log;
    Playback playback;
    const Entity source = playback.AddStopped();
    SUBCASE("(a) 停止と、鳴っているとき")
    {
        playback.Act(1, [&](AudioScene& audio) {
            audio.SetTime(source, 0.5f);
            CHECK(audio.GetTime(source) == 0.0f);
            audio.Play(source);
        });
        CHECK(playback.IsAt(source, 0.5));
        playback.Act(1, [&](AudioScene& audio) {
            audio.SetTime(source, 0.25f);
            CHECK(audio.GetTime(source) == 0.25f);
        });
        CHECK(playback.IsAt(source, 0.25));
        REQUIRE(log.warnings.empty());
        size_t expected_warnings = 0;
        for (const float value : {-1.0f, 5.0f, NOT_A_NUMBER, POSITIVE_INFINITY})
        {
            CAPTURE(value);
            playback.Act(1, [&](AudioScene& audio) {
                const float before = audio.GetTime(source);
                audio.SetTime(source, value);
                CHECK(audio.GetTime(source) == before);
            });
            CHECK(log.warnings.size() == ++expected_warnings);
        }
        CHECK(playback.IsPlaying(source));
        return;
    }
    SUBCASE("(b) 止め置き")
    {
        bool uses_play = false;
        SUBCASE("UnPause")
        {
        }
        SUBCASE("Play")
        {
            uses_play = true;
        }
        playback.Act(30, [&](AudioScene& audio) { audio.Play(source); });
        playback.Act(1, [&](AudioScene& audio) {
            audio.Pause(source);
            audio.SetTime(source, 0.25f);
            CHECK(audio.GetTime(source) == 0.25f);
        });
        playback.Act(6, [&](AudioScene& audio) { uses_play ? audio.Play(source) : audio.UnPause(source); });
        CHECK(playback.IsAt(source, 0.35));
    }
    SUBCASE("(c) 待ち")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        playback.Act(5, [&](AudioScene& audio) {
            audio.SetTime(source, 0.25f);
            CHECK(audio.GetTime(source) == 0.25f);
        });
        CHECK(playback.Sound().GetTime(source) == 0.25f);
        playback.Run(25);
        CHECK(playback.IsAt(source, 0.41667));
    }
    SUBCASE("(d) 待ちで書いて Play")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        playback.Act(6, [&](AudioScene& audio) {
            audio.SetTime(source, 0.25f);
            audio.Play(source);
        });
        CHECK(playback.IsAt(source, 0.1));
    }
    SUBCASE("(e) 待ちの途中の止め置き")
    {
        bool uses_play = false;
        SUBCASE("UnPause")
        {
        }
        SUBCASE("Play")
        {
            uses_play = true;
        }
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        playback.Act(2, [&](AudioScene& audio) {
            audio.Pause(source);
            audio.SetTime(source, 0.25f);
            CHECK(audio.GetTime(source) == 0.25f);
        });
        playback.Act(6, [&](AudioScene& audio) { uses_play ? audio.Play(source) : audio.UnPause(source); });
        CHECK(playback.IsPlaying(source));
        CHECK(playback.Sound().GetTime(source) == 0.25f);
        CHECK(playback.HasLevel(0.0f));
        playback.Run(22);
        CHECK(playback.IsAt(source, 0.41667));
        CHECK(playback.HasLevel(CENTER_LEVEL));
    }
    SUBCASE("(f) 停止で書いて PlayDelayed")
    {
        playback.Act(40, [&](AudioScene& audio) {
            audio.SetTime(source, 0.25f);
            CHECK(audio.GetTime(source) == 0.0f);
            audio.PlayDelayed(source, 0.5f);
            CHECK(audio.GetTime(source) == 0.25f);
        });
        CHECK(playback.IsAt(source, 0.41667));
    }
    SUBCASE("(g) 待ちで書いて PlayDelayed")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        playback.Act(40, [&](AudioScene& audio) {
            audio.SetTime(source, 0.25f);
            audio.PlayDelayed(source, 0.5f);
            CHECK(audio.GetTime(source) == 0.0f);
        });
        CHECK(playback.IsAt(source, 0.16667));
    }
    SUBCASE("(h) 鳴っているときに書いて PlayDelayed")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.Play(source); });
        playback.Act(40, [&](AudioScene& audio) {
            audio.SetTime(source, 0.5f);
            audio.PlayDelayed(source, 0.5f);
            CHECK(audio.GetTime(source) == 0.0f);
        });
        CHECK(playback.IsAt(source, 0.16667));
    }
    CHECK(playback.IsPlaying(source));
    CHECK(log.warnings.empty());
}

TEST_CASE("audio playback: time written while stopped is used once")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    SUBCASE("(a) Play を 2 回")
    {
        playback.Act(6, [&](AudioScene& audio) {
            audio.SetTime(source, 0.5f);
            audio.Play(source);
        });
        CHECK(playback.IsAt(source, 0.6));
    }
    SUBCASE("(b) Stop のあと")
    {
        playback.Act(1, [&](AudioScene& audio) {
            audio.SetTime(source, 0.5f);
            audio.Stop(source);
        });
    }
    SUBCASE("(c) 鳴り終わったあと")
    {
        playback.Act(35, [&](AudioScene& audio) {
            audio.SetTime(source, 0.5f);
            audio.Play(source);
        });
        CHECK_FALSE(playback.IsPlaying(source));
    }
    playback.Act(6, [&](AudioScene& audio) { audio.Play(source); });
    CHECK(playback.IsAt(source, 0.1));
}

TEST_CASE("audio playback: reads follow changes in the same frame")
{
    AudioLogCapture log;
    Playback playback;
    SUBCASE("(a)〜(c) 鳴っている音")
    {
        const Entity parent = playback.AddEntity();
        const Entity source = playback.AddStopped();
        REQUIRE(playback.GetScene().SetParent(source, parent, 0).has_value());
        bool has_one_shot = true;
        bool expected = false;
        std::function<void()> change;
        SUBCASE("(a) enabled を偽にした")
        {
            change = [&] { source.Get<AudioSource>().enabled = false; };
        }
        SUBCASE("(a) 親の is_active を偽にした")
        {
            change = [&] { parent.Get<EntityInfo>().is_active = false; };
        }
        SUBCASE("(b) 別の音に替えた")
        {
            change = [&] { source.Get<AudioSource>().audio_clip = OTHER_CLIP; };
            expected = true;
        }
        SUBCASE("(b) 空に替えた")
        {
            change = [&] { source.Get<AudioSource>().audio_clip = AssetRef{}; };
            expected = true;
        }
        SUBCASE("(c) Play だけで、別の音に替えた")
        {
            change = [&] { source.Get<AudioSource>().audio_clip = OTHER_CLIP; };
            has_one_shot = false;
        }
        SUBCASE("(c) Play だけで、空に替えた")
        {
            change = [&] { source.Get<AudioSource>().audio_clip = AssetRef{}; };
            has_one_shot = false;
        }
        playback.Act(10, [&](AudioScene& audio) {
            audio.Play(source);
            if (has_one_shot)
            {
                audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP);
            }
        });
        REQUIRE(playback.IsAt(source, 0.16667));
        playback.Act(1, [&](AudioScene& audio) {
            change();
            CHECK(audio.IsPlaying(source) == expected);
            CHECK(audio.GetTime(source) == 0.0f);
        });
    }
    SUBCASE("(d) 最初のフレーム")
    {
        AudioSource value{.audio_clip = DEFAULT_AUDIO_CLIP};
        bool expected = false;
        SUBCASE("音あり")
        {
            expected = true;
        }
        SUBCASE("空")
        {
            value.audio_clip = AssetRef{};
        }
        SUBCASE("引けない GUID")
        {
            value.audio_clip = MISSING_CLIP;
        }
        SUBCASE("Play On Awake オフ")
        {
            value.play_on_awake = false;
        }
        const Entity source = playback.AddSource(value);
        playback.Act(1, [&](AudioScene& audio) {
            CHECK(audio.IsPlaying(source) == expected);
            CHECK(audio.GetTime(source) == 0.0f);
        });
    }
    CHECK(log.warnings.empty());
}

TEST_CASE("audio playback: time written while loading is used")
{
    AudioLogCapture log;
    Playback playback;
    playback.provider.Set(DEFAULT_AUDIO_CLIP, MakeConstantClip(0.25f, SAMPLE_RATE), 5);
    const Entity source = playback.AddStopped();
    SUBCASE("(a) 長さの中")
    {
        playback.Act(5, [&](AudioScene& audio) {
            audio.SetTime(source, 0.5f);
            audio.Play(source);
        });
        CHECK(playback.Sound().GetTime(source) == 0.5f);
        CHECK(playback.HasLevel(0.0f));
        playback.Run(1);
        CHECK(Near(playback.Sound().GetTime(source), 0.5 + 1.0 / 60.0, 0.005));
        CHECK(playback.HasLevel(CENTER_LEVEL));
        CHECK(log.warnings.empty());
    }
    SUBCASE("(b) 長さの外")
    {
        playback.Act(5, [&](AudioScene& audio) {
            audio.SetTime(source, 5.0f);
            audio.Play(source);
        });
        CHECK(log.warnings.empty());
        playback.Run(1);
        CHECK(log.warnings.size() == 1);
        CHECK(Near(playback.Sound().GetTime(source), 1.0 / 60.0, 0.005));
        CHECK(playback.HasLevel(CENTER_LEVEL));
        playback.Run(5);
        CHECK(log.warnings.size() == 1);
    }
    SUBCASE("(c) 読み待ちに書く")
    {
        playback.Act(5, [&](AudioScene& audio) {
            audio.Play(source);
            audio.SetTime(source, 0.25f);
            CHECK(audio.GetTime(source) == 0.25f);
        });
        playback.Run(1);
        CHECK(Near(playback.Sound().GetTime(source), 0.25 + 1.0 / 60.0, 0.005));
        CHECK(log.warnings.empty());
    }
}

TEST_CASE("audio playback: time written before a backward play is used")
{
    AudioLogCapture log;
    Playback playback;
    AudioSource value{.audio_clip = DEFAULT_AUDIO_CLIP, .play_on_awake = false, .pitch = -1.0f};
    SUBCASE("(a) くり返しなしは、書いた位置から逆に進んで 0 で終わる")
    {
        const Entity source = playback.AddSource(value);
        playback.Act(1, [&](AudioScene& audio) {
            audio.SetTime(source, 0.5f);
            audio.Play(source);
            CHECK(audio.GetTime(source) == 0.5f);
        });
        CHECK(playback.IsPlaying(source));
        CHECK(playback.IsAt(source, 0.5 - 1.0 / 60.0));
        CHECK(playback.HasLevel(CENTER_LEVEL));
        playback.Run(14);
        CHECK(playback.IsAt(source, 0.25));
        playback.Run(20);
        CHECK_FALSE(playback.IsPlaying(source));
        CHECK(playback.VoiceCount() == 0);
        CHECK(log.warnings.empty());
    }
    SUBCASE("(b) くり返しありは、書いた位置から逆に進んで終わりへ戻る")
    {
        value.loop = true;
        const Entity source = playback.AddSource(value);
        playback.Act(15, [&](AudioScene& audio) {
            audio.SetTime(source, 0.5f);
            audio.Play(source);
        });
        CHECK(playback.IsAt(source, 0.25));
        playback.Run(21);
        CHECK(playback.IsPlaying(source));
        CHECK(playback.IsAt(source, 0.9));
        CHECK(log.warnings.empty());
    }
    SUBCASE("(c) 読み待ちに書いた長さ以上の値は、警告して終わりから鳴らす")
    {
        playback.provider.Set(DEFAULT_AUDIO_CLIP, MakeConstantClip(0.25f, SAMPLE_RATE), 5);
        value.loop = true;
        const Entity source = playback.AddSource(value);
        playback.Act(5, [&](AudioScene& audio) {
            audio.SetTime(source, 5.0f);
            audio.Play(source);
        });
        CHECK(log.warnings.empty());
        playback.Run(15);
        CHECK(log.warnings.size() == 1);
        CHECK(playback.IsAt(source, 0.75));
    }
}

TEST_CASE("audio playback: a missing clip with play on awake never reports playing")
{
    AudioLogCapture log;
    Playback playback;
    const Entity source = playback.AddSource(AudioSource{.audio_clip = MISSING_CLIP, .play_on_awake = true});
    const auto check = [&](const std::function<void(AudioScene&)>& call) {
        playback.Act(1, [&](AudioScene& audio) {
            CHECK_FALSE(audio.IsPlaying(source));
            call(audio);
            CHECK_FALSE(audio.IsPlaying(source));
        });
        CHECK(log.warnings.size() == 1);
        CHECK_FALSE(playback.IsPlaying(source));
    };
    SUBCASE("Play")
    {
        check([&](AudioScene& audio) { audio.Play(source); });
    }
    SUBCASE("PlayDelayed")
    {
        check([&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
    }
    SUBCASE("SetTime")
    {
        check([&](AudioScene& audio) { audio.SetTime(source, 0.1f); });
    }
}

TEST_CASE("audio playback: changing the clip keeps the one shots")
{
    AudioLogCapture log;
    Playback playback;
    const Entity source = playback.AddStopped();
    playback.Act(10, [&](AudioScene& audio) {
        audio.Play(source);
        audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP);
    });
    REQUIRE(playback.HasLevel(DOUBLE_LEVEL));
    bool is_empty = false;
    SUBCASE("(a) 別の音")
    {
    }
    SUBCASE("(b) 空")
    {
        is_empty = true;
    }
    playback.Act(10, [&](AudioScene&) { source.Get<AudioSource>().audio_clip = is_empty ? AssetRef{} : OTHER_CLIP; });
    CHECK(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    CHECK(playback.HasLevel(CENTER_LEVEL));
    if (is_empty)
    {
        playback.Act(5, [&](AudioScene& audio) { audio.Stop(source); });
        CHECK_FALSE(playback.IsPlaying(source));
        CHECK(playback.HasLevel(0.0f));
    }
    CHECK(log.warnings.empty());
}

TEST_CASE("audio playback: changing the clip cancels waits and holds")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    const auto change = [&] { source.Get<AudioSource>().audio_clip = OTHER_CLIP; };
    SUBCASE("(a) 待ち")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        playback.Act(40, [&](AudioScene&) { change(); });
    }
    SUBCASE("(b) 止め置き")
    {
        playback.Act(30, [&](AudioScene& audio) { audio.Play(source); });
        playback.Act(10, [&](AudioScene& audio) {
            audio.Pause(source);
            change();
            audio.UnPause(source);
        });
    }
    SUBCASE("(c) 停止で書いた位置")
    {
        playback.Act(10, [&](AudioScene& audio) {
            audio.SetTime(source, 0.5f);
            change();
            audio.Play(source);
        });
        CHECK(playback.HasLevel(OTHER_LEVEL));
        CHECK(playback.IsAt(source, 10.0 / 60.0));
        return;
    }
    CHECK_FALSE(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    CHECK(playback.HasLevel(0.0f));
}

TEST_CASE("audio playback: disabling or destroying ends one shots and waits")
{
    Playback playback;
    const Entity first = playback.AddStopped();
    const Entity second = playback.AddStopped();
    playback.Act(10, [&](AudioScene& audio) {
        audio.Play(first);
        audio.PlayOneShot(first, DEFAULT_AUDIO_CLIP);
        audio.PlayDelayed(second, 0.5f);
    });
    REQUIRE(playback.HasLevel(DOUBLE_LEVEL));
    std::function<void(bool)> set;
    SUBCASE("(a) enabled")
    {
        set = [&](bool value) {
            first.Get<AudioSource>().enabled = value;
            second.Get<AudioSource>().enabled = value;
        };
    }
    SUBCASE("(b) is_active")
    {
        set = [&](bool value) {
            first.Get<EntityInfo>().is_active = value;
            second.Get<EntityInfo>().is_active = value;
        };
    }
    SUBCASE("(c) DestroyEntity")
    {
        playback.GetScene().DestroyEntity(first);
        playback.GetScene().DestroyEntity(second);
    }
    if (set)
    {
        set(false);
    }
    playback.Run(5);
    CHECK_FALSE(playback.IsPlaying(first));
    CHECK_FALSE(playback.IsPlaying(second));
    CHECK(playback.HasLevel(0.0f));
    CHECK(playback.VoiceCount() == 0);
    if (set)
    {
        set(true);
        CHECK(playback.RunUntilSound(40) == 41);
    }
}

TEST_CASE("audio playback: stop in the first frame cancels play on awake")
{
    Playback playback;
    const Entity source = playback.AddSource();
    playback.Act(1, [&](AudioScene& audio) { audio.Stop(source); });
    CHECK(playback.HasLevel(0.0f));
    CHECK(playback.RunUntilSound(9) == 10);
}

TEST_CASE("audio playback: one shot follows the source values")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    SUBCASE("鳴り始めたあとの変更")
    {
        const auto has_pair = [&](float left, float right) {
            const SDEngine::Tests::StereoPair pair = playback.LastPair();
            INFO("left = " << pair.left << ", right = " << pair.right);
            return Near(pair.left, left) && Near(pair.right, right);
        };
        playback.Act(5, [&](AudioScene& audio) { audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP); });
        CHECK(has_pair(CENTER_LEVEL, CENTER_LEVEL));
        playback.Act(5, [&](AudioScene&) { source.Get<AudioSource>().volume = 0.5f; });
        CHECK(has_pair(OTHER_LEVEL, OTHER_LEVEL));
        playback.Act(5, [&](AudioScene&) {
            source.Get<AudioSource>().volume = 1.0f;
            source.Get<AudioSource>().stereo_pan = 1.0f;
        });
        CHECK(has_pair(0.0f, 0.25f));
        playback.Act(5, [&](AudioScene&) {
            source.Get<AudioSource>().stereo_pan = 0.0f;
            source.Get<AudioSource>().mute = true;
        });
        CHECK(has_pair(0.0f, 0.0f));
        CHECK(playback.IsPlaying(source));
        playback.Act(5, [&](AudioScene&) { source.Get<AudioSource>().mute = false; });
        CHECK(has_pair(CENTER_LEVEL, CENTER_LEVEL));
        playback.Act(5, [&](AudioScene& audio) { audio.Pause(source); });
        CHECK(has_pair(0.0f, 0.0f));
        CHECK_FALSE(playback.IsPlaying(source));
        playback.Act(5, [&](AudioScene& audio) { audio.UnPause(source); });
        CHECK(has_pair(CENTER_LEVEL, CENTER_LEVEL));
        CHECK(playback.IsPlaying(source));
        // 鳴っていたのは 30 フレーム。残りの 30 フレームで終わる。
        playback.Run(29);
        CHECK(playback.IsPlaying(source));
        playback.Run(2);
        CHECK_FALSE(playback.IsPlaying(source));
    }
    SUBCASE("Pitch 2")
    {
        source.Get<AudioSource>().pitch = 2.0f;
        playback.Act(29, [&](AudioScene& audio) { audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP); });
        CHECK(playback.IsPlaying(source));
        playback.Run(2);
        CHECK_FALSE(playback.IsPlaying(source));
    }
}

TEST_CASE("audio playback: one shot alone reports playing at time zero")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    playback.Act(30, [&](AudioScene& audio) { audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP); });
    CHECK(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    playback.Run(31);
    CHECK_FALSE(playback.IsPlaying(source));
}

TEST_CASE("audio playback: overlapping one shots add up")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    playback.Act(10, [&](AudioScene& audio) {
        audio.Play(source);
        audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP, 1.0f);
        audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP, 0.25f);
    });
    CHECK(playback.HasLevel(0.39775f));
    CHECK(Near(playback.LastPair().left / CENTER_LEVEL, 2.25));
}

TEST_CASE("audio playback: one shot volume range")
{
    struct Sample
    {
        float volume;
        float global_volume;
        float source_volume;
        float expected;
    };
    const Sample samples[] = {
        {2.0f, 1.0f, 1.0f, DOUBLE_LEVEL},         {-1.0f, 1.0f, 1.0f, 0.0f},
        {NOT_A_NUMBER, 1.0f, 1.0f, CENTER_LEVEL}, {POSITIVE_INFINITY, 1.0f, 1.0f, CENTER_LEVEL},
        {FLT_MAX, FLT_MAX, 1.0f, 1.0f},           {FLT_MAX, FLT_MAX, 0.0f, 0.0f},
    };
    for (const Sample& sample : samples)
    {
        CAPTURE(sample.volume);
        CAPTURE(sample.source_volume);
        Playback playback;
        const Entity source = playback.AddStopped();
        source.Get<AudioSource>().volume = sample.source_volume;
        playback.Act(10, [&](AudioScene& audio) {
            audio.SetGlobalVolume(sample.global_volume);
            audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP, sample.volume);
        });
        CHECK(playback.HasLevel(sample.expected));
    }
}

TEST_CASE("audio playback: delayed play waits half a second")
{
    Playback playback;
    SUBCASE("Time Scale 1")
    {
    }
    SUBCASE("Time Scale 0")
    {
        playback.runner->GetGameClock().SetTimeScale(0.0f);
    }
    const Entity source = playback.AddStopped();
    playback.Act(29, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
    CHECK(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    CHECK(playback.HasLevel(0.0f));
    // 呼んだフレームから 30 フレームあと（31 フレーム目）に鳴る。誤差は 1 フレーム。
    const uint32_t first_sound = 29 + playback.RunUntilSound(5);
    CHECK(first_sound >= 30);
    CHECK(first_sound <= 32);
}

TEST_CASE("audio playback: delayed play can be changed")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    SUBCASE("(a) Stop")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        playback.Act(1, [&](AudioScene& audio) { audio.Stop(source); });
        CHECK_FALSE(playback.IsPlaying(source));
        CHECK(playback.RunUntilSound(39) == 40);
        CHECK_FALSE(playback.IsPlaying(source));
    }
    SUBCASE("(b) Play")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        playback.Act(6, [&](AudioScene& audio) { audio.Play(source); });
        CHECK(playback.IsAt(source, 0.1));
        playback.Run(25);
        CHECK(playback.IsAt(source, 0.51667));
    }
    SUBCASE("(c) 鳴っているときの PlayDelayed")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.Play(source); });
        playback.Act(5, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        CHECK(playback.IsPlaying(source));
        CHECK(playback.Sound().GetTime(source) == 0.0f);
        CHECK(playback.HasLevel(0.0f));
        playback.Run(35);
        CHECK(playback.IsAt(source, 0.16667));
        CHECK(playback.HasLevel(CENTER_LEVEL));
    }
    SUBCASE("(d) 止め置きのあいだに待ちが過ぎる")
    {
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        playback.Act(40, [&](AudioScene& audio) { audio.Pause(source); });
        CHECK_FALSE(playback.IsPlaying(source));
        CHECK(playback.HasLevel(0.0f));
        playback.Act(6, [&](AudioScene& audio) { audio.UnPause(source); });
        CHECK(playback.IsAt(source, 0.1));
    }
    SUBCASE("(e) 待たない秒数")
    {
        for (const float delay : {0.0f, -1.0f, NOT_A_NUMBER, POSITIVE_INFINITY})
        {
            CAPTURE(delay);
            const Entity other = playback.AddStopped();
            playback.Act(6, [&](AudioScene& audio) { audio.PlayDelayed(other, delay); });
            CHECK(playback.IsAt(other, 0.1));
            CHECK(playback.HasLevel(CENTER_LEVEL));
            playback.Act(1, [&](AudioScene& audio) { audio.Stop(other); });
        }
    }
}

TEST_CASE("audio playback: a held wait resumes or starts")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    std::function<void(AudioScene&)> resume;
    bool adds_one_shot = false;
    SUBCASE("(a) UnPause")
    {
        resume = [&](AudioScene& audio) { audio.UnPause(source); };
    }
    SUBCASE("(b) Play")
    {
        resume = [&](AudioScene& audio) { audio.Play(source); };
    }
    SUBCASE("(c) PlayDelayed")
    {
        resume = [&](AudioScene& audio) { audio.PlayDelayed(source, 1.0f); };
    }
    SUBCASE("(d) PlayOneShot")
    {
        resume = [&](AudioScene& audio) { audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP); };
        adds_one_shot = true;
    }
    playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
    playback.Act(10, [&](AudioScene& audio) { audio.Pause(source); });
    CHECK_FALSE(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    CHECK(playback.HasLevel(0.0f));
    playback.Act(5, resume);
    CHECK(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    CHECK(playback.HasLevel(adds_one_shot ? CENTER_LEVEL : 0.0f));
    // 本体は、PlayDelayed(0.5) から 30 フレームあと（31 フレーム目）に鳴る。今は 25 フレーム目。
    playback.Run(4);
    CHECK(playback.HasLevel(adds_one_shot ? CENTER_LEVEL : 0.0f));
    playback.Run(11);
    CHECK(playback.IsAt(source, 0.16667));
    CHECK(playback.HasLevel(adds_one_shot ? DOUBLE_LEVEL : CENTER_LEVEL));
}

TEST_CASE("audio playback: held one shots after other calls")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    const auto play = [&](AudioScene& audio) { audio.Play(source); };
    const auto one_shot = [&](AudioScene& audio) { audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP); };
    const auto both = [&](AudioScene& audio) {
        audio.Play(source);
        audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP);
    };
    const auto hold = [&] {
        playback.Act(5, [&](AudioScene& audio) { audio.Pause(source); });
        CHECK_FALSE(playback.IsPlaying(source));
        CHECK(playback.HasLevel(0.0f));
    };
    // 止め置きを解いた 10 フレームあとと、さらに 41 フレームあと。
    const auto check = [&](double time, bool is_playing_later, double time_later, float level_later) {
        CHECK(playback.IsPlaying(source));
        CHECK(playback.HasLevel(DOUBLE_LEVEL));
        CHECK(playback.IsAt(source, time));
        playback.Run(41);
        CHECK(playback.IsPlaying(source) == is_playing_later);
        CHECK(playback.IsAt(source, time_later));
        CHECK(playback.HasLevel(level_later));
    };
    SUBCASE("(a) Play と PlayOneShot、Pause、Play")
    {
        playback.Act(10, both);
        hold();
        playback.Act(10, play);
        check(0.33333, false, 0.0, 0.0f);
    }
    SUBCASE("(b) Play と PlayOneShot、Pause、PlayDelayed")
    {
        playback.Act(10, both);
        hold();
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 1.0f); });
        check(0.33333, false, 0.0, 0.0f);
    }
    SUBCASE("(c) Play、Pause、PlayOneShot")
    {
        playback.Act(10, play);
        hold();
        playback.Act(10, one_shot);
        check(0.33333, true, 0.0, CENTER_LEVEL);
    }
    SUBCASE("(d) PlayOneShot、Pause、PlayOneShot")
    {
        playback.Act(10, one_shot);
        hold();
        playback.Act(10, one_shot);
        check(0.0, true, 0.0, CENTER_LEVEL);
    }
    SUBCASE("(e) PlayOneShot、Pause、Play")
    {
        playback.Act(10, one_shot);
        hold();
        playback.Act(10, play);
        check(0.16667, true, 0.85, CENTER_LEVEL);
    }
    SUBCASE("(f) PlayOneShot、Pause、PlayDelayed")
    {
        playback.Act(10, one_shot);
        hold();
        playback.Act(10, [&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); });
        CHECK(playback.IsPlaying(source));
        CHECK(playback.Sound().GetTime(source) == 0.0f);
        CHECK(playback.HasLevel(CENTER_LEVEL));
        playback.Run(15);
        CHECK(playback.IsPlaying(source));
        CHECK(playback.Sound().GetTime(source) == 0.0f);
        CHECK(playback.HasLevel(CENTER_LEVEL));
        playback.Run(15);
        CHECK(playback.IsPlaying(source));
        CHECK(playback.IsAt(source, 0.16667));
        CHECK(playback.HasLevel(DOUBLE_LEVEL));
        playback.Run(15);
        CHECK(playback.IsPlaying(source));
        CHECK(playback.IsAt(source, 0.41667));
        CHECK(playback.HasLevel(CENTER_LEVEL));
    }
}

TEST_CASE("audio playback: clip at point removes its entity")
{
    CheckClipAtPoint();
}

TEST_CASE("audio playback: clip at point works without a command flush")
{
    // この準備は、Scene::FlushEntityCommands を一度も呼ばない。貯めた命令を使う作りでは、エンティティができない。
    Playback playback;
    playback.Act(3, [](AudioScene& audio) { audio.PlayClipAtPoint(DEFAULT_AUDIO_CLIP, {}, 1.0f); });
    CHECK(playback.CountClipEntities() == 1);
    CHECK(playback.HasLevel(CENTER_LEVEL));
    playback.Run(62);
    CHECK(playback.CountClipEntities() == 0);
}

TEST_CASE("audio playback: a duplicate guid drops one clip")
{
    AudioLogCapture log;
    Playback playback;
    REQUIRE(playback.GetScene().CreateEntity(SDEngine::Asset::PrefabEntityGuid(0x5344'4155'444f'0000, 0)).has_value());
    playback.Act(1, [](AudioScene& audio) {
        audio.PlayClipAtPoint(DEFAULT_AUDIO_CLIP, {}, 1.0f);
        audio.PlayClipAtPoint(DEFAULT_AUDIO_CLIP, {}, 1.0f);
    });
    CHECK(playback.CountClipEntities() == 1);
    CHECK(log.warnings.size() == 1);
    CHECK(playback.HasLevel(CENTER_LEVEL));
}

TEST_CASE("audio playback: global pause freezes everything")
{
    Playback playback;
    const Entity first = playback.AddStopped();
    const Entity second = playback.AddStopped();
    playback.Act(30, [&](AudioScene& audio) {
        audio.Play(first);
        audio.PlayDelayed(second, 1.0f);
        audio.PlayClipAtPoint(DEFAULT_AUDIO_CLIP, {}, 1.0f);
    });
    playback.Act(30, [](AudioScene& audio) {
        audio.SetGloballyPaused(true);
        CHECK(audio.IsGloballyPaused());
    });
    CHECK_FALSE(playback.IsPlaying(first));
    CHECK_FALSE(playback.IsPlaying(second));
    CHECK(playback.IsAt(first, 0.5));
    CHECK(playback.Sound().GetTime(second) == 0.0f);
    CHECK(playback.HasLevel(0.0f));
    CHECK(playback.CountClipEntities() == 1);

    playback.Act(6, [](AudioScene& audio) { audio.SetGloballyPaused(false); });
    CHECK(playback.IsPlaying(first));
    CHECK(playback.IsPlaying(second));
    CHECK(playback.IsAt(first, 0.6));
    CHECK(playback.Sound().GetTime(second) == 0.0f);
    CHECK(playback.HasLevel(DOUBLE_LEVEL));

    // 止めなければ 61 フレーム目に鳴る。止めた 30 フレームの分だけ延びる。
    uint32_t first_moved = 0;
    for (uint32_t frame = 67; frame <= 100; ++frame)
    {
        playback.Run(1);
        if (first_moved == 0 && playback.Sound().GetTime(second) > 0.0f)
        {
            first_moved = frame;
        }
    }
    CHECK(first_moved >= 90);
    CHECK(first_moved <= 92);
    CHECK(playback.CountClipEntities() == 0);
}

TEST_CASE("audio playback: play during the global pause starts later")
{
    Playback playback;
    const Entity source = playback.AddStopped();
    playback.Act(10, [&](AudioScene& audio) {
        audio.SetGloballyPaused(true);
        audio.Play(source);
    });
    CHECK_FALSE(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    CHECK(playback.HasLevel(0.0f));
    playback.Act(6, [](AudioScene& audio) { audio.SetGloballyPaused(false); });
    CHECK(playback.IsPlaying(source));
    CHECK(playback.IsAt(source, 0.1));
    CHECK(playback.HasLevel(CENTER_LEVEL));
}

TEST_CASE("audio playback: global volume scales every voice")
{
    struct Sample
    {
        float volume;
        float expected;
    };
    const Sample samples[] = {
        {0.5f, OTHER_LEVEL},
        {2.0f, DOUBLE_LEVEL},
        {-1.0f, 0.0f},
        {NOT_A_NUMBER, CENTER_LEVEL},
        {POSITIVE_INFINITY, CENTER_LEVEL},
    };
    for (const Sample& sample : samples)
    {
        CAPTURE(sample.volume);
        Playback playback;
        const Entity source = playback.AddStopped();
        playback.Act(10, [&](AudioScene& audio) {
            CHECK(audio.GetGlobalVolume() == 1.0f);
            audio.SetGlobalVolume(sample.volume);
            const float stored = audio.GetGlobalVolume();
            CHECK((std::isnan(sample.volume) ? std::isnan(stored) : stored == sample.volume));
            audio.Play(source);
        });
        CHECK(playback.HasLevel(sample.expected));
    }
}

TEST_CASE("audio playback: invalid calls warn and do not crash")
{
    AudioLogCapture log;
    Playback playback;
    const Entity destroyed = playback.AddStopped();
    playback.GetScene().DestroyEntity(destroyed);
    const Entity without_source = playback.AddEntity();
    const Entity disabled = playback.AddStopped();
    disabled.Get<AudioSource>().enabled = false;
    for (const Entity entity : {destroyed, without_source, disabled})
    {
        const std::function<void(AudioScene&)> calls[] = {
            [&](AudioScene& audio) { audio.Play(entity); },
            [&](AudioScene& audio) { audio.PlayDelayed(entity, 0.5f); },
            [&](AudioScene& audio) { audio.Pause(entity); },
            [&](AudioScene& audio) { audio.UnPause(entity); },
            [&](AudioScene& audio) { audio.Stop(entity); },
            [&](AudioScene& audio) { audio.PlayOneShot(entity, DEFAULT_AUDIO_CLIP); },
            [&](AudioScene& audio) { audio.SetTime(entity, 0.1f); },
        };
        for (const auto& call : calls)
        {
            const size_t before = log.warnings.size();
            playback.Act(1, call);
            CHECK(log.warnings.size() == before + 1);
        }
        const size_t before = log.warnings.size();
        playback.Act(1, [&](AudioScene& audio) {
            CHECK_FALSE(audio.IsPlaying(entity));
            CHECK(audio.GetTime(entity) == 0.0f);
        });
        CHECK(log.warnings.size() == before);
    }
    CHECK(playback.VoiceCount() == 0);
}

TEST_CASE("audio playback: each function checks its own clip")
{
    AudioLogCapture log;
    Playback playback;
    const auto warns = [&](const std::function<void(AudioScene&)>& call) {
        const size_t before = log.warnings.size();
        playback.Act(1, call);
        return log.warnings.size() - before;
    };
    SUBCASE("(a)、(b) 部品の音が使えない")
    {
        size_t control_warnings = 1;
        Entity source = playback.AddStopped(AssetRef{});
        SUBCASE("(a) 空")
        {
        }
        SUBCASE("(b) 引けない GUID")
        {
            source.Get<AudioSource>().audio_clip = MISSING_CLIP;
            control_warnings = 0;
        }
        CHECK(warns([&](AudioScene& audio) { audio.Play(source); }) == 1);
        CHECK(warns([&](AudioScene& audio) { audio.PlayDelayed(source, 0.5f); }) == 1);
        CHECK(warns([&](AudioScene& audio) { audio.SetTime(source, 0.1f); }) == 1);
        CHECK(warns([&](AudioScene& audio) { audio.Pause(source); }) == control_warnings);
        CHECK(warns([&](AudioScene& audio) { audio.UnPause(source); }) == control_warnings);
        CHECK(warns([&](AudioScene& audio) { audio.Stop(source); }) == control_warnings);
        CHECK(playback.HasLevel(0.0f));
        CHECK(warns([&](AudioScene& audio) { audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP); }) == 0);
        CHECK(playback.HasLevel(CENTER_LEVEL));
    }
    SUBCASE("(c) 引数の音が使えない")
    {
        const Entity source = playback.AddStopped();
        CHECK(warns([&](AudioScene& audio) { audio.PlayOneShot(source, AssetRef{}); }) == 1);
        CHECK(warns([&](AudioScene& audio) { audio.PlayOneShot(source, MISSING_CLIP); }) == 1);
        CHECK(warns([&](AudioScene& audio) { audio.PlayClipAtPoint(AssetRef{}, {}); }) == 1);
        CHECK(warns([&](AudioScene& audio) { audio.PlayClipAtPoint(MISSING_CLIP, {}); }) == 1);
        playback.Run(2);
        CHECK(playback.HasLevel(0.0f));
        CHECK(playback.CountClipEntities() == 0);
        CHECK_FALSE(playback.IsPlaying(source));
    }
    SUBCASE("(d) 部品の音が空でも、重ねた音を止められる")
    {
        const Entity source = playback.AddStopped(AssetRef{});
        playback.Act(10, [&](AudioScene& audio) { audio.PlayOneShot(source, DEFAULT_AUDIO_CLIP); });
        CHECK(playback.HasLevel(CENTER_LEVEL));
        playback.Act(5, [&](AudioScene& audio) { audio.Pause(source); });
        CHECK(playback.HasLevel(0.0f));
        playback.Act(5, [&](AudioScene& audio) { audio.UnPause(source); });
        CHECK(playback.HasLevel(CENTER_LEVEL));
        playback.Act(5, [&](AudioScene& audio) { audio.Stop(source); });
        CHECK(playback.HasLevel(0.0f));
        CHECK(log.warnings.empty());
    }
}

TEST_CASE("audio playback: loading clips count as playing")
{
    Playback playback;
    playback.provider.Set(DEFAULT_AUDIO_CLIP, MakeConstantClip(0.25f, SAMPLE_RATE), 5);
    const Entity first = playback.AddStopped();
    const Entity second = playback.AddStopped();
    playback.Act(5, [&](AudioScene& audio) {
        audio.Play(first);
        audio.PlayOneShot(second, DEFAULT_AUDIO_CLIP);
        audio.PlayClipAtPoint(DEFAULT_AUDIO_CLIP, {});
    });
    CHECK(playback.IsPlaying(first));
    CHECK(playback.IsPlaying(second));
    CHECK(playback.Sound().GetTime(first) == 0.0f);
    CHECK(playback.HasLevel(0.0f));
    CHECK(playback.CountClipEntities() == 1);
    playback.Run(1);
    CHECK(playback.HasLevel(3.0f * CENTER_LEVEL));
    CHECK(playback.CountClipEntities() == 1);
}

TEST_CASE("audio playback: clips that fail after loading end quietly")
{
    AudioLogCapture log;
    Playback playback;
    size_t expected_warnings = 0;
    bool makes_entity = false;
    Entity source = playback.AddStopped();
    std::function<void(AudioScene&)> start;
    SUBCASE("(a) Play")
    {
        source.Get<AudioSource>().audio_clip = LATE_CLIP;
        start = [&](AudioScene& audio) { audio.Play(source); };
    }
    SUBCASE("(b) PlayOneShot")
    {
        start = [&](AudioScene& audio) { audio.PlayOneShot(source, LATE_CLIP); };
    }
    SUBCASE("(c) PlayClipAtPoint")
    {
        start = [](AudioScene& audio) { audio.PlayClipAtPoint(LATE_CLIP, {}); };
        makes_entity = true;
        expected_warnings = 1;
    }
    playback.Act(5, start);
    CHECK(playback.HasLevel(0.0f));
    if (makes_entity)
    {
        CHECK(playback.CountClipEntities() == 1);
    }
    else
    {
        CHECK(playback.IsPlaying(source));
        CHECK(playback.Sound().GetTime(source) == 0.0f);
    }
    playback.Run(1);
    CHECK(playback.HasLevel(0.0f));
    CHECK(playback.CountClipEntities() == 0);
    CHECK_FALSE(playback.IsPlaying(source));
    CHECK(playback.Sound().GetTime(source) == 0.0f);
    CHECK(playback.RunUntilSound(30) == 31);
    CHECK(log.warnings.size() == expected_warnings);
}

TEST_CASE("audio playback: clip at point that fails before its entity is made warns once")
{
    AudioLogCapture log;
    Playback playback;
    const SDEngine::Scene::FrameAdvance step{.run_play_only = true, .is_step = true};
    frame_script = [](SDEngine::Scene::SystemContext& context) {
        context.scene.GetOrCreateAudioScene().PlayClipAtPoint(LATE_CLIP, {});
    };
    playback.Run(1, step);
    frame_script = nullptr;
    // 読み終わって失敗になるまで、エンティティを作らないフレームで進める。
    playback.Run(6, step);
    CHECK(playback.CountClipEntities() == 0);
    CHECK(log.warnings.empty());
    playback.Run(1);
    CHECK(playback.CountClipEntities() == 0);
    CHECK(log.warnings.size() == 1);
    playback.Run(5);
    CHECK(playback.CountClipEntities() == 0);
    CHECK(log.warnings.size() == 1);
}

TEST_CASE("audio playback: one second ends after sixty frames")
{
    bool captures = true;
    SUBCASE("波形を残す")
    {
    }
    SUBCASE("波形を残さない")
    {
        captures = false;
    }
    Playback playback(captures);
    const Entity source = playback.AddStopped();
    playback.Act(59, [&](AudioScene& audio) { audio.Play(source); });
    CHECK(playback.IsPlaying(source));
    playback.Run(1);
    CHECK_FALSE(playback.IsPlaying(source));
}

TEST_CASE("audio playback: one shot every frame does not allocate")
{
    Playback playback(false);
    const Entity source = playback.AddStopped();
    frame_script = [&](SDEngine::Scene::SystemContext& context) {
        context.scene.GetOrCreateAudioScene().PlayOneShot(source, SHORT_CLIP);
    };
    playback.Run(60);
    REQUIRE(playback.VoiceCount() > 0);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    playback.Run(600);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
}
