#include "pch.h"
#include "EditorLink/AudioPreviewService.h"

#include "Asset/AssetGuid.h"
#include "Audio/AudioClipData.h"
#include "Audio/AudioEngine.h"
#include "Core/Log.h"
#include "Scene/Audio/AudioClipProvider.h"
#include "Scene/Audio/AudioOutput.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        constexpr std::string_view BAD_GUID = "音の GUID を読めない";
        constexpr std::string_view NO_PROVIDER = "プロジェクトが無いので、音を引けない";
        constexpr std::string_view VOICE_LIMIT = "同時に鳴らせる音の数を超えた";

        std::optional<AssetRef> ParseReference(std::string_view guid_text)
        {
            const auto guid = Asset::AssetGuid::Parse(guid_text);
            if (!guid)
            {
                return std::nullopt;
            }
            return AssetRef{.guid = guid->GetGuid(), .file_id = 0};
        }

        QueryAudioClipResult Failure(std::string_view error)
        {
            QueryAudioClipResult result;
            result.error = std::string(error);
            return result;
        }

        // 理由の無い失敗（テストの偽物など）にも、文を付ける。
        std::string_view ReasonOf(const Scene::AudioClipLookup& lookup)
        {
            return lookup.error.empty() ? Scene::AUDIO_CLIP_NOT_FOUND : lookup.error;
        }
    }

    AudioPreviewService::AudioPreviewService(SendFunction send_, Scene::AudioOutput& output_)
        : send(std::move(send_)), output(&output_)
    {
    }

    bool AudioPreviewService::HandleMessage(const Envelope& envelope)
    {
        if (envelope.type == SetAudioMute::TYPE_NAME)
        {
            if (const auto message = ReadMessage<SetAudioMute>(envelope))
            {
                this->output->SetMuted(message->muted);
            }
            return true;
        }
        if (envelope.type == QueryAudioClip::TYPE_NAME)
        {
            const auto message = ReadMessage<QueryAudioClip>(envelope);
            const auto reference = message ? ParseReference(message->guid) : std::nullopt;
            if (!reference)
            {
                this->SendResult(Failure(BAD_GUID), envelope.corr);
                return true;
            }
            const PendingQuery query{*reference, envelope.corr};
            if (!this->TryAnswer(query))
            {
                this->pending_queries.push_back(query);
            }
            return true;
        }
        if (envelope.type == PlayAudioPreview::TYPE_NAME)
        {
            const auto message = ReadMessage<PlayAudioPreview>(envelope);
            if (!message)
            {
                // preview_id が分からないので、知らせを送れない。
                LogWarning("[EditorLink] PlayAudioPreview の本文を読めない");
                return true;
            }
            this->StopPreview();
            const auto reference = ParseReference(message->guid);
            if (!reference)
            {
                this->SendEnded(message->preview_id, BAD_GUID);
                return true;
            }
            Preview candidate{.reference = *reference, .preview_id = message->preview_id};
            if (!this->TryStart(candidate))
            {
                this->preview = candidate;
            }
            return true;
        }
        if (envelope.type == StopAudioPreview::TYPE_NAME)
        {
            this->StopPreview();
            return true;
        }
        return false;
    }

    void AudioPreviewService::Update()
    {
        std::erase_if(this->pending_queries, [this](const PendingQuery& query) { return this->TryAnswer(query); });
        if (!this->preview)
        {
            return;
        }
        if (!this->preview->voice)
        {
            Preview candidate = *this->preview;
            if (this->TryStart(candidate))
            {
                // 失敗したときは、TryStart が preview を入れていない。待ちだけを消す。
                if (this->preview && !this->preview->voice)
                {
                    this->preview.reset();
                }
            }
            return;
        }
        if (this->engine->GetVoiceStatus(*this->preview->voice).is_finished)
        {
            const int32_t preview_id = this->preview->preview_id;
            this->StopPreview();
            this->SendEnded(preview_id, {});
        }
    }

    bool AudioPreviewService::TryAnswer(const PendingQuery& query)
    {
        Scene::IAudioClipProvider* provider = Scene::GetAudioClipProvider();
        if (provider == nullptr)
        {
            this->SendResult(Failure(NO_PROVIDER), query.corr);
            return true;
        }
        const Scene::AudioClipLookup lookup = provider->Find(query.reference);
        if (lookup.state == Scene::AudioClipState::Loading)
        {
            return false;
        }
        if (lookup.state != Scene::AudioClipState::Ready || lookup.clip == nullptr)
        {
            this->SendResult(Failure(ReasonOf(lookup)), query.corr);
            return true;
        }
        const Audio::AudioClipData& clip = *lookup.clip;
        QueryAudioClipResult result;
        result.found = true;
        result.length_seconds = static_cast<float>(clip.GetLengthSeconds());
        result.frequency = static_cast<int32_t>(clip.GetSampleRate());
        result.channel_count = static_cast<int32_t>(clip.GetChannelCount());
        const std::span<const float> peaks = clip.GetPeaks();
        result.peaks.assign(peaks.begin(), peaks.end());
        this->SendResult(result, query.corr);
        return true;
    }

    bool AudioPreviewService::TryStart(Preview& candidate)
    {
        Scene::IAudioClipProvider* provider = Scene::GetAudioClipProvider();
        if (provider == nullptr)
        {
            this->SendEnded(candidate.preview_id, NO_PROVIDER);
            return true;
        }
        const Scene::AudioClipLookup lookup = provider->Find(candidate.reference);
        if (lookup.state == Scene::AudioClipState::Loading)
        {
            return false;
        }
        if (lookup.state != Scene::AudioClipState::Ready || lookup.clip == nullptr)
        {
            this->SendEnded(candidate.preview_id, ReasonOf(lookup));
            return true;
        }
        this->engine = this->output->GetOrCreateEngine();
        // Priority 0 は、いちばん先に混ぜる声。シーンの音が多くても、試し聞きが聞こえるようにする。
        const auto voice = this->engine->CreateVoice(
            Audio::VoiceDesc{.clip = lookup.clip, .parameters = Audio::VoiceParameters{.priority = 0}});
        if (!voice)
        {
            this->SendEnded(candidate.preview_id, VOICE_LIMIT);
            return true;
        }
        candidate.voice = *voice;
        this->preview = candidate;
        return true;
    }

    void AudioPreviewService::StopPreview()
    {
        if (this->preview && this->preview->voice)
        {
            this->engine->DestroyVoice(*this->preview->voice);
        }
        this->preview.reset();
    }

    void AudioPreviewService::SendResult(const QueryAudioClipResult& result, std::optional<int64_t> corr)
    {
        if (!result.found)
        {
            LogWarning(std::format("[EditorLink] QueryAudioClip に答えられない: {}", result.error));
        }
        Envelope response = MakeEnvelope(result);
        response.corr = corr;
        response.ok = true;
        if (this->send)
        {
            this->send(response);
        }
    }

    void AudioPreviewService::SendEnded(int32_t preview_id, std::string_view error)
    {
        if (!error.empty())
        {
            LogWarning(std::format("[EditorLink] 試し聞きを始められない: {}", error));
        }
        if (this->send)
        {
            this->send(MakeEnvelope(AudioPreviewEnded{.preview_id = preview_id, .error = std::string(error)}));
        }
    }
}
