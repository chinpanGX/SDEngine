#pragma once

#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Audio/AudioTestSupport.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "Scene/Audio/AudioClipProvider.h"
#include "Scene/Audio/AudioListener.h"
#include "Scene/Audio/AudioMixerProvider.h"
#include "Scene/Audio/AudioOutput.h"
#include "Scene/Audio/AudioScene.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/EntityInfo.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SceneHolder.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"

namespace SDEngine::Tests
{
    inline constexpr float AUDIO_FRAME_SECONDS = 1.0f / 60.0f;
    // 0.25 で一定の 1 秒のモノラルの音。
    inline const AssetRef DEFAULT_AUDIO_CLIP{TestGuid(4900), 0};
    inline constexpr float DEFAULT_AUDIO_VALUE = 0.25f;
    // 既定の音を、Stereo Pan 0、Volume 1 で鳴らしたときの大きさ（0.25 × 0.70711）。
    inline constexpr float CENTER_LEVEL = 0.17678f;

    [[nodiscard]] inline bool Near(double actual, double expected, double tolerance = 0.001)
    {
        return std::abs(actual - expected) <= tolerance;
    }

    // 決まった波形を返す。loading_frames は、Loading を返す残りのフレーム数。同じフレームに何度引いても減らない。
    // フレームを進めるたびに AdvanceFrame を呼ぶ。
    class FakeAudioClipProvider final : public Scene::IAudioClipProvider
    {
      public:
        void Set(const AssetRef& reference, std::shared_ptr<const SDEngine::Audio::AudioClipData> clip,
                 uint32_t loading_frames = 0)
        {
            for (Entry& entry : this->entries)
            {
                if (entry.reference == reference)
                {
                    entry.clip = std::move(clip);
                    entry.loading_frames = loading_frames;
                    return;
                }
            }
            this->entries.push_back(Entry{reference, std::move(clip), loading_frames});
        }

        [[nodiscard]] Scene::AudioClipLookup Find(const AssetRef& reference) override
        {
            for (Entry& entry : this->entries)
            {
                if (entry.reference != reference)
                {
                    continue;
                }
                if (entry.loading_frames > 0)
                {
                    return Scene::AudioClipLookup{Scene::AudioClipState::Loading, nullptr};
                }
                if (entry.clip == nullptr)
                {
                    break;
                }
                return Scene::AudioClipLookup{Scene::AudioClipState::Ready, entry.clip};
            }
            return Scene::AudioClipLookup{Scene::AudioClipState::Failed, nullptr};
        }

        void AdvanceFrame()
        {
            for (Entry& entry : this->entries)
            {
                if (entry.loading_frames > 0)
                {
                    --entry.loading_frames;
                }
            }
        }

      private:
        struct Entry
        {
            AssetRef reference;
            // nullptr なら、Failed を返す。
            std::shared_ptr<const SDEngine::Audio::AudioClipData> clip;
            uint32_t loading_frames = 0;
        };
        std::vector<Entry> entries;
    };

    // 決まった中身を返す。Set のたびに、別のポインタになる。
    class FakeAudioMixerProvider final : public Scene::IAudioMixerProvider
    {
      public:
        void Set(const Guid& guid, std::shared_ptr<const Asset::AudioMixerDesc> desc)
        {
            for (Entry& entry : this->entries)
            {
                if (entry.guid == guid)
                {
                    entry.desc = std::move(desc);
                    return;
                }
            }
            this->entries.push_back(Entry{guid, std::move(desc)});
        }

        void Remove(const Guid& guid)
        {
            this->Set(guid, nullptr);
        }

        std::shared_ptr<const Asset::AudioMixerDesc> FindAudioMixer(const AssetRef& reference) override
        {
            for (const Entry& entry : this->entries)
            {
                if (entry.guid == reference.guid)
                {
                    return entry.desc;
                }
            }
            return nullptr;
        }

      private:
        struct Entry
        {
            Guid guid;
            std::shared_ptr<const Asset::AudioMixerDesc> desc;
        };
        std::vector<Entry> entries;
    };

    // Audio の警告、情報、エラーのログを集める。
    class AudioLogCapture
    {
      public:
        AudioLogCapture()
        {
            this->handle = AddLogSink([this](const LogEntry& entry) {
                if (entry.category != "Audio")
                {
                    return;
                }
                if (entry.level == LogLevel::Warning)
                {
                    this->warnings.push_back(entry.message);
                }
                else if (entry.level == LogLevel::Info)
                {
                    this->infos.push_back(entry.message);
                }
                else if (entry.level == LogLevel::Error)
                {
                    this->errors.push_back(entry.message);
                }
            });
        }

        ~AudioLogCapture()
        {
            RemoveLogSink(this->handle);
        }

        AudioLogCapture(const AudioLogCapture&) = delete;
        AudioLogCapture& operator=(const AudioLogCapture&) = delete;

        std::vector<std::string> warnings;
        std::vector<std::string> infos;
        std::vector<std::string> errors;

      private:
        LogSinkHandle handle = 0;
    };

    [[nodiscard]] inline uint32_t AudioVoiceCount(Scene::SystemRunner& runner)
    {
        Scene::AudioOutput& output = runner.GetAudioOutput();
        return output.HasEngine() ? output.GetOrCreateEngine()->GetVoiceCount() : 0;
    }

    [[nodiscard]] inline double AudioPositionOf(Scene::SystemRunner& runner, Scene::Scene& scene, Scene::Entity source)
    {
        Scene::AudioScene* audio = scene.GetAudioScene();
        if (audio == nullptr)
        {
            return 0.0;
        }
        const auto voice = audio->FindVoice(source);
        return voice.has_value() ? runner.GetAudioOutput().GetOrCreateEngine()->GetVoiceStatus(*voice).position_seconds
                                 : 0.0;
    }

    struct StereoPair
    {
        float left = 0.0f;
        float right = 0.0f;
    };

    // 直前のフレームに混ぜた波形の、最後の組。
    [[nodiscard]] inline StereoPair LastAudioPair(Scene::SystemRunner& runner)
    {
        const std::span<const float> mix = runner.GetAudioOutput().GetLastMix();
        REQUIRE(mix.size() >= 2);
        return StereoPair{mix[mix.size() - 2], mix[mix.size() - 1]};
    }

    // ランタイムと同じ、登録済みのシステムで回す。
    class AudioFixture
    {
      public:
        explicit AudioFixture(bool captures = true)
        {
            const auto schedule = Scene::BuildSchedule(Scene::SystemRegistry::Get().GetSystems());
            REQUIRE(schedule.has_value());
            this->runner = std::make_unique<Scene::SystemRunner>(*schedule);
            this->runner->GetAudioOutput().SetCaptureEnabled(captures);
            this->provider.Set(DEFAULT_AUDIO_CLIP, Audio::MakeConstantClip(DEFAULT_AUDIO_VALUE, Audio::SAMPLE_RATE));
            Scene::SetAudioClipProvider(&this->provider);
            Scene::SetAudioMixerProvider(&this->mixers);
        }

        ~AudioFixture()
        {
            Scene::SetAudioClipProvider(nullptr);
            Scene::SetAudioMixerProvider(nullptr);
        }

        AudioFixture(const AudioFixture&) = delete;
        AudioFixture& operator=(const AudioFixture&) = delete;

        [[nodiscard]] Scene::Scene& GetScene()
        {
            return this->holder.Get();
        }

        void Run(uint32_t frame_count, Scene::FrameAdvance advance = {.run_play_only = true, .is_step = false})
        {
            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                this->scheduler.BeginFrame();
                this->runner->Run(this->GetScene(), advance, AUDIO_FRAME_SECONDS);
                this->provider.AdvanceFrame();
            }
        }

        [[nodiscard]] Scene::Entity AddEntity()
        {
            Scene::Entity entity = *this->GetScene().CreateEntity(TestGuid(this->next_guid++));
            entity.Add<Scene::EntityInfo>(Scene::EntityInfo{.name = "Audio"});
            return entity;
        }

        Scene::Entity AddListener()
        {
            Scene::Entity entity = this->AddEntity();
            entity.Add<Scene::AudioListener>(Scene::AudioListener{});
            return entity;
        }

        Scene::Entity AddSource(Scene::AudioSource source = {.audio_clip = DEFAULT_AUDIO_CLIP})
        {
            Scene::Entity entity = this->AddEntity();
            entity.Add<Scene::AudioSource>(std::move(source));
            return entity;
        }

        [[nodiscard]] uint32_t VoiceCount()
        {
            return AudioVoiceCount(*this->runner);
        }

        [[nodiscard]] double PositionOf(Scene::Entity source)
        {
            return AudioPositionOf(*this->runner, this->GetScene(), source);
        }

        [[nodiscard]] StereoPair LastPair()
        {
            return LastAudioPair(*this->runner);
        }

        TaskScheduler scheduler;
        FakeAudioClipProvider provider;
        FakeAudioMixerProvider mixers;
        Scene::SceneHolder holder{std::make_unique<Scene::Scene>()};
        std::unique_ptr<Scene::SystemRunner> runner;

      private:
        uint32_t next_guid = 5000;
    };
}
