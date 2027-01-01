#include "pch.h"
#include "Audio/AudioEngine.h"

#include "Core/Assert.h"
#include "Core/Log.h"
#include "Core/Thread.h"

namespace SDEngine::Audio
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Audio";
        // 混ぜたフレームの数がこの時間進まなければ、装置が止まったとみなす。
        // 装置に 1 回で渡す長さ（10 ms）の 50 倍なので、ふつうの遅れでは超えない。
        constexpr double DEVICE_STALL_SECONDS = 0.5;
        // 開き直す間隔。OS の自動の切り替えを先に終わらせる。
        constexpr double DEVICE_REOPEN_SECONDS = 2.0;

        void CheckParameters(const VoiceParameters& parameters)
        {
            Check(std::isfinite(parameters.volume) && std::isfinite(parameters.pitch) &&
                      std::isfinite(parameters.left_gain) && std::isfinite(parameters.right_gain) &&
                      std::isfinite(parameters.left_to_right_gain) && std::isfinite(parameters.right_to_left_gain),
                  "The parameters of a voice must be finite numbers");
            Check(parameters.volume >= 0.0f, "The volume of a voice must not be negative");
        }

        // 声を比べるときの大きさ。倍率は 4 つとも 2 乗の和で見る。
        // 左右に振っても順が変わらず、距離で小さくなった分だけが効く。
        [[nodiscard]] float GetLoudness(const VoiceParameters& parameters) noexcept
        {
            return parameters.volume * std::sqrt(parameters.left_gain * parameters.left_gain +
                                                 parameters.right_gain * parameters.right_gain +
                                                 parameters.left_to_right_gain * parameters.left_to_right_gain +
                                                 parameters.right_to_left_gain * parameters.right_to_left_gain);
        }
    }

    AudioEngine::AudioEngine(AudioEngineDesc desc)
        : device(std::move(desc.device)), voices(MAX_VOICES), slots(MAX_VOICE_SLOTS),
          mix_state(std::make_unique<MixState>()), published_states(std::make_unique<TripleBuffer<MixState>>()),
          mixer(std::make_unique<VoiceMixer>())
    {
        // 鳴らしているあいだに確保しないよう、要る分を先に取る。番号の小さいものから使う。
        this->free_voices.reserve(MAX_VOICES);
        for (uint32_t index = MAX_VOICES; index > 0; --index)
        {
            this->free_voices.push_back(index - 1);
        }
        this->free_slots.reserve(MAX_VOICE_SLOTS);
        for (uint32_t slot = MAX_VOICE_SLOTS; slot > 0; --slot)
        {
            this->free_slots.push_back(slot - 1);
        }
        this->candidates.reserve(MAX_VOICES);
        // 捨てるのを待っているものの分も取る。
        this->effects.reserve(static_cast<size_t>(MAX_MIXER_EFFECTS) * 2);
    }

    AudioEngine::~AudioEngine()
    {
        // 開く処理は途中で止められないので、終わりを待つ。待たずに閉じると、閉じたあとに開く。
        if (this->open_thread.joinable())
        {
            this->open_thread.join();
        }
        // 音のスレッドが波形を読み終えてから、メンバを捨てる。
        if (this->device != nullptr)
        {
            this->device->Close();
        }
        // 読むコルーチンは、スケジューラが次に再開したときに終わる。入れ物は、コルーチンが手放すまで生きる。
        for (SlotRecord& record : this->slots)
        {
            record.stop_source.request_stop();
        }
    }

    void AudioEngine::OpenDevice()
    {
        if (this->device == nullptr || this->is_open_requested)
        {
            return;
        }
        this->is_open_requested = true;
        this->seen_device_frame_count = this->device_frame_count.load(std::memory_order_acquire);
        this->StartOpeningDevice(false);
    }

    bool AudioEngine::IsOpeningDevice() const noexcept
    {
        return this->is_opening && !this->is_open_finished.load(std::memory_order_acquire);
    }

    void AudioEngine::StartOpeningDevice(bool closes_first)
    {
        this->seconds_since_open = 0.0;
        this->is_opening = true;
        this->has_mixed_while_opening = false;
        this->is_open_finished.store(false, std::memory_order_release);
        // 開く処理も閉じる処理も、メインスレッドを数百 ms 止めるので、別のスレッドで行う。
        this->open_thread = StartThread("SD audio open", [this, closes_first](std::stop_token) {
            if (closes_first)
            {
                this->device->Close();
            }
            this->open_result =
                this->device->Open([this](std::span<float> interleaved) { this->OnDeviceRender(interleaved); });
            this->is_open_finished.store(true, std::memory_order_release);
        });
    }

    void AudioEngine::FinishOpeningDevice()
    {
        this->open_thread.join();
        this->is_opening = false;
        // 開いているあいだは、止まったかどうかを見ていない。ここから数え直す。
        this->stalled_seconds = 0.0;
        // 開き直しの失敗では、警告を重ねない。
        if (!this->open_result.has_value() && !this->is_device_lost)
        {
            this->is_device_lost = true;
            LogWarning(LOG_CATEGORY,
                       std::format("The audio device could not be opened ({}). Playback continues without sound.",
                                   this->open_result.error()));
        }
    }

    void AudioEngine::OnDeviceRender(std::span<float> interleaved) noexcept
    {
        if (this->is_mixer_busy.test_and_set(std::memory_order_acquire))
        {
            // メインスレッドが位置を進めている。待たずに、この回は無音を返す。
            std::ranges::fill(interleaved, 0.0f);
            return;
        }
        const MixState& state = this->published_states->Read();
        this->mixer->Mix(state, interleaved);
        this->mixed_serial.store(state.serial, std::memory_order_release);
        this->is_mixer_busy.clear(std::memory_order_release);
        this->device_frame_count.fetch_add(static_cast<uint64_t>(interleaved.size()) / OUTPUT_CHANNEL_COUNT,
                                           std::memory_order_release);
    }

    AudioEngine::VoiceRecord& AudioEngine::GetRecord(VoiceId voice)
    {
        Check(voice.IsValid() && voice.index < MAX_VOICES, "The voice does not exist");
        VoiceRecord& record = this->voices[voice.index];
        Check(record.is_used && record.generation == voice.generation, "The voice was destroyed");
        return record;
    }

    const AudioEngine::VoiceRecord& AudioEngine::GetRecord(VoiceId voice) const
    {
        Check(voice.IsValid() && voice.index < MAX_VOICES, "The voice does not exist");
        const VoiceRecord& record = this->voices[voice.index];
        Check(record.is_used && record.generation == voice.generation, "The voice was destroyed");
        return record;
    }

    Result<VoiceId, AudioError> AudioEngine::CreateVoice(const VoiceDesc& desc)
    {
        Check(desc.clip != nullptr, "A voice needs an audio clip");
        CheckParameters(desc.parameters);
        Check(std::isfinite(desc.start_position_seconds) && desc.start_position_seconds >= 0.0 &&
                  desc.start_position_seconds <= desc.clip->GetLengthSeconds(),
              "The start position of a voice must be inside the audio clip");

        if (this->voice_count == MAX_VOICES)
        {
            if (!this->has_warned_voice_limit)
            {
                this->has_warned_voice_limit = true;
                LogWarning(LOG_CATEGORY, std::format("A voice was refused because {} voices already exist. "
                                                     "Destroy the voices that finished.",
                                                     MAX_VOICES));
            }
            return std::unexpected(AudioError::VoiceLimitExceeded);
        }

        const uint32_t index = this->free_voices.back();
        this->free_voices.pop_back();
        VoiceRecord& record = this->voices[index];
        record.is_used = true;
        record.is_paused = desc.is_paused;
        record.is_finished = false;
        record.is_mixed = false;
        record.has_requested_position = true;
        record.requested_position_seconds = desc.start_position_seconds;
        record.slot = NO_INDEX;
        record.creation_order = this->next_creation_order++;
        record.parameters = desc.parameters;
        record.clip = desc.clip;
        ++this->voice_count;
        return VoiceId{.index = index, .generation = record.generation};
    }

    void AudioEngine::DestroyVoice(VoiceId voice)
    {
        VoiceRecord& record = this->GetRecord(voice);
        if (record.slot != NO_INDEX)
        {
            this->FadeOutSlot(record.slot);
        }
        record.slot = NO_INDEX;
        record.clip.reset();
        record.is_used = false;
        // 0 は「どの声も指さない」に使うので、飛ばす。
        record.generation = record.generation == UINT32_MAX ? 1 : record.generation + 1;
        this->free_voices.push_back(voice.index);
        --this->voice_count;
    }

    void AudioEngine::SetVoiceParameters(VoiceId voice, const VoiceParameters& parameters)
    {
        VoiceRecord& record = this->GetRecord(voice);
        CheckParameters(parameters);
        if (!record.is_finished)
        {
            record.parameters = parameters;
        }
    }

    void AudioEngine::SetVoicePaused(VoiceId voice, bool is_paused)
    {
        VoiceRecord& record = this->GetRecord(voice);
        if (!record.is_finished)
        {
            record.is_paused = is_paused;
        }
    }

    void AudioEngine::SetVoicePosition(VoiceId voice, double seconds)
    {
        VoiceRecord& record = this->GetRecord(voice);
        Check(std::isfinite(seconds) && seconds >= 0.0, "The position of a voice must not be negative");
        if (record.is_finished)
        {
            return;
        }
        Check(seconds <= record.clip->GetLengthSeconds(), "The position of a voice must be inside the audio clip");
        // 枠は Update が結び付ける。同じフレームに何度呼ばれても、使う枠は 1 つで済む。
        record.has_requested_position = true;
        record.requested_position_seconds = seconds;
    }

    VoiceStatus AudioEngine::GetVoiceStatus(VoiceId voice) const
    {
        const VoiceRecord& record = this->GetRecord(voice);
        if (record.is_finished)
        {
            return VoiceStatus{.position_seconds = 0.0, .is_finished = true, .is_mixed = false};
        }
        if (record.has_requested_position || record.slot == NO_INDEX)
        {
            return VoiceStatus{.position_seconds = record.requested_position_seconds,
                               .is_finished = false,
                               .is_mixed = record.is_mixed};
        }
        const std::shared_ptr<AudioStream>& stream = this->slots[record.slot].stream;
        return VoiceStatus{.position_seconds = this->mixer->GetPosition(record.slot) / record.clip->GetSampleRate(),
                           .is_finished = false,
                           .is_mixed = record.is_mixed,
                           .buffered_frames = stream != nullptr ? stream->GetBufferedFrames() : 0};
    }

    uint32_t AudioEngine::GetVoiceCount() const noexcept
    {
        return this->voice_count;
    }

    void AudioEngine::Update(double elapsed_seconds)
    {
        Check(std::isfinite(elapsed_seconds) && elapsed_seconds >= 0.0, "The elapsed time must not be negative");

        double advance_seconds = 0.0;
        const bool advances_without_device = this->ShouldAdvanceWithoutDevice(elapsed_seconds, advance_seconds);

        this->CollectFinishedSlots();
        this->CollectRetiredEffects();
        this->RefuseReversedStreams();
        this->BindRequestedPositions();
        this->ChooseMixedVoices();
        this->PublishSlotStates();

        if (advances_without_device)
        {
            // 渡したあとで進める。このフレームに作った声も、同じ時間だけ進む。
            this->AdvanceWithoutDevice(advance_seconds);
            this->CollectFinishedSlots();
        }
    }

    void AudioEngine::Render(std::span<float> interleaved)
    {
        Check(this->device == nullptr, "Render can be used only when the engine has no device");
        if (this->is_mixer_busy.test_and_set(std::memory_order_acquire))
        {
            std::ranges::fill(interleaved, 0.0f);
            return;
        }
        const MixState& state = this->published_states->Read();
        this->mixer->Mix(state, interleaved);
        this->mixed_serial.store(state.serial, std::memory_order_release);
        this->is_mixer_busy.clear(std::memory_order_release);
    }

    bool AudioEngine::ShouldAdvanceWithoutDevice(double elapsed_seconds, double& advance_seconds)
    {
        advance_seconds = elapsed_seconds;
        if (this->device == nullptr || !this->is_open_requested)
        {
            return true;
        }

        const uint64_t frame_count = this->device_frame_count.load(std::memory_order_acquire);
        bool has_progressed = frame_count != this->seen_device_frame_count;
        this->seen_device_frame_count = frame_count;

        if (this->is_opening)
        {
            this->has_mixed_while_opening = this->has_mixed_while_opening || has_progressed;
            if (!this->is_open_finished.load(std::memory_order_acquire))
            {
                return !this->has_mixed_while_opening;
            }
            this->FinishOpeningDevice();
            has_progressed = this->has_mixed_while_opening;
        }

        if (!this->is_device_lost)
        {
            if (has_progressed)
            {
                this->stalled_seconds = 0.0;
                return false;
            }
            this->stalled_seconds += elapsed_seconds;
            if (this->stalled_seconds < DEVICE_STALL_SECONDS)
            {
                return false;
            }
            LogWarning(LOG_CATEGORY, "The audio device stopped. Playback continues without sound until it comes back.");
            this->is_device_lost = true;
            // 止まっていたあいだの分も進める。
            advance_seconds = this->stalled_seconds;
            this->stalled_seconds = 0.0;
            this->seconds_since_open = 0.0;
            return true;
        }

        if (has_progressed)
        {
            this->is_device_lost = false;
            this->stalled_seconds = 0.0;
            return false;
        }
        // OS の自動の切り替えでは戻らない場合があるので、閉じて開き直す。
        // 開けても、音のスレッドが混ぜ始めるまでは、メインスレッドが進め続ける。
        this->seconds_since_open += elapsed_seconds;
        if (this->seconds_since_open >= DEVICE_REOPEN_SECONDS)
        {
            this->StartOpeningDevice(true);
        }
        return true;
    }

    void AudioEngine::CollectFinishedSlots()
    {
        for (uint32_t slot = 0; slot < MAX_VOICE_SLOTS; ++slot)
        {
            SlotRecord& record = this->slots[slot];
            if (record.clip == nullptr || this->mixer->GetFinishedGeneration(slot) != record.generation)
            {
                continue;
            }
            if (record.voice != NO_INDEX)
            {
                VoiceRecord& voice = this->voices[record.voice];
                voice.slot = NO_INDEX;
                // 頼まれた位置がある声は、次の枠でまた鳴るので、終わりにしない。
                if (!voice.has_requested_position)
                {
                    voice.is_finished = true;
                    voice.is_mixed = false;
                    voice.clip.reset();
                }
            }
            // 音のスレッドは、終わった世代を書いたあと波形を読まない。ここで手放すので、波形の解放はメインスレッドで起きる。
            record.clip.reset();
            record.stop_source.request_stop();
            record.stop_source = std::stop_source(std::nostopstate);
            record.stream.reset();
            record.voice = NO_INDEX;
            this->mix_state->slots[slot] = VoiceSlotState{};
            this->free_slots.push_back(slot);
        }
    }

    void AudioEngine::RefuseReversedStreams()
    {
        for (VoiceRecord& voice : this->voices)
        {
            if (!voice.is_used || voice.is_finished || voice.parameters.pitch >= 0.0f || !voice.clip->IsStreaming())
            {
                continue;
            }
            // 少しずつ読む音は、前へしか読めない。
            LogWarning(LOG_CATEGORY, "A streaming audio clip cannot play backwards. The voice was stopped. "
                                     "Use a pitch of 0 or more, or a clip shorter than the streaming threshold.");
            if (voice.slot != NO_INDEX)
            {
                this->FadeOutSlot(voice.slot);
            }
            voice.slot = NO_INDEX;
            voice.has_requested_position = false;
            voice.is_finished = true;
            voice.is_mixed = false;
            voice.clip.reset();
        }
    }

    void AudioEngine::FadeOutSlot(uint32_t slot) noexcept
    {
        this->slots[slot].voice = NO_INDEX;
        VoiceSlotState& state = this->mix_state->slots[slot];
        state.is_releasing = true;
        state.left_target = 0.0f;
        state.right_target = 0.0f;
        state.left_to_right_target = 0.0f;
        state.right_to_left_target = 0.0f;
    }

    void AudioEngine::BindRequestedPositions()
    {
        for (uint32_t index = 0; index < MAX_VOICES; ++index)
        {
            VoiceRecord& voice = this->voices[index];
            if (!voice.is_used || voice.is_finished || !voice.has_requested_position)
            {
                continue;
            }
            if (this->free_slots.empty())
            {
                // 消えかけの枠が空くのを待って、次の Update でやり直す。
                break;
            }
            if (voice.slot != NO_INDEX)
            {
                this->FadeOutSlot(voice.slot);
            }

            const uint32_t slot = this->free_slots.back();
            this->free_slots.pop_back();
            SlotRecord& record = this->slots[slot];
            record.clip = voice.clip;
            record.generation = record.generation == UINT32_MAX ? 1 : record.generation + 1;
            record.voice = index;

            const double frame_count = static_cast<double>(voice.clip->GetFrameCount());
            const double start_position =
                std::min(voice.requested_position_seconds * voice.clip->GetSampleRate(), frame_count);
            // 新しい世代を渡す前に書く。前の声の位置が、この声の位置として見えないようにする。
            this->mixer->SetStartPosition(slot, start_position);
            if (voice.clip->IsStreaming())
            {
                // 終わりの位置から始めると、くり返す声は初めから鳴り、くり返さない声はすぐ終わる。
                const bool starts_at_end = start_position >= frame_count;
                if (!starts_at_end || voice.parameters.is_looping)
                {
                    const uint64_t start_frame = starts_at_end ? 0 : static_cast<uint64_t>(start_position);
                    record.stream = std::make_shared<AudioStream>(voice.clip, start_frame);
                    record.stop_source = std::stop_source();
                    RunAudioStream(record.stream, record.stop_source.get_token()).Forget();
                }
            }
            this->mix_state->slots[slot] =
                VoiceSlotState{.generation = record.generation,
                               .samples = voice.clip->IsStreaming() ? nullptr : voice.clip->GetSamples().data(),
                               .stream = record.stream.get(),
                               .frame_count = voice.clip->GetFrameCount(),
                               .channel_count = voice.clip->GetChannelCount(),
                               .start_position = start_position};
            voice.slot = slot;
            voice.has_requested_position = false;
        }
    }

    void AudioEngine::ChooseMixedVoices()
    {
        this->candidates.clear();
        for (uint32_t index = 0; index < MAX_VOICES; ++index)
        {
            VoiceRecord& voice = this->voices[index];
            voice.is_mixed = false;
            if (voice.is_used && !voice.is_finished && !voice.is_paused)
            {
                this->candidates.push_back(index);
            }
        }

        if (this->candidates.size() > MAX_MIXED_VOICES)
        {
            // 残す順: Priority の小さいもの、大きさの大きいもの、先に作ったもの。
            std::ranges::nth_element(this->candidates,
                                     this->candidates.begin() + static_cast<std::ptrdiff_t>(MAX_MIXED_VOICES),
                                     [this](uint32_t left, uint32_t right) {
                                         const VoiceRecord& a = this->voices[left];
                                         const VoiceRecord& b = this->voices[right];
                                         if (a.parameters.priority != b.parameters.priority)
                                         {
                                             return a.parameters.priority < b.parameters.priority;
                                         }
                                         const float loudness_a = GetLoudness(a.parameters);
                                         const float loudness_b = GetLoudness(b.parameters);
                                         if (loudness_a != loudness_b)
                                         {
                                             return loudness_a > loudness_b;
                                         }
                                         return a.creation_order < b.creation_order;
                                     });
            this->candidates.resize(MAX_MIXED_VOICES);
        }
        for (const uint32_t index : this->candidates)
        {
            this->voices[index].is_mixed = true;
        }
    }

    float AudioEngine::TakeGroupPeak(uint32_t group_id) noexcept
    {
        return this->mixer->TakePeak(group_id);
    }

    void AudioEngine::SetMixerGroups(std::span<const MixerGroupDesc> groups,
                                     std::span<const MixerEffectDesc> new_effects)
    {
        Check(groups.size() <= MAX_MIXER_GROUPS, "There are too many mixer groups");
        for (size_t index = 0; index < groups.size(); ++index)
        {
            const MixerGroupDesc& group = groups[index];
            Check(group.id != 0, "The id of a mixer group must not be 0");
            Check(group.parent >= -1 && group.parent < static_cast<int32_t>(index),
                  "The parent of a mixer group must come before the group");
            Check(std::isfinite(group.gain) && group.gain >= 0.0f,
                  "The gain of a mixer group must be finite and not negative");
            Check(std::ranges::none_of(groups.first(index),
                                       [&group](const MixerGroupDesc& other) { return other.id == group.id; }),
                  "The ids of mixer groups must be unique");
        }
        Check(new_effects.size() <= MAX_MIXER_EFFECTS, "There are too many mixer effects");
        for (size_t index = 0; index < new_effects.size(); ++index)
        {
            const MixerEffectDesc& effect = new_effects[index];
            Check(effect.id != 0, "The id of a mixer effect must not be 0");
            Check(effect.group < groups.size(), "A mixer effect must belong to a mixer group");
            Check(index == 0 || new_effects[index - 1].group <= effect.group,
                  "Mixer effects must be sorted by their groups");
            Check(std::ranges::all_of(effect.parameters, [](float value) { return std::isfinite(value); }),
                  "The parameters of a mixer effect must be finite numbers");
            Check(std::ranges::none_of(new_effects.first(index),
                                       [&effect](const MixerEffectDesc& other) { return other.id == effect.id; }),
                  "The ids of mixer effects must be unique");
            Check(std::ranges::none_of(this->effects,
                                       [&effect](const EffectRecord& record) {
                                           return record.id == effect.id && record.type != effect.type;
                                       }),
                  "The type of a mixer effect must not change");
        }
        std::ranges::copy(groups, this->mix_state->groups.begin());
        this->mix_state->group_count = static_cast<uint32_t>(groups.size());

        for (EffectRecord& record : this->effects)
        {
            record.is_listed = false;
        }
        for (size_t index = 0; index < new_effects.size(); ++index)
        {
            const MixerEffectDesc& effect = new_effects[index];
            auto record = std::ranges::find(this->effects, effect.id, &EffectRecord::id);
            if (record == this->effects.end())
            {
                this->effects.push_back(EffectRecord{
                    .id = effect.id, .type = effect.type, .runner = std::make_unique<MixerEffectRunner>(effect.type)});
                record = this->effects.end() - 1;
            }
            // 捨てる前に戻った加工は、中の音を残したまま使い続ける。
            record->is_listed = true;
            record->is_retired = false;
            this->mix_state->effects[index] = effect;
            this->mix_state->effect_runners[index] = record->runner.get();
        }
        this->mix_state->effect_count = static_cast<uint32_t>(new_effects.size());
        for (EffectRecord& record : this->effects)
        {
            if (!record.is_listed && !record.is_retired)
            {
                record.is_retired = true;
                // 外れた並びを初めて渡すのは、次の PublishSlotStates。
                record.retired_serial = this->mix_state->serial + 1;
            }
        }
    }

    void AudioEngine::SetMixerEffectsPaused(bool is_paused) noexcept
    {
        this->mix_state->is_effects_paused = is_paused;
    }

    uint32_t AudioEngine::GetMixerEffectCount() const noexcept
    {
        return static_cast<uint32_t>(this->effects.size());
    }

    void AudioEngine::CollectRetiredEffects()
    {
        // 音のスレッドは、渡した値の古いものへ戻らない。外れた並びを使い終えたあとは、入れ物を読まない。
        const uint64_t mixed = this->mixed_serial.load(std::memory_order_acquire);
        std::erase_if(this->effects, [mixed](const EffectRecord& record) {
            return record.is_retired && mixed >= record.retired_serial;
        });
    }

    void AudioEngine::PublishSlotStates()
    {
        for (const VoiceRecord& voice : this->voices)
        {
            if (!voice.is_used || voice.slot == NO_INDEX)
            {
                continue;
            }
            VoiceSlotState& state = this->mix_state->slots[voice.slot];
            state.step = static_cast<double>(voice.parameters.pitch) * voice.clip->GetSampleRate() / OUTPUT_SAMPLE_RATE;
            state.is_looping = voice.parameters.is_looping;
            state.is_paused = voice.is_paused;
            state.group_id = voice.parameters.group_id;
            // 選ばれなかった声と一時停止の声は、大きさを 0 にする。位置は、混ぜる処理が進める。
            state.left_target = voice.is_mixed ? voice.parameters.volume * voice.parameters.left_gain : 0.0f;
            state.right_target = voice.is_mixed ? voice.parameters.volume * voice.parameters.right_gain : 0.0f;
            state.left_to_right_target =
                voice.is_mixed ? voice.parameters.volume * voice.parameters.left_to_right_gain : 0.0f;
            state.right_to_left_target =
                voice.is_mixed ? voice.parameters.volume * voice.parameters.right_to_left_gain : 0.0f;
        }
        ++this->mix_state->serial;
        this->published_states->GetWriteBuffer() = *this->mix_state;
        this->published_states->Publish();
    }

    void AudioEngine::AdvanceWithoutDevice(double seconds)
    {
        const double frames = this->advance_remainder_frames + seconds * OUTPUT_SAMPLE_RATE;
        const double whole_frames = std::round(frames);
        this->advance_remainder_frames = frames - whole_frames;
        if (whole_frames <= 0.0)
        {
            return;
        }
        if (this->is_mixer_busy.test_and_set(std::memory_order_acquire))
        {
            // 音のスレッドが混ぜている。両方で進めると 2 倍の速さになるので、この回は飛ばす。
            return;
        }
        const MixState& state = this->published_states->Read();
        this->mixer->Advance(state, static_cast<uint64_t>(whole_frames));
        this->mixed_serial.store(state.serial, std::memory_order_release);
        this->is_mixer_busy.clear(std::memory_order_release);
    }
}
