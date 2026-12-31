#include "pch.h"
#include "Scene/Audio/AudioScene.h"

#include <cmath>
#include <format>
#include <string>

#include "Asset/PrefabExpander.h"
#include "Audio/AudioClipData.h"
#include "Audio/AudioEngine.h"
#include "Core/Log.h"
#include "Scene/Audio/AudioClipProvider.h"
#include "Scene/Audio/AudioListener.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Audio";
        constexpr std::string_view CLIP_ENTITY_NAME = "One shot audio";
        // Prefab の実体の番号（EntityCommandBuffer）と重ならない範囲。GUID は、この値と通し番号から作る。
        constexpr uint64_t CLIP_AT_POINT_FILE_ID_BASE = 0x5344'4155'444f'0000;

        void Warn(std::string_view function, std::string_view reason)
        {
            LogWarning(LOG_CATEGORY, std::format("{}: {}。何もしない。", function, reason));
        }

        void Warn(std::string_view function, std::string_view reason, Entity source)
        {
            const std::string_view name =
                source.Has<EntityInfo>() ? std::string_view(source.Read<EntityInfo>().name) : std::string_view();
            LogWarning(LOG_CATEGORY, std::format("{}: {}。何もしない（{}）。", function, reason, name));
        }
    }

    void AudioScene::RefreshRow(Row& row, const AudioSource& source, bool is_enabled)
    {
        if (!is_enabled)
        {
            // 有効に戻しても、待ちと重ねた音は戻らない。
            this->StopRow(row);
            row.was_enabled = false;
            return;
        }
        if (!row.was_enabled)
        {
            row.was_enabled = true;
            // 読めない音を鳴っていると数えると、同じフレームの IsPlaying が、行を作る前と後で食い違う。
            // 自分で消えるエンティティは、読めない音でも始める。警告を出してから消すため。
            if (source.play_on_awake && source.audio_clip != AssetRef{} &&
                (row.destroys_entity || LookUp(source.audio_clip).state != AudioClipState::Failed))
            {
                this->BeginBody(row, source, RowState::Playing, 0.0f);
            }
        }
        else if (row.clip != source.audio_clip)
        {
            // 新しい音は、自動では鳴らさない。前の音に書いた位置も、新しい音には使わない。重ねた音は残す。
            this->StopBody(row);
        }
    }

    void AudioScene::BeginBody(Row& row, const AudioSource& source, RowState state, float start_seconds)
    {
        this->StopBody(row);
        row.clip = source.audio_clip;
        row.state = state;
        row.start_seconds = start_seconds;
    }

    void AudioScene::ResumeRow(Row& row)
    {
        row.is_held = false;
        if (row.state != RowState::Paused)
        {
            return;
        }
        if (row.has_wait)
        {
            // 止め置きのあいだに待ちが過ぎていれば、すぐ鳴らす。
            row.has_wait = false;
            row.state = row.wait_seconds > 0.0 ? RowState::Waiting : RowState::Playing;
            return;
        }
        row.state = RowState::Playing;
        // 止めた位置を、声に渡るまで読めるようにする。
        row.has_seek = row.voice.IsValid();
    }

    AudioScene::Row* AudioScene::PrepareRow(Entity source, std::string_view function)
    {
        if (!source.IsValid() || !source.Has<AudioSource>())
        {
            Warn(function, "消したエンティティか、Audio Source が無い");
            return nullptr;
        }
        const uint32_t pick_id = source.GetPickId();
        size_t index = 0;
        while (index < this->rows.size() && this->rows[index].pick_id != pick_id)
        {
            ++index;
        }
        if (index == this->rows.size())
        {
            // このフレームにできたエンティティ。並びは、次の Synchronize が部品の順に直す。
            this->rows.push_back(Row{.pick_id = pick_id});
        }
        Row& row = this->rows[index];
        // フレームの終わりを待たずに、部品の今の値に合わせる。直前に替えた音や、最初のフレームの
        // Play On Awake が、呼んだ関数より後に効かないようにする。
        const AudioSource& value = source.Read<AudioSource>();
        this->RefreshRow(row, value, value.enabled && IsActiveInHierarchy(*this->scene, source));
        if (!row.was_enabled)
        {
            Warn(function, "無効な Audio Source", source);
            return nullptr;
        }
        return &row;
    }

    AudioScene::Row* AudioScene::PrepareControl(Entity source, std::string_view function)
    {
        Row* row = this->PrepareRow(source, function);
        if (row != nullptr && row->shots.empty() && source.Read<AudioSource>().audio_clip == AssetRef{})
        {
            Warn(function, "Audio Clip が空", source);
            return nullptr;
        }
        return row;
    }

    void AudioScene::StartBody(Row& row, Entity source, std::string_view function, float delay_seconds)
    {
        if (row.state == RowState::Paused)
        {
            this->ResumeRow(row);
            return;
        }
        const AudioSource& value = source.Read<AudioSource>();
        if (LookUp(value.audio_clip).state == AudioClipState::Failed)
        {
            Warn(function, "Audio Clip が空か、読めない", source);
            return;
        }
        row.is_held = false;
        // 止まっているときに書いた位置だけを使う。鳴っているときと待ちで書いた位置は捨てる。
        const float start_seconds = row.state == RowState::Stopped ? row.start_seconds : 0.0f;
        const bool waits = std::isfinite(delay_seconds) && delay_seconds > 0.0f;
        this->BeginBody(row, value, waits ? RowState::Waiting : RowState::Playing, start_seconds);
        if (waits)
        {
            row.wait_seconds = static_cast<double>(delay_seconds);
            row.is_wait_fresh = true;
        }
    }

    void AudioScene::Play(Entity source)
    {
        if (Row* row = this->PrepareRow(source, "Play"); row != nullptr)
        {
            this->StartBody(*row, source, "Play", 0.0f);
        }
    }

    void AudioScene::PlayDelayed(Entity source, float delay_seconds)
    {
        if (Row* row = this->PrepareRow(source, "PlayDelayed"); row != nullptr)
        {
            this->StartBody(*row, source, "PlayDelayed", delay_seconds);
        }
    }

    void AudioScene::Pause(Entity source)
    {
        Row* row = this->PrepareControl(source, "Pause");
        if (row == nullptr)
        {
            return;
        }
        row->is_held = true;
        if (row->state == RowState::Playing)
        {
            if (row->voice.IsValid() && !row->has_seek)
            {
                row->start_seconds = static_cast<float>(this->engine->GetVoiceStatus(row->voice).position_seconds);
            }
            row->state = RowState::Paused;
            row->has_wait = false;
        }
        else if (row->state == RowState::Waiting)
        {
            row->state = RowState::Paused;
            row->has_wait = true;
        }
    }

    void AudioScene::UnPause(Entity source)
    {
        if (Row* row = this->PrepareControl(source, "UnPause"); row != nullptr)
        {
            this->ResumeRow(*row);
        }
    }

    void AudioScene::Stop(Entity source)
    {
        if (Row* row = this->PrepareControl(source, "Stop"); row != nullptr)
        {
            this->StopRow(*row);
        }
    }

    void AudioScene::PlayOneShot(Entity source, const AssetRef& clip, float volume)
    {
        Row* row = this->PrepareRow(source, "PlayOneShot");
        if (row == nullptr)
        {
            return;
        }
        if (LookUp(clip).state == AudioClipState::Failed)
        {
            Warn("PlayOneShot", "Audio Clip が空か、読めない", source);
            return;
        }
        this->ResumeRow(*row);
        row->shots.push_back(Shot{.clip = clip, .volume = volume});
    }

    void AudioScene::PlayClipAtPoint(const AssetRef& clip, const Vector3& position, float volume)
    {
        if (LookUp(clip).state == AudioClipState::Failed)
        {
            Warn("PlayClipAtPoint", "Audio Clip が空か、読めない");
            return;
        }
        this->pending_clips.push_back(PendingClip{.clip = clip, .position = position, .volume = volume});
    }

    bool AudioScene::IsPlaying(Entity source) const
    {
        if (this->is_globally_paused || !source.IsValid() || !source.Has<AudioSource>())
        {
            return false;
        }
        const AudioSource& value = source.Read<AudioSource>();
        if (!value.enabled || !IsActiveInHierarchy(*this->scene, source))
        {
            return false;
        }
        const Row* row = this->FindRow(source.GetPickId());
        if (row == nullptr || !row->was_enabled)
        {
            // まだ行に写していない Play On Awake。
            return value.play_on_awake && LookUp(value.audio_clip).state != AudioClipState::Failed;
        }
        // 音を替えたあとは、本体は止まったものとして読む。
        const bool is_body_playing =
            row->clip == value.audio_clip && (row->state == RowState::Waiting || row->state == RowState::Playing);
        return is_body_playing || (!row->is_held && !row->shots.empty());
    }

    float AudioScene::GetTime(Entity source) const
    {
        if (!source.IsValid() || !source.Has<AudioSource>())
        {
            return 0.0f;
        }
        const AudioSource& value = source.Read<AudioSource>();
        const Row* row = this->FindRow(source.GetPickId());
        const bool is_current = row != nullptr && row->was_enabled && row->state != RowState::Stopped &&
                                row->clip == value.audio_clip && value.enabled &&
                                IsActiveInHierarchy(*this->scene, source);
        if (!is_current)
        {
            return 0.0f;
        }
        if (row->state == RowState::Playing && row->voice.IsValid() && !row->has_seek)
        {
            return static_cast<float>(this->engine->GetVoiceStatus(row->voice).position_seconds);
        }
        return row->start_seconds;
    }

    void AudioScene::SetTime(Entity source, float seconds)
    {
        Row* row = this->PrepareRow(source, "SetTime");
        if (row == nullptr)
        {
            return;
        }
        if (!std::isfinite(seconds) || seconds < 0.0f)
        {
            Warn("SetTime", "再生の位置が、負か、有限でない", source);
            return;
        }
        const AudioSource& value = source.Read<AudioSource>();
        const AudioClipLookup lookup = LookUp(value.audio_clip);
        if (lookup.state == AudioClipState::Failed)
        {
            Warn("SetTime", "Audio Clip が空か、読めない", source);
            return;
        }
        // 声があれば、その声が使っている音の長さと比べる。読み待ちの音は、声を作るときに比べる。
        const bool has_voice = row->voice.IsValid();
        const bool has_length = has_voice || lookup.clip != nullptr;
        const double length_seconds = has_voice    ? row->length_seconds
                                      : has_length ? lookup.clip->GetLengthSeconds()
                                                   : 0.0;
        if (has_length && static_cast<double>(seconds) >= length_seconds)
        {
            Warn("SetTime", "再生の位置が、音の長さ以上", source);
            return;
        }
        if (row->state == RowState::Stopped)
        {
            // 音を替えたら、この位置を捨てられるようにする。
            row->clip = value.audio_clip;
        }
        row->start_seconds = seconds;
        if (has_voice)
        {
            this->engine->SetVoicePosition(row->voice, static_cast<double>(seconds));
            row->has_seek = true;
        }
    }

    float AudioScene::GetGlobalVolume() const noexcept
    {
        return this->global_volume;
    }

    void AudioScene::SetGlobalVolume(float volume) noexcept
    {
        this->global_volume = volume;
    }

    bool AudioScene::IsGloballyPaused() const noexcept
    {
        return this->is_globally_paused;
    }

    void AudioScene::SetGloballyPaused(bool paused) noexcept
    {
        this->is_globally_paused = paused;
    }

    void AudioScene::CreateClipEntities(Scene& target)
    {
        for (const PendingClip& pending : this->pending_clips)
        {
            const Guid guid =
                Asset::PrefabEntityGuid(static_cast<int64_t>(CLIP_AT_POINT_FILE_ID_BASE + this->next_clip_serial), 0);
            // 断られても番号は進める。次の音は作れる。
            ++this->next_clip_serial;
            const auto created = target.CreateEntity(guid);
            if (!created.has_value())
            {
                Warn("PlayClipAtPoint", "同じ GUID のエンティティがある");
                continue;
            }
            created->Add(EntityInfo{.name = std::string(CLIP_ENTITY_NAME)});
            created->Add(Transform{.local_position = pending.position});
            created->Add(AudioSource{.audio_clip = pending.clip, .volume = pending.volume, .spatial_blend = 1.0f});
            // 前が無効だった行として作る。Play On Awake の道で、このフレームから鳴る。
            this->rows.push_back(Row{.pick_id = created->GetPickId(), .destroys_entity = true});
        }
        this->pending_clips.clear();
    }

    void AudioScene::DestroyFinishedClipEntities(Scene& target)
    {
        for (Row& row : this->rows)
        {
            if (!row.destroys_entity || row.state != RowState::Stopped)
            {
                continue;
            }
            // 行は、次の Synchronize が片付ける。
            row.destroys_entity = false;
            if (const std::optional<Entity> entity = target.FindEntityByPickId(row.pick_id); entity.has_value())
            {
                target.DestroyEntity(*entity);
            }
        }
    }
}
