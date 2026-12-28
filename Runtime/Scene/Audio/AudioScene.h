#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "Audio/AudioVoice.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"

namespace SDEngine::Audio
{
    class AudioClipData;
    class AudioEngine;
}

namespace SDEngine::Scene
{
    class AudioOutput;
    class Scene;
    struct AudioSource;

    // Audio Source のエンティティと声の対応。Scene が 1 つ持ち、Scene と一緒に捨てる（停止の全体送りで Scene を
    // 入れ替えると、鳴っていた音も止まる）。コピーも移動もしない。
    // AudioEngine を共有して持つので、AudioOutput の持ち主が先に壊れても、声を消せる。
    class AudioScene
    {
      public:
        AudioScene();
        // 残っている声を全部消す。
        ~AudioScene();
        AudioScene(const AudioScene&) = delete;
        AudioScene& operator=(const AudioScene&) = delete;

        // 下の 3 つは AudioSystem だけが呼ぶ。
        // 行を部品に合わせ、値を声へ渡す。有効な Audio Source を初めて見たとき、output から AudioEngine
        // を受け取って持つ。
        void Synchronize(Scene& scene, AudioOutput& output);
        // 全部の声を、位置を保って止める。次の Synchronize で続きから鳴る。
        void HoldVoices();
        // 終わった声を行に写して消す。AudioOutput::Advance のあとに呼ぶ。
        void CollectFinishedVoices();

        // 本体の音の声。HoldVoices で止めているあいだも返す。行が無い、鳴っていない、読み待ち、終わったあとは
        // nullopt。
        [[nodiscard]] std::optional<Audio::VoiceId> FindVoice(Entity source) const;

      private:
        enum class RowState : uint8_t
        {
            Stopped,
            // 音を読み終わるのを待っている。
            Loading,
            Playing,
        };

        struct Row
        {
            // 同じ GUID で作り直したエンティティを、別の行にするための鍵。
            uint32_t pick_id = 0;
            // 初めて見た行は、前が無効だったものとして扱う。再生の始めと、できたエンティティが、同じ道で鳴る。
            bool was_enabled = false;
            RowState state = RowState::Stopped;
            // 鳴らし始めたときの音。部品の音がこれと違えば、止める。
            AssetRef clip;
            Audio::VoiceId voice;
        };

        void SynchronizeRow(Row& row, const AudioSource& source, bool is_enabled, bool has_listener,
                            AudioOutput& output);
        void StartVoice(Row& row, const AudioSource& source, std::shared_ptr<const Audio::AudioClipData> clip,
                        bool has_listener);
        void StopRow(Row& row);

        std::shared_ptr<Audio::AudioEngine> engine;
        // 部品を回る順に並べる。毎フレーム、同じ位置の行がそのまま合うので、探さずに済む。
        std::vector<Row> rows;
        std::vector<Guid> walk_stack;
        bool is_holding = false;
        bool has_warned_no_listener = false;
        bool has_warned_many_listeners = false;
    };
}
