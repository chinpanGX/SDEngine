#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "Audio/AudioVoice.h"
#include "Core/Reflection/ValueTypes.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::Audio
{
    class AudioEngine;
}

namespace SDEngine::Scene
{
    class AudioOutput;
}

namespace SDEngine::EditorLink
{
    // エディタからの音の命令（SetAudioMute、PlayAudioPreview、StopAudioPreview）と、問い合わせ
    // QueryAudioClip の受け口。音は Scene::GetAudioClipProvider() から GUID で引く。読んでいる途中の音は
    // 覚えておき、Update が毎フレーム引き直す。
    // 試し聞きの声は、AudioOutput の AudioEngine に直に作る。シーンの音を通さないので、編集中でも鳴り、
    // 一時停止、全体の音量、Mute Audio、Audio Listener の有無が効かない。試し聞きは 1 つだけ。
    // メインスレッドだけで使う。
    class AudioPreviewService
    {
      public:
        using SendFunction = std::function<void(const Envelope&)>;

        // output は、呼ぶ側が持ち続ける。
        AudioPreviewService(SendFunction send, Scene::AudioOutput& output);

        // 音のメッセージなら処理して true。ほかは何もせず false。
        bool HandleMessage(const Envelope& envelope);

        // 読み終えた音の問い合わせに答え、待っていた試し聞きを始め、鳴り終わった試し聞きを知らせる。
        // フレームの終わり（AudioOutput::Advance のあと）に毎回呼ぶ。
        void Update();

      private:
        struct PendingQuery
        {
            AssetRef reference;
            std::optional<int64_t> corr;
        };

        struct Preview
        {
            AssetRef reference;
            int32_t preview_id = 0;
            // 読み終わるのを待っているあいだは空。
            std::optional<Audio::VoiceId> voice;
        };

        // 読んでいる途中なら false。答えたら true。
        bool TryAnswer(const PendingQuery& query);
        // 読んでいる途中なら false。鳴らしたか、失敗を知らせたら true。
        bool TryStart(Preview& candidate);
        void StopPreview();
        void SendResult(const QueryAudioClipResult& result, std::optional<int64_t> corr);
        void SendEnded(int32_t preview_id, std::string_view error);

        SendFunction send;
        Scene::AudioOutput* output = nullptr;
        // 試し聞きの声を作った AudioEngine。
        std::shared_ptr<Audio::AudioEngine> engine;
        std::vector<PendingQuery> pending_queries;
        std::optional<Preview> preview;
    };
}
