#include "pch.h"
#include "Scene/Audio/AudioScene.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Audio/AudioClipData.h"
#include "Audio/AudioEngine.h"
#include "Core/Log.h"
#include "Scene/Audio/AudioClipProvider.h"
#include "Scene/Audio/AudioGain.h"
#include "Scene/Audio/AudioListener.h"
#include "Scene/Audio/AudioOutput.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Audio";
        constexpr int32_t MIN_PRIORITY = 0;
        constexpr int32_t MAX_PRIORITY = 256;
        constexpr float MIN_VOLUME = 0.0f;
        constexpr float MAX_VOLUME = 1.0f;
        constexpr float MIN_PITCH = -3.0f;
        constexpr float MAX_PITCH = 3.0f;

        // std::clamp は NaN をそのまま返し、AudioEngine が止まる。先に既定値に替える。無限大は、端に収まる。
        float ClampOrDefault(float value, float low, float high, float default_value)
        {
            return std::isnan(value) ? default_value : std::clamp(value, low, high);
        }

        Audio::VoiceParameters MakeParameters(const AudioSource& source, uint32_t channel_count, bool has_listener)
        {
            const PanGains gains = ComputePanGains(source.stereo_pan, static_cast<int32_t>(channel_count));
            Audio::VoiceParameters parameters;
            parameters.volume =
                source.mute || !has_listener ? 0.0f : ClampOrDefault(source.volume, MIN_VOLUME, MAX_VOLUME, 1.0f);
            parameters.pitch = ClampOrDefault(source.pitch, MIN_PITCH, MAX_PITCH, 1.0f);
            parameters.left_gain = gains.left;
            parameters.right_gain = gains.right;
            parameters.is_looping = source.loop;
            parameters.priority = std::clamp(source.priority, MIN_PRIORITY, MAX_PRIORITY);
            return parameters;
        }
    }

    AudioScene::AudioScene() = default;

    AudioScene::~AudioScene()
    {
        for (Row& row : this->rows)
        {
            this->StopRow(row);
        }
    }

    void AudioScene::Synchronize(Scene& scene, AudioOutput& output)
    {
        const AudioListenerSearch listeners = SearchAudioListeners(scene, this->walk_stack);
        const bool has_listener = listeners.count > 0;

        uint32_t count = 0;
        bool has_enabled_source = false;
        scene.ForEach<AudioSource>([&](Entity entity) {
            const uint32_t pick_id = entity.GetPickId();
            uint32_t index = count;
            while (index < this->rows.size() && this->rows[index].pick_id != pick_id)
            {
                ++index;
            }
            if (index == this->rows.size())
            {
                this->rows.push_back(Row{.pick_id = pick_id});
            }
            if (index != count)
            {
                std::swap(this->rows[count], this->rows[index]);
            }
            Row& row = this->rows[count];
            row.is_enabled = entity.Read<AudioSource>().enabled && IsActiveInHierarchy(scene, entity);
            has_enabled_source = has_enabled_source || row.is_enabled;
            if (!row.is_enabled)
            {
                this->StopRow(row);
            }
            ++count;
        });
        // 後ろに残った行は、部品かエンティティが無くなったもの。
        for (size_t index = count; index < this->rows.size(); ++index)
        {
            this->StopRow(this->rows[index]);
        }
        this->rows.resize(count);
        // 声を作るのは、止める声を全部消したあと。先に作ると、同じフレームで消える声も上限に数えられ、
        // 空きがあるのに断られる。
        uint32_t row_index = 0;
        scene.ForEach<AudioSource>([&](Entity entity) {
            Row& row = this->rows[row_index++];
            this->SynchronizeRow(row, entity.Read<AudioSource>(), row.is_enabled, has_listener, output);
        });
        this->is_holding = false;

        // 鳴らすものが無いシーンでは、Audio Listener の数を気にしなくてよい。
        const bool lacks_listener = has_enabled_source && listeners.count == 0;
        const bool has_many_listeners = has_enabled_source && listeners.count > 1;
        if (lacks_listener && !this->has_warned_no_listener)
        {
            LogWarning(LOG_CATEGORY, "有効な Audio Listener が無い。音は出ない。");
        }
        if (has_many_listeners && !this->has_warned_many_listeners)
        {
            LogWarning(LOG_CATEGORY, "有効な Audio Listener が 2 つ以上ある。Hierarchy で最初のものを使う。");
        }
        // 状態が直るまで、同じ警告をくり返さない。
        this->has_warned_no_listener = this->has_warned_no_listener ? listeners.count == 0 : lacks_listener;
        this->has_warned_many_listeners = this->has_warned_many_listeners ? listeners.count > 1 : has_many_listeners;
    }

    void AudioScene::SynchronizeRow(Row& row, const AudioSource& source, bool is_enabled, bool has_listener,
                                    AudioOutput& output)
    {
        if (!is_enabled)
        {
            this->StopRow(row);
            row.was_enabled = false;
            return;
        }
        if (this->engine == nullptr)
        {
            this->engine = output.GetOrCreateEngine();
        }
        if (!row.was_enabled)
        {
            row.was_enabled = true;
            if (source.play_on_awake && source.audio_clip != AssetRef{})
            {
                row.clip = source.audio_clip;
                row.state = RowState::Loading;
            }
        }
        else if (row.state != RowState::Stopped && row.clip != source.audio_clip)
        {
            // 新しい音は、自動では鳴らさない。
            this->StopRow(row);
        }

        if (row.state == RowState::Loading)
        {
            IAudioClipProvider* provider = GetAudioClipProvider();
            AudioClipLookup lookup = provider != nullptr ? provider->Find(row.clip) : AudioClipLookup{};
            if (lookup.state == AudioClipState::Ready && lookup.clip != nullptr)
            {
                this->StartVoice(row, source, std::move(lookup.clip), has_listener);
            }
            else if (lookup.state != AudioClipState::Loading)
            {
                row.state = RowState::Stopped;
            }
            return;
        }
        if (row.state == RowState::Playing)
        {
            this->engine->SetVoiceParameters(row.voice, MakeParameters(source, row.channel_count, has_listener));
            if (this->is_holding)
            {
                this->engine->SetVoicePaused(row.voice, false);
            }
        }
    }

    void AudioScene::StartVoice(Row& row, const AudioSource& source, std::shared_ptr<const Audio::AudioClipData> clip,
                                bool has_listener)
    {
        row.state = RowState::Stopped;
        row.channel_count = clip->GetChannelCount();
        Audio::VoiceDesc desc;
        desc.parameters = MakeParameters(source, clip->GetChannelCount(), has_listener);
        if (desc.parameters.pitch < 0.0f)
        {
            // 位置 0 から逆に進むと、すぐ終わる。くり返すときだけ、終わりから鳴る。
            // 少しずつ読む音は逆に鳴らせない。その警告を AudioEngine に出させるために、声は作る。
            if (!source.loop && !clip->IsStreaming())
            {
                return;
            }
            desc.start_position_seconds = clip->GetLengthSeconds();
        }
        desc.clip = std::move(clip);
        // 断られたら、鳴らなかったものとして扱う。空きができても、自動では鳴り始めない。
        if (const auto voice = this->engine->CreateVoice(desc); voice.has_value())
        {
            row.voice = *voice;
            row.state = RowState::Playing;
        }
    }

    void AudioScene::StopRow(Row& row)
    {
        if (row.state == RowState::Playing)
        {
            this->engine->DestroyVoice(row.voice);
        }
        row.state = RowState::Stopped;
        row.voice = Audio::VoiceId{};
    }

    void AudioScene::HoldVoices()
    {
        if (this->is_holding)
        {
            return;
        }
        this->is_holding = true;
        for (const Row& row : this->rows)
        {
            if (row.state == RowState::Playing)
            {
                this->engine->SetVoicePaused(row.voice, true);
            }
        }
    }

    void AudioScene::CollectFinishedVoices()
    {
        for (Row& row : this->rows)
        {
            if (row.state == RowState::Playing && this->engine->GetVoiceStatus(row.voice).is_finished)
            {
                this->StopRow(row);
            }
        }
    }

    std::optional<Audio::VoiceId> AudioScene::FindVoice(Entity source) const
    {
        const uint32_t pick_id = source.GetPickId();
        for (const Row& row : this->rows)
        {
            if (row.pick_id == pick_id)
            {
                return row.state == RowState::Playing ? std::optional(row.voice) : std::nullopt;
            }
        }
        return std::nullopt;
    }
}
