#include "pch.h"
#include "EditorLink/AudioMeterService.h"

#include "Asset/AssetGuid.h"
#include "Audio/AudioEngine.h"
#include "Core/Log.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/Audio/AudioMixerControl.h"
#include "Scene/Audio/AudioOutput.h"

namespace SDEngine::EditorLink
{
    AudioMeterService::AudioMeterService(SendFunction send_, Scene::AudioOutput& output_)
        : send(std::move(send_)), output(&output_)
    {
    }

    bool AudioMeterService::HandleMessage(const Envelope& envelope)
    {
        if (envelope.type != SubscribeAudioMeters::TYPE_NAME)
        {
            return false;
        }
        // 前の購読は、置き換える。読めない本文でも、前の Audio Mixer の値を送り続けない。
        this->subscription.reset();
        this->last_sent.reset();
        this->is_empty_sent = false;
        const auto message = ReadMessage<SubscribeAudioMeters>(envelope);
        if (!message)
        {
            LogWarning("[EditorLink] SubscribeAudioMeters の本文を読めない");
            return true;
        }
        if (message->guid.empty())
        {
            return true;
        }
        const auto guid = Asset::AssetGuid::Parse(message->guid);
        if (!guid)
        {
            LogWarning(std::format("[EditorLink] SubscribeAudioMeters の GUID を読めない: {}", message->guid));
            return true;
        }
        this->subscription =
            Subscription{.guid_text = message->guid, .reference = AssetRef{.guid = guid->GetGuid(), .file_id = 0}};
        // 購読の前にたまった最大値は、捨てる。パネルを開く前の音を出さないため。
        static_cast<void>(this->TakePeaks());
        return true;
    }

    void AudioMeterService::Update(Clock::time_point now)
    {
        if (!this->subscription || (this->last_sent && now - *this->last_sent < MIN_INTERVAL))
        {
            return;
        }
        const bool is_used = this->TakePeaks();
        if (!is_used && this->is_empty_sent)
        {
            return;
        }
        this->is_empty_sent = !is_used;
        this->last_sent = now;
        this->send(MakeEnvelope(
            AudioMeters{.guid = this->subscription->guid_text, .file_ids = this->file_ids, .peaks = this->peaks}));
    }

    bool AudioMeterService::TakePeaks()
    {
        this->file_ids.clear();
        this->peaks.clear();
        if (!this->output->HasEngine())
        {
            return false;
        }
        return this->output->GetMixers().TakePeaks(this->subscription->reference, *this->output->GetOrCreateEngine(),
                                                   this->file_ids, this->peaks);
    }
}
