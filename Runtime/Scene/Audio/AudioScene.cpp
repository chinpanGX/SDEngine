#include "pch.h"
#include "Scene/Audio/AudioScene.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Audio/AudioClipData.h"
#include "Audio/AudioEngine.h"
#include "Core/Log.h"
#include "Scene/Audio/AudioClipProvider.h"
#include "Scene/Audio/AudioPose.h"
#include "Scene/Audio/AudioListener.h"
#include "Scene/Audio/AudioOutput.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/Hierarchy.h"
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
        // 大きな値どうしの積が無限大になると、AudioEngine が止まる。16 bit の最小の値も、この倍率で 1
        // を超えて切られるので、ここで切っても聞こえる音は変わらない。
        constexpr double MAX_VOICE_VOLUME = 1'000'000.0;
        // 1 秒に読む標本の数の上限。Unity で測った値。これより速いと、少しずつ読む音の読み込みも間に合わない。
        constexpr double MAX_SAMPLES_PER_SECOND = 1'000'000.0;

        // std::clamp は NaN をそのまま返し、AudioEngine が止まる。先に既定値に替える。無限大は、端に収まる。
        float ClampOrDefault(float value, float low, float high, float default_value)
        {
            return std::isnan(value) ? default_value : std::clamp(value, low, high);
        }

        // 重ねた音の音量と、全体の音量。上は限らない。
        double ToGain(float volume)
        {
            return std::isfinite(volume) ? static_cast<double>(std::max(volume, 0.0f)) : 1.0;
        }
    }

    AudioScene::AudioScene(Scene& owner) : scene(&owner)
    {
    }

    AudioScene::~AudioScene()
    {
        for (Row& row : this->rows)
        {
            this->StopRow(row);
        }
    }

    AudioClipLookup AudioScene::LookUp(const AssetRef& clip)
    {
        IAudioClipProvider* provider = GetAudioClipProvider();
        return provider != nullptr && clip != AssetRef{} ? provider->Find(clip) : AudioClipLookup{};
    }

    Audio::VoiceParameters AudioScene::MakeParameters(const AudioSource& source, uint32_t channel_count,
                                                      uint32_t sample_rate, bool has_listener, const Shot* shot,
                                                      const AudioSpatialState& spatial, uint32_t group_id) const
    {
        const AudioVoiceGains gains = ComputeVoiceGains(source, channel_count, spatial);
        const double volume = static_cast<double>(ClampOrDefault(source.volume, MIN_VOLUME, MAX_VOLUME, 1.0f)) *
                              ToGain(this->global_volume) * (shot != nullptr ? ToGain(shot->volume) : 1.0);
        Audio::VoiceParameters parameters;
        parameters.volume = source.mute || !has_listener || this->is_output_muted
                                ? 0.0f
                                : static_cast<float>(std::min(volume, MAX_VOICE_VOLUME));
        const double pitch = static_cast<double>(ClampOrDefault(source.pitch, MIN_PITCH, MAX_PITCH, 1.0f)) *
                             static_cast<double>(spatial.pitch);
        const double max_pitch = MAX_SAMPLES_PER_SECOND / static_cast<double>(sample_rate);
        parameters.pitch = static_cast<float>(std::clamp(pitch, -max_pitch, max_pitch));
        parameters.left_gain = gains.left;
        parameters.right_gain = gains.right;
        parameters.left_to_right_gain = gains.left_to_right;
        parameters.right_to_left_gain = gains.right_to_left;
        parameters.is_looping = shot == nullptr && source.loop;
        parameters.priority = std::clamp(source.priority, MIN_PRIORITY, MAX_PRIORITY);
        parameters.group_id = group_id;
        return parameters;
    }

    void AudioScene::Synchronize(Scene& target, AudioOutput& output, const FrameTime& time)
    {
        const AudioListenerSearch listeners = SearchAudioListeners(target, this->walk_stack);
        const bool has_listener = listeners.count > 0;
        this->is_output_muted = output.IsMuted();
        this->listener_pose =
            listeners.first.has_value() ? GetAudioListenerPose(target, *listeners.first) : AudioListenerPose{};
        const uint32_t pick_id_of_listener = listeners.first.has_value() ? listeners.first->GetPickId() : 0;
        // 別の Audio Listener との位置の差を、速さにしない。
        if (pick_id_of_listener != this->listener_pick_id)
        {
            this->listener_velocity.Reset();
            this->listener_pick_id = pick_id_of_listener;
        }
        this->listener_velocity.Update(this->listener_pose.position, time.delta_seconds);

        uint32_t count = 0;
        bool has_enabled_source = false;
        target.ForEach<AudioSource>([&](Entity entity) {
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
            const AudioSource& source = entity.Read<AudioSource>();
            row.is_enabled = source.enabled && IsActiveInHierarchy(target, entity);
            has_enabled_source = has_enabled_source || row.is_enabled;
            this->RefreshRow(row, source, row.is_enabled);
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
        target.ForEach<AudioSource>([&](Entity entity) {
            Row& row = this->rows[row_index++];
            this->SynchronizeRow(row, target, entity, has_listener, output, time);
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

    void AudioScene::SynchronizeRow(Row& row, Scene& target, Entity entity, bool has_listener, AudioOutput& output,
                                    const FrameTime& time)
    {
        if (!row.is_enabled)
        {
            // 有効に戻るまでに動いた分を、1 フレームの速さにしない。
            row.velocity.Reset();
            return;
        }
        const AudioSource& source = entity.Read<AudioSource>();
        row.group_id = output.GetMixers().FindGroupId(source.output);
        // 位置を見ない音でも、速さは更新する。Spatial Blend を 0 から上げたフレームに、古い位置との差を使わないため。
        const Vector3 position = GetAudioSourcePosition(target, entity);
        UpdateSourceVelocity(target, entity, position, time.delta_seconds, row.velocity);
        row.spatial = source.spatial_blend != 0.0f ? ComputeAudioSpatialState(source, this->listener_pose, position,
                                                                              this->listener_velocity, row.velocity)
                                                   : AudioSpatialState{};
        if (this->engine == nullptr)
        {
            this->engine = output.GetOrCreateEngine();
        }
        row.has_seek = false;

        // 止め置きのあいだも、待ちの時間は進む。
        if (row.state == RowState::Waiting || (row.state == RowState::Paused && row.has_wait))
        {
            if (row.is_wait_fresh)
            {
                row.is_wait_fresh = false;
            }
            else if (!this->is_globally_paused)
            {
                row.wait_seconds -= static_cast<double>(time.unscaled_delta_seconds);
            }
            if (row.state == RowState::Waiting && row.wait_seconds <= 0.0)
            {
                row.state = RowState::Playing;
            }
        }

        const bool is_started = row.state == RowState::Playing || (row.state == RowState::Paused && !row.has_wait);
        if (is_started && !row.voice.IsValid())
        {
            AudioClipLookup lookup = LookUp(row.clip);
            if (lookup.state == AudioClipState::Ready && lookup.clip != nullptr)
            {
                this->StartVoice(row, source, std::move(lookup.clip), has_listener);
            }
            else if (lookup.state != AudioClipState::Loading)
            {
                if (row.destroys_entity)
                {
                    LogWarning(LOG_CATEGORY, "PlayClipAtPoint: 音を読めなかった。エンティティを消す。");
                }
                this->StopBody(row);
            }
        }
        if (row.voice.IsValid())
        {
            this->engine->SetVoiceParameters(row.voice,
                                             this->MakeParameters(source, row.channel_count, row.sample_rate,
                                                                  has_listener, nullptr, row.spatial, row.group_id));
            this->engine->SetVoicePaused(row.voice, row.state == RowState::Paused || this->is_globally_paused);
        }
        this->SynchronizeShots(row, source, has_listener);
    }

    void AudioScene::SynchronizeShots(Row& row, const AudioSource& source, bool has_listener)
    {
        const bool is_paused = row.is_held || this->is_globally_paused;
        for (size_t index = 0; index < row.shots.size();)
        {
            Shot& shot = row.shots[index];
            if (!shot.voice.IsValid())
            {
                AudioClipLookup lookup = LookUp(shot.clip);
                if (lookup.state == AudioClipState::Loading)
                {
                    ++index;
                    continue;
                }
                if (lookup.state == AudioClipState::Ready && lookup.clip != nullptr)
                {
                    shot.channel_count = lookup.clip->GetChannelCount();
                    shot.sample_rate = lookup.clip->GetSampleRate();
                    Audio::VoiceDesc desc;
                    desc.parameters = this->MakeParameters(source, shot.channel_count, shot.sample_rate, has_listener,
                                                           &shot, row.spatial, row.group_id);
                    desc.is_paused = is_paused;
                    desc.clip = std::move(lookup.clip);
                    if (const auto voice = this->engine->CreateVoice(desc); voice.has_value())
                    {
                        shot.voice = *voice;
                    }
                }
                // 読めなかった音と、断られた音は、鳴らなかったものとして捨てる。順番は要らない。
                if (!shot.voice.IsValid())
                {
                    shot = row.shots.back();
                    row.shots.pop_back();
                    continue;
                }
            }
            this->engine->SetVoiceParameters(shot.voice,
                                             this->MakeParameters(source, shot.channel_count, shot.sample_rate,
                                                                  has_listener, &shot, row.spatial, row.group_id));
            this->engine->SetVoicePaused(shot.voice, is_paused);
            ++index;
        }
    }

    void AudioScene::StartVoice(Row& row, const AudioSource& source, std::shared_ptr<const Audio::AudioClipData> clip,
                                bool has_listener)
    {
        row.channel_count = clip->GetChannelCount();
        row.sample_rate = clip->GetSampleRate();
        row.length_seconds = clip->GetLengthSeconds();
        Audio::VoiceDesc desc;
        desc.parameters = this->MakeParameters(source, row.channel_count, row.sample_rate, has_listener, nullptr,
                                               row.spatial, row.group_id);
        desc.is_paused = row.state == RowState::Paused || this->is_globally_paused;
        if (static_cast<double>(row.start_seconds) >= row.length_seconds && row.start_seconds > 0.0f)
        {
            // 読み待ちのあいだに書いた位置は、ここで初めて長さと比べられる。
            LogWarning(LOG_CATEGORY, "再生の位置が、音の長さ以上。初めから鳴らす。");
            row.start_seconds = 0.0f;
        }
        if (row.start_seconds > 0.0f)
        {
            desc.start_position_seconds = static_cast<double>(row.start_seconds);
        }
        // 部品の値で決める。Doppler の倍率が 0 のフレームでも、次のフレームから逆に鳴る。
        else if (source.pitch < 0.0f)
        {
            // 位置 0 から逆に進むと、すぐ終わる。くり返すときだけ、終わりから鳴る。
            // 少しずつ読む音は逆に鳴らせない。その警告を AudioEngine に出させるために、声は作る。
            if (!source.loop && !clip->IsStreaming())
            {
                this->StopBody(row);
                return;
            }
            desc.start_position_seconds = row.length_seconds;
        }
        desc.clip = std::move(clip);
        // 断られたら、鳴らなかったものとして扱う。空きができても、自動では鳴り始めない。
        if (const auto voice = this->engine->CreateVoice(desc); voice.has_value())
        {
            row.voice = *voice;
        }
        else
        {
            this->StopBody(row);
        }
    }

    void AudioScene::DestroyVoice(Audio::VoiceId& voice)
    {
        if (voice.IsValid())
        {
            this->engine->DestroyVoice(voice);
        }
        voice = Audio::VoiceId{};
    }

    void AudioScene::StopBody(Row& row)
    {
        this->DestroyVoice(row.voice);
        row.state = RowState::Stopped;
        row.start_seconds = 0.0f;
        row.wait_seconds = 0.0;
        row.has_wait = false;
        row.is_wait_fresh = false;
        row.has_seek = false;
    }

    void AudioScene::StopRow(Row& row)
    {
        this->StopBody(row);
        for (Shot& shot : row.shots)
        {
            this->DestroyVoice(shot.voice);
        }
        row.shots.clear();
        row.is_held = false;
    }

    void AudioScene::HoldVoices()
    {
        if (this->is_holding)
        {
            return;
        }
        this->is_holding = true;
        // 止めているあいだの動きを、再開したフレームの速さにしない。
        this->listener_velocity.Reset();
        for (Row& row : this->rows)
        {
            row.velocity.Reset();
            if (row.voice.IsValid())
            {
                this->engine->SetVoicePaused(row.voice, true);
            }
            for (const Shot& shot : row.shots)
            {
                if (shot.voice.IsValid())
                {
                    this->engine->SetVoicePaused(shot.voice, true);
                }
            }
        }
    }

    void AudioScene::CollectFinishedVoices()
    {
        for (Row& row : this->rows)
        {
            if (row.voice.IsValid() && this->engine->GetVoiceStatus(row.voice).is_finished)
            {
                this->StopBody(row);
            }
            for (size_t index = 0; index < row.shots.size();)
            {
                Shot& shot = row.shots[index];
                if (shot.voice.IsValid() && this->engine->GetVoiceStatus(shot.voice).is_finished)
                {
                    this->DestroyVoice(shot.voice);
                    shot = row.shots.back();
                    row.shots.pop_back();
                }
                else
                {
                    ++index;
                }
            }
        }
    }

    const AudioScene::Row* AudioScene::FindRow(uint32_t pick_id) const
    {
        for (const Row& row : this->rows)
        {
            if (row.pick_id == pick_id)
            {
                return &row;
            }
        }
        return nullptr;
    }

    std::optional<Audio::VoiceId> AudioScene::FindVoice(Entity source) const
    {
        const Row* row = this->FindRow(source.GetPickId());
        return row != nullptr && row->voice.IsValid() ? std::optional(row->voice) : std::nullopt;
    }
}
